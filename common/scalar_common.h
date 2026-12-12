/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

/* scalar_common.h - scalar (non-vector) instruction layer of the framework.
 *
 * framework.h already carries everything a scalar test needs to build and
 * JIT-execute an instruction stream: get_inst(), load_reg()/store_reg(),
 * load_multi_int()/store_multi_preinst_int()/store_multi_afterinst_int(),
 * save_context()/restore_context(), run_instruction(), the SIGILL closed loop
 * and check_multi_error().  What it does not carry is the *per-iteration
 * configuration object*: c_vector_cfg (vector_common.h) is hard-wired to the vector
 * CSRs (vtype/vl/vstart/vcsr), so a scalar-only extension has no cfg model, no
 * init_*_cfg() driver and no check_afterinst_illegal() able to print its own
 * configuration.  This header fills exactly that gap and nothing else.
 *
 * Layering:
 *   framework.h        common infrastructure
 *   scalar_common.h    scalar integer instructions      <-- this file
 *   float_type.h         narrow formats, c_check_f and the change_f bit model
 *   vector_common.h         vector integer instructions
 *   float_common.h         vector floating point instructions
 *   v_crypto_common.h  vector element-group crypto instructions
 *
 * scalar_common.h depends on framework.h only, so a scalar extension test does
 * not drag in the vector/float machinery (vlenb, vl_placeholder, c_check_f,
 * ...) and stays buildable with a plain -march=rv64gc base march.
 *
 * Known limitation - baremetal generation is not supported here.
 * baremetal_gen.h is vector-centric: emit_c_iter_body() unconditionally emits
 * a "zero all vector registers" + vsetvli/vxrm prologue, and check_single_error()
 * records the golden result through append_expected_to_last(vreg, ...), i.e. as
 * a *vector* register that baremetal reads back with vse8.v.  A scalar GPR
 * destination has no counterpart, so init_scalar_program() rejects --baremetal
 * instead of letting the generator silently emit a wrong artifact.  Adding it
 * needs a BmExpectedResult GPR variant plus an emit path that stores the GPR to
 * a scratch slot before verify_result().
 */

#ifndef __scalar_common__
#define __scalar_common__

#include "framework.h"

#include <functional>

/* custom-0 major opcode: the scalar instructions of custom (non-standard)
 * extensions live here.  get_inst() assembles is_fix fields bit by bit verbatim,
 * so writing this literal into the InstField table is all that is required - the
 * toolchain never has to assemble the mnemonic (it cannot). */
#define opcode_custom0 0x0b

/* funct3 of the custom-0 R-type scalar instructions (rd, rs1, rs2). */
#define funct3_custom0_r 0x6

/* GPR window a randomised RegClass::Int field may take.  get_inst() already
 * clamps integer fields to [8, 27]; that window is the only safe one for the
 * JIT harness:
 *   x1  ra       - the stub returns through it (jalr x0, 0(x1))
 *   x2  sp       - save_context()/restore_context() build the frame with it
 *   x3  gp       - must stay valid for the SIGILL handler's global access
 *   x4  tp       - same as gp
 *   x5  - x7     - kept out so the harness never fights compiler temporaries
 *   x28 - x31    - load_reg()/store_reg()/csrr()/csrrw() scratch registers
 */

struct c_scalar_cfg {
	uint32_t inst;

	c_scalar_cfg()
		: inst(0)
	{
	}

	/* Extract the encoding from a recorded c_cfg (data replay mode). */
	void set_value(const c_cfg &cfg)
	{
		INFO << "Set c_scalar_cfg value from c_cfg...\n";
		inst = cfg.INST;
	}

	/* Pack the encoding back into a c_cfg for recording.  A scalar
	 * instruction owns no CSR state, so the CSR map stays empty. */
	c_cfg get_value()
	{
		INFO << "Set c_cfg value from c_scalar_cfg..." << std::endl;
		c_cfg cfg;
		cfg.INST = inst;
		return cfg;
	}

	/* Randomise the encoding from the instruction field table. */
	void m_rand(const std::vector<InstField> &inst_fields)
	{
		inst = get_inst(inst_fields);
	}

