/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

/* float_common.h - vector floating-point layer: the f-register datapath on top
 * of the vector layer and the format/bit model.
 *
 * Layering (direction fixed by the structure review, see
 * DOCS/framework/common_layer_review.md):
 *   framework.h     base: c_cfg/c_data, get_inst(), JIT, SIGILL, comparison
 *   float_type.h    narrow types, fp_traits, c_check_f, change_f, bit storage
 *   vector_common.h vector integer layer            --> float_type.h
 *   float_common.h  vector floating-point layer     --> vector_common.h  <-- this file
 *
 * Only what needs BOTH the vector context and the float model is left here:
 * loading and storing float registers through c_data plus the multi-register
 * wrappers the vector.float cases drive.  Cases that merely need the bit model
 * (c_check_f, change_f, fp_traits, the narrow formats) get it from the header
 * their own layer already includes, so test sets that only need the bit model no
 * longer compile this datapath.
 */

#ifndef __float_common__
#define __float_common__

#include "vector_common.h"

#include "float_type.h"

template <typename T>
void load_float(std::vector<uint32_t> &insts, void *addr, uint64_t reg)
{
	int width = 0;
	for (int tmp = sizeof(typename T::storage_type); tmp != 1;
	     tmp = tmp / 2, width++)
		;
	addr_placeholder[addr_top++] = addr;
	uint64_t ptr = (uint64_t)(&(addr_placeholder[addr_top - 1]));
	load_reg(insts, ptr, 28);
	uint32_t inst = (0 << 20) + (28 << 15) + (width << 12) + (reg << 7) +
			(0b0000111);
	insts.push_back(inst);
}

template <typename T>
void store_float(std::vector<uint32_t> &insts, void *addr, uint64_t reg)
{
	int width = 0;
	for (int tmp = sizeof(typename T::storage_type); tmp != 1;
	     tmp = tmp / 2, width++)
		;
	addr_placeholder[addr_top++] = addr;
	uint64_t ptr = (uint64_t)(&(addr_placeholder[addr_top - 1]));
	load_reg(insts, ptr, 28);
	uint32_t inst = (0 << 25) + (reg << 20) + (28 << 15) + (width << 12) +
			(0 << 7) + (0b0100111);
	insts.push_back(inst);
}

/* Load a single floating-point register value from test data into the target
 * register by generating load_float instructions. Converts common format to
 * typed buffer and loads the memory address into the register. */
template <typename T>
void load_single_float(std::vector<uint32_t> &insts, c_data &cur_data,
		       const std::string &reg_name)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << "load multi float:" << reg_name
		     << " not found in data\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];

	/* The register index came from DESC, so this register is an operand of
	 * the instruction and its value has to be in DATA.  An absent or empty
	 * entry means the data file was generated without that key:
	 * process_from_common() returns nullptr on empty input, load_float()
	 * would then encode address 0 and the replay would die on an opaque
	 * SIGSEGV.  Count it as an error (the run exits non-zero, so a starved
	 * operand can never pass as green) and load a single zero element to
	 * keep the iteration structurally valid, so the diagnosis is not buried
	 * under cascading self-check mismatches. */
	auto value_it = cur_data.map_reg_value.find(reg_name);
	if (value_it == cur_data.map_reg_value.end() ||
	    value_it->second.empty()) {
		ERROR << "load_single_float: no DATA value for \"" << reg_name
		      << "\" (f" << vd
		      << " is an operand of this instruction); the data file is "
			 "missing that key"
		      << std::endl;
		cur_data.map_reg_value[reg_name] = { 0 };
	}

	cur_data.map_reg_typed_value[reg_name] = c_data::process_from_common<T>(
		cur_data.map_reg_value[reg_name]);

	void *data = cur_data.map_reg_typed_value[reg_name].get();

	/* Record float load for baremetal generation */
	if (global_baremetal_gen.is_enabled()) {
		global_baremetal_gen.record_float_load(
			vd, data, sizeof(typename T::storage_type));
	}

	load_float<T>(insts, data, vd);
}

/* Recursively load multiple floating-point registers from test data.
 * Each type in the template parameter pack corresponds to one register. */
template <typename T, typename... Rest>
void load_multi_float(std::vector<uint32_t> &insts, c_data &cur_data,
		      std::vector<std::string> reg_names)
{
	load_single_float<T>(insts, cur_data, *reg_names.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());

	if constexpr (sizeof...(Rest) > 0) {
		load_multi_float<Rest...>(insts, cur_data, reg_names_rest);
	}
}

/* Save a single floating-point register's value before instruction execution by
 * generating store_float instructions into a zero-initialized buffer. */
template <typename T>
void store_single_preinst_float(std::vector<uint32_t> &insts, c_data &cur_data,
				const std::string &reg_name)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << __func__ << " : " << reg_name << " not found in data\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];
	cur_data.map_preinst_typed_value[reg_name] = make_zero_buffer<T>(1);

	void *data = cur_data.map_preinst_typed_value[reg_name].get();
	store_float<T>(insts, data, vd);
}

/* Recursively save multiple floating-point registers' pre-instruction values. */
template <typename T, typename... Rest>
void store_multi_preinst_float(std::vector<uint32_t> &insts, c_data &cur_data,
			       std::vector<std::string> reg_names)
{
	store_single_preinst_float<T>(insts, cur_data, *reg_names.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());

	if constexpr (sizeof...(Rest) > 0) {
		store_multi_preinst_float<Rest...>(insts, cur_data,
						   reg_names_rest);
	}
}

/* Save a single floating-point register's value after instruction execution by
 * generating store_float instructions into a zero-initialized buffer. */
template <typename T>
void store_single_afterinst_float(std::vector<uint32_t> &insts,
				  c_data &cur_data, const std::string &reg_name)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << __func__ << " : " << reg_name << " not found in data\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];
	cur_data.map_afterinst_typed_value[reg_name] = make_zero_buffer<T>(1);

	void *data = cur_data.map_afterinst_typed_value[reg_name].get();
	store_float<T>(insts, data, vd);
}

/* Recursively save multiple floating-point registers' post-instruction values. */
template <typename T, typename... Rest>
void store_multi_afterinst_float(std::vector<uint32_t> &insts, c_data &cur_data,
				 std::vector<std::string> reg_names)
{
	store_single_afterinst_float<T>(insts, cur_data, *reg_names.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());

	if constexpr (sizeof...(Rest) > 0) {
		store_multi_afterinst_float<Rest...>(insts, cur_data,
						     reg_names_rest);
	}
}

/* Opt-in floating-point CSR mode for the vector.float test set.  Call instead
 * of init_vector_program(): it enables fcsr.frm randomization/recording (frm
 * replaces the fixed-point vcsr in the data file) while leaving the integer
 * vector flow and its RNG stream untouched. */
inline void init_float_program()
{
	g_float_frm_mode = true;
	init_vector_program();
}

/* vfrm_scope (the RAII rounding-mode scope for a native golden model) lives in
 * vector_common.h now, so that vector-layer sets whose golden is bit-exact can
 * opt into frm without including this f-register datapath layer. */
#endif
