/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/vector_common.h"

/* vl1re8.v: Vector Load 1 Register, EEW=8
 * Encoding: nf=0, mew=0, mop=00, vm=1, lumop=01000, width=000, opcode=0000111
 * NFIELDS=1, evl = 1 * VLEN/8 = vlenb
 * vd has no alignment constraint (NFIELDS=1).
 */

const std::vector<InstField> vop_inst_fields = {
	{ 31, 29, 0x00, true, RegClass::NotReg, "nf" },
	{ 28, 28, 0x00, true, RegClass::NotReg, "mew" },
	{ 27, 26, 0x00, true, RegClass::NotReg, "mop" },
	{ 25, 25, 0x01, true, RegClass::NotReg, "vm" },
	{ 24, 20, 0x08, true, RegClass::NotReg, "lumop" },
	{ 19, 15, 0x00, false, RegClass::Int, "rs1" },
	{ 14, 12, 0x00, true, RegClass::NotReg, "width" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, 0x07, true, RegClass::NotReg, "opcode" }
};

int check_illegal(c_data &cur_data)
{
	int vd = cur_data.map_reg_index["vd"];

	/* Whole-register load: 1 register(s), independent of vtype SEW/LMUL
	 * and always unmasked, so EMUL/alignment do not derive from the vtype;
	 * the only rule is that vd is aligned to the register count. */
	ValidationConfig config = {
		.custom_checker = [&](const std::optional<VregOperand> &dst,
				      const std::vector<VregOperand> &sources)
			-> bool { return (dst->idx % 1) == 0; },
	};
	int illegal = !(VectorRegValidator::validate(VregOperand::one_pow(vd),
						     {}, 1, config));
	print_illegal_status(illegal);
	return illegal;
}

int run_self_result(c_data &cur_data)
{
	uint64_t evl = vlenb;

	uint8_t *mem_data = static_cast<uint8_t *>(
		cur_data.map_reg_typed_value["mem_data"].get());

	cur_data.map_selfcheck_typed_value["vd"] =
		c_data::process_from_common<uint8_t>(
			cur_data.map_preinst_reg_value["vd"]);
	uint8_t *selfcheck_data = static_cast<uint8_t *>(
		cur_data.map_selfcheck_typed_value["vd"].get());

	for (uint64_t j = 0; j < evl; j++) {
		if (j < vector_cfg.vstart) {
			continue;
		}
		selfcheck_data[j] = mem_data[j];
	}
	return 0;
}

int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	uint64_t evl = vlenb; /* NFIELDS * VLEN / EEW = 1 * vlenb */
	uint64_t nregs = 1; /* NFIELDS=1 */
	uint64_t total_bytes = nregs * vlenb;

	/* vstart >= evl is a reserved encoding for these instructions (SPEC
	 * v-st-ext.adoc: whole-register loads/stores use evl = NFIELDS*VLEN/EEW,
	 * mask loads/stores use evl = ceil(vl/8)); whether a reserved encoding
	 * traps is implementation-defined.  Fold vstart into [0, evl) so the
	 * stimulus stays in the defined regime, where a non-zero vstart must be
	 * accepted (norm:vector_ls_vstart) and the golden keeps the prestart
	 * elements undisturbed.  The modulo consumes no extra RNG draw. */
	vector_cfg.vstart = evl ? (vector_cfg.vstart % evl) : 0;

	if (random_mode) {
		cur_data.register_type_with_random<uint8_t>("mem_data", evl);
		cur_data.register_type_with_random<uint8_t>("vd", total_bytes);
		cur_data.set_value_to_cfg(cur_cfg);
		cur_cfg.DESC = cur_data.get_DESC_from_inst(vop_inst_fields,
							   vector_cfg.inst);
		if (record_mode) {
			global_cfg.push_back(cur_cfg);
		}
	} else {
		cur_data.set_value_from_cfg(cur_cfg);
	}

	global_flag_ptr->illegal = check_illegal(cur_data);

	int rs1 = cur_data.map_reg_index["rs1"];
	int vd = cur_data.map_reg_index["vd"];

	std::vector<uint32_t> insts;

	save_context(insts);
	vreg_initialize(insts);

	/* Load vd initial data */
	cur_data.map_reg_typed_value["vd"] =
		c_data::process_from_common<uint8_t>(
			cur_data.map_reg_value["vd"]);
	load_vector<uint8_t>(insts, vd,
			     cur_data.map_reg_typed_value["vd"].get(), lmul_m1,
			     total_bytes);

	/* Store pre-instruction snapshot of vd */
	cur_data.map_preinst_typed_value["vd"] =
		make_zero_buffer<uint8_t>(total_bytes);
	store_vector<uint8_t>(insts, vd,
			      cur_data.map_preinst_typed_value["vd"].get(),
			      lmul_m1, total_bytes);

	/* Set vtype and vl (whole register instructions ignore these,
	 * but we still set them for the framework) */
	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);

	/* Prepare memory source data and load address into rs1 */
	cur_data.map_reg_typed_value["mem_data"] =
		c_data::process_from_common<uint8_t>(
			cur_data.map_reg_value["mem_data"]);
	void *mem_ptr = cur_data.map_reg_typed_value["mem_data"].get();
	load_addr_to_gpr(insts, mem_ptr, rs1,
			 cur_data.map_reg_value["mem_data"].size());

	/* Execute the vl1re8.v instruction */
	insts.push_back(vector_cfg.inst);

	/* Store post-instruction vd */
	cur_data.map_afterinst_typed_value["vd"] =
		make_zero_buffer<uint8_t>(total_bytes);
	store_vector<uint8_t>(insts, vd,
			      cur_data.map_afterinst_typed_value["vd"].get(),
			      lmul_m1, total_bytes);

	restore_context(insts);
	run_instruction(insts);

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	/* Convert preinst typed values to common format for selfcheck */
	cur_data.map_preinst_reg_value["vd"] =
		c_data::process_to_common<uint8_t>(
			cur_data.map_preinst_typed_value["vd"], total_bytes);

	run_self_result(cur_data);

	int is_error = check_multi_error<uint8_t>(cur_data, { "vd" }, { evl });

	if (is_error) {
		DEBUG << std::hex << json(cur_data).dump(4) << std::endl;
		if (early_stop)
			return 1;
	}
	reset_data();
	return 0;
}

int main(int argc, char *argv[])
{
	filename = std::filesystem::path(__FILE__).filename().string();
	datafile = filename + ".data";
	outfile = filename + ".out";

	init_program(argc, argv);
	init_vector_program();

	int it;
	for (it = 0; it < run_times; it++) {
		if (!random_mode && it >= global_cfg.size())
			break;

		print_runtime_iteration(it);
		c_cfg cur_cfg;
		c_data cur_data;

		init_vector_cfg(it, cur_cfg, cur_data, check_illegal,
				vop_inst_fields);

		int has_error = per_run(it, cur_cfg, cur_data);

		if (has_error) {
			ERROR << "CSR: " << c_cfg::to_json(cur_cfg).at("CSR")
			      << std::endl;
			ERROR << vector_cfg << std::endl;
		}

		print_runtime_iteration_end();
		if (has_error && early_stop)
			break;
	}

	end_program(it);
	return 0;
}