	void print()
	{
		INFO << "Print c_scalar_cfg... " << std::endl;
		INFO << "- inst = 0x" << std::hex << inst << std::dec << " ("
		     << inst << ") " << std::endl;
	}

	friend std::ostream &operator<<(std::ostream &os,
					const c_scalar_cfg &cfg)
	{
		std::ios_base::fmtflags saved_flags = os.flags();
		os << std::hex << "inst:" << cfg.inst;
		os.flags(saved_flags);
		return os;
	}
};

c_flag scalar_flag;
c_scalar_cfg scalar_cfg;

/* Initialize a scalar test environment.  There is no VLENB to read and no
 * vector CSR to prime, so this only hooks up the illegal-instruction flag the
 * SIGILL handler reports through. */
void init_scalar_program()
{
	INFO << "init scalar ... \n";

	if (baremetal_mode) {
		ERROR << "--baremetal is not supported for scalar (non-vector) "
			 "tests: baremetal_gen.h always emits a vsetvli "
			 "prologue and records the golden result as a vector "
			 "register."
		      << std::endl;
		exit(EXIT_FAILURE);
	}

	if (global_flag_ptr == nullptr)
		global_flag_ptr = new c_flag();
	*global_flag_ptr = scalar_flag;
}

/* Initialize the scalar configuration for a single test iteration.  This is
 * the scalar counterpart of init_vector_cfg():
 * In random mode, randomize the encoding and decode its fields into cur_data;
 * legality is whatever that draw produced, and the case's per_run() asks
 * check_illegal() exactly once per iteration for the authoritative verdict.
 * In fixed mode, replay the encoding from the pre-recorded global_cfg array. */
void init_scalar_cfg(int it, c_cfg &cur_cfg, c_data &cur_data,
		     std::function<int(c_data &)> check_illegal,
		     const std::vector<InstField> inst_fields)
{
	(void)check_illegal; /* per_run() owns the single call that assigns
			      * global_flag_ptr->illegal and bumps
			      * illegal_counter; a second call here would
			      * double-count the statistics. */
	if (random_mode) {
		scalar_cfg.m_rand(inst_fields);
		cur_data.set_value_from_inst(inst_fields, scalar_cfg.inst);
		cur_cfg = scalar_cfg.get_value();
	} else {
		cur_cfg = global_cfg[it];
		scalar_cfg.set_value(cur_cfg);
		cur_data.set_value_from_inst(inst_fields, scalar_cfg.inst);
	}

	scalar_cfg.print();
}

/* Release the placeholder slots this round took.  A scalar instruction stream
 * only ever consumes val_placeholder (through csrr() and csrrw()), but both
 * base-layer pools are reset together so a case that grows a scratch address
 * later cannot silently leak the cursor.  vl_placeholder stays in
 * vector_common.h, which this layer deliberately does not pull in.  The
 * baremetal generator is not compiled in here either (DAMO_BAREMETAL_GEN is 0),
 * which is why init_scalar_program() rejects --baremetal. */
void reset_scalar_data()
{
	reset_placeholders();
}

/* Check the post-instruction illegal status for a scalar iteration.  Mirrors
 * vector_common.h's check_afterinst_illegal() but reports scalar_cfg instead of
 * vector_cfg.  Returns: 0 = illegal case handled, 1 = fatal error (early_stop),
 * -1 = instruction was legal, proceed to the golden-model comparison. */
int check_afterinst_illegal_scalar()
{
	if (global_flag_ptr->illegal) {
		check_if_sigill();
		reset_scalar_data();
		if (global_flag_ptr->check_illegal_error) {
			ERROR << scalar_cfg << std::endl;
			if (early_stop)
				return 1;
			global_flag_ptr->check_illegal_error = 0;
		}
		return 0;
	} else if (global_flag_ptr->check_illegal_error) {
		/* Unexpected SIGILL: this iteration is abandoned, so release
		 * the placeholder slots it consumed.  Without this the index
		 * keeps growing over every unexpected-signal iteration and
		 * eventually runs past the fixed size placeholder array. */
		ERROR << scalar_cfg << std::endl;
		global_flag_ptr->check_illegal_error = 0;
		reset_scalar_data();
		if (early_stop)
			return 1;
		return 0;
	}

	return -1;
}

#endif
