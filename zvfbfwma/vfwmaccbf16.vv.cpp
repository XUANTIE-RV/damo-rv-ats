/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/vector_common.h"

// vfwmaccbf16.vv: vector BF16 widening multiply-accumulate (Zvfbfwma).
// Each pair of BF16 values from vs1/vs2 is multiplied and the unrounded
// product is added to the FP32 accumulate value in vd. funct6 0x3B (111011).
// fflags are asserted: spec Exceptions "Overflow, Underflow, Inexact,
// Invalid". The golden runs native fp32 hardware arithmetic under
// vfrm_scope (the bf16 product is exact, one rounding on the add, fused
// semantics), so scope.flags() captures the per-active-element flags
// exactly; sticky-OR with a randomly pre-accrued pattern.
static uint64_t g_fflags_gold = 0;
const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x3B, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Vector, "vs1" },
	{ 14, 12, OPFVV, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

int check_illegal(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int vs1 = cur_data.map_reg_index["vs1"];
	int vd = cur_data.map_reg_index["vd"];
	int illegal = !(VectorRegValidator::validate(
			      VregOperand::two_pow(vd),
			      {
				      VregOperand::one_pow(vs1),
				      VregOperand::one_pow(vs2),
			      },
			      vm_bit, Presets::WIDEN_ACC)) ||
		      (vd == vs1) || (vd == vs2);
	// Reserved encoding: SEW must be 16 (BF16). Any other SEW is illegal.
	illegal = illegal || (vector_cfg.sew != sew_e16);
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts1, typename Ts2, typename Td>
int run_self_result(c_data &cur_data)
{
	vfrm_scope frm_scope(vector_cfg.frm);

	int vm_bit = cur_data.map_reg_index["vm"];
	Ts1 *vs1_data = static_cast<Ts1 *>(
		cur_data.map_preinst_typed_value["vs1"].get());
	Ts2 *vs2_data = static_cast<Ts2 *>(
		cur_data.map_preinst_typed_value["vs2"].get());
	uint8_t *vm_data;
	if (!vm_bit) {
		vm_data = static_cast<uint8_t *>(
			cur_data.map_preinst_typed_value["vm"].get());
	}
	cur_data.map_selfcheck_typed_value["vd"] =
		c_data::process_from_common<Td>(
			cur_data.map_preinst_reg_value["vd"]);
	Td *selfcheck_data = static_cast<Td *>(
		cur_data.map_selfcheck_typed_value["vd"].get());

	for (int j = 0; j < vector_cfg.len; j++) {
		int row = j / 8;
		int col = j % 8;
		if (j < vector_cfg.vstart ||
		    (!vm_bit && !(vm_data[row] & (1ull << col)))) {
			continue;
		}
		// vfwmaccbf16.vv: vd[i] = (bf16(vs1[i]) * bf16(vs2[i])) + vd[i].
		// The BF16 product (<=15 mantissa bits) is exact in FP32, so a
		// single FP32 rounding occurs on the add, matching fused FMA.
		Td vd_orig = selfcheck_data[j];
		Td tmp;
		tmp.m_data.fdata = static_cast<typename Td::value_type>(
					   vs1_data[j].m_data.fdata) *
					   static_cast<typename Td::value_type>(
						   vs2_data[j].m_data.fdata) +
				   vd_orig.m_data.fdata;
		selfcheck_data[j] = tmp;
	}
	g_fflags_gold = frm_scope.flags();
	return 0;
}

template <typename Ts1, typename Ts2, typename Td>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);
	uint64_t fflags_preset = 0;
	if (random_mode) {
		/* ~half the iterations pre-accrue a nonzero sticky pattern
		 * to prove the instruction preserves previously accrued
		 * flags; the rest clear fflags before the tested word. */
		fflags_preset = (get_rand_bound<int>(0, 1) == 0) ?
					get_rand_bound<int>(1, 31) :
					0;
		cur_cfg.CSR["fflags"] = fflags_preset;
		cur_data.register_type_with_random<Ts1>("vs1", vector_cfg.len);
		cur_data.register_type_with_random<Ts2>("vs2", vector_cfg.len);
		cur_data.register_type_with_random<Td>("vd", vector_cfg.len);
		if (!cur_data.map_reg_index["vm"])
			cur_data.register_type_with_random<uint8_t>("vm",
								    vlenb);
		cur_data.set_value_to_cfg(cur_cfg);
		cur_cfg.DESC = cur_data.get_DESC_from_inst(vop_inst_fields,
							   vector_cfg.inst);
		if (record_mode) {
			global_cfg.push_back(cur_cfg);
		}
	} else {
		cur_data.set_value_from_cfg(cur_cfg);
		fflags_preset = cur_cfg.CSR.count("fflags") ?
					cur_cfg.CSR.at("fflags") :
					0;
	}
	global_flag_ptr->illegal = check_illegal(cur_data);
	std::vector<uint32_t> insts;
	save_context(insts);
	vreg_initialize(insts);
	load_multi_vector<Td, Ts1, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ lmul_pow(vector_cfg.lmul, 1), vector_cfg.lmul,
		  vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });
	store_multi_preinst_vector<Td, Ts1, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ lmul_pow(vector_cfg.lmul, 1), vector_cfg.lmul,
		  vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });
	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);
	frm_set_precondition(insts);
	csrrw(insts, CSR_FFLAGS, fflags_preset);
	insts.push_back(vector_cfg.inst);
	int fflags_slot = fflags_readback(insts);
	store_multi_afterinst_vector<Td>(insts, cur_data, { "vd" },
					 { lmul_pow(vector_cfg.lmul, 1) },
					 { vector_cfg.len });
	restore_context(insts);
	run_instruction(insts);
	unpack_multi_after_run<Td, Ts1, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });
	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;
	save_multi_preinst_value_to_common<Td, Ts1, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });
	run_self_result<Ts1, Ts2, Td>(cur_data);
	relax_agnostic<Td>(
		cur_data, "vd", vector_cfg.len,
		vreg_overlap_forced_agnostic(cur_data.map_reg_index["vd"], 1,
					     cur_data.map_reg_index["vs1"],
					     cur_data.map_reg_index["vs2"], 0));
	int is_error =
		check_multi_error<Td>(cur_data, { "vd" }, { vector_cfg.len });
	is_error |= check_fflags(cur_data, fflags_slot,
				 (uint64_t)fflags_preset | g_fflags_gold);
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
	vector_frm_opt_in(
		true); /* golden is native fp32: the bf16 product is exact, one rounding */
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
		int has_error = 0;
		switch (vector_cfg.sew) {
		case sew_e16:
			// vs1/vs2 = BF16 (EEW 16), vd = FP32 (EEW 32).
			has_error = per_run<c_check_f<bf16, uint16_t>,
					    c_check_f<bf16, uint16_t>,
					    c_check_f<float, uint32_t> >(
				it, cur_cfg, cur_data);
			break;
		default:
			break;
		}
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
