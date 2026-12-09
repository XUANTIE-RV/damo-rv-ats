/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/vector_common.h"

// vfncvtbf16.f.f.w: narrowing convert FP32 -> BF16 (Zvfbfmin extension).
// Encoding shares the VFUNARY0 funct6 (0x12) and OPFVV funct3 with the
// generic vfncvt.f.f.w, but uses the dedicated vs1 selector 0x1D (11101).
// fflags are asserted: spec Exceptions "Overflow, Underflow, Inexact,
// Invalid" -- change_f's per-element flags for the rounded path, sNaN -> NV
// on the NaN path (qNaN raises nothing), sticky-OR over active elements
// plus a randomly pre-accrued pattern (flag preservation).
static uint64_t g_fflags_gold = 0;
const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x12, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x1D, true, RegClass::NotReg, "vs1" },
	{ 14, 12, OPFVV, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

int check_illegal(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int vd = cur_data.map_reg_index["vd"];
	int illegal = !(VectorRegValidator::validate(
		VregOperand::one_pow(vd), { VregOperand::two_pow(vs2) }, vm_bit,
		Presets::NARROW));
	// Reserved encoding: SEW must be 16 (BF16). Any other SEW is illegal.
	illegal = illegal || (vector_cfg.sew != sew_e16);
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts2, typename Td> int run_self_result(c_data &cur_data)
{
	g_fflags_gold = 0;
	int vm_bit = cur_data.map_reg_index["vm"];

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

		// vfncvtbf16.f.f.w: FP32 -> BF16, rounded per fcsr.frm by change_f.
		if (vs2_data[j].m_is_nan()) {
			// Any NaN (sNaN or qNaN) -> canonical NaN in BF16.
			if (vs2_data[j].m_is_snan())
				g_fflags_gold |= NV_FLAG;
			Td cnan;
			cnan.m_set_exp((1ull << cnan.exp_bit) - 1);
			cnan.m_set_man(1ull << (cnan.man_bit - 1));
			selfcheck_data[j] = cnan;
		} else {
			/* Bit-exact narrowing instead of a native cast: the host cast to a
			 * 16-bit format goes through a soft-float routine that mis-rounds
			 * RMM and saturates on overflow instead of producing an infinity,
			 * so it cannot serve as a golden once frm is swept.  change_f takes
			 * frm explicitly and rounds on the significand itself. */
			int fflag = 0;
			Td out = change_f<Ts2, Td>(vector_cfg.frm, 0,
						   vs2_data[j], fflag);
			selfcheck_data[j] = out;
			/* UF patch: change_f misses UF on the denormal-source
			 * tiny-result path; IEEE tininess-after-rounding applies. */
			g_fflags_gold |= (uint64_t)change_f_flags_uf_patch(
				vs2_data[j], out, fflag, vector_cfg.frm);
		}
	}
	return 0;
}

template <typename Ts2, typename Td>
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

	load_multi_vector<Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.lmul, lmul_pow(vector_cfg.lmul, 1), lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vlenb });

	store_multi_preinst_vector<Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.lmul, lmul_pow(vector_cfg.lmul, 1), lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vlenb });

	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);
	frm_set_precondition(insts);
	csrrw(insts, CSR_FFLAGS, fflags_preset);

	insts.push_back(vector_cfg.inst);
	int fflags_slot = fflags_readback(insts);

	store_multi_afterinst_vector<Td>(insts, cur_data, { "vd" },
					 { vector_cfg.lmul },
					 { vector_cfg.len });

	restore_context(insts);

	run_instruction(insts);

	unpack_multi_after_run<Td, Ts2, uint8_t>(
		cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.len, vector_cfg.len, vlenb });

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	save_multi_preinst_value_to_common<Td, Ts2, uint8_t>(
		cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.len, vector_cfg.len, vlenb });

	run_self_result<Ts2, Td>(cur_data);
	relax_agnostic<Td>(
		cur_data, "vd", vector_cfg.len,
		vreg_overlap_forced_agnostic(cur_data.map_reg_index["vd"], 0,
					     cur_data.map_reg_index["vs2"], 1));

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
		true); /* bit-exact change_f golden: frm at every SEW */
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
			// Source FP32 (EEW 32) -> Destination BF16 (EEW 16).
			has_error = per_run<c_check_f<float, uint32_t>,
					    c_check_f<bf16, uint16_t> >(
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
