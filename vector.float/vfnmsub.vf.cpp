/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/float_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x2B, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Float, "rs1" },
	{ 14, 12, OPFVF, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

/* Golden accumulator of the floating-point exception flags raised
 * by this round's active elements; reset each run_self_result. */
static uint64_t g_fflags_gold = 0;

int check_illegal(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int rs1 = cur_data.map_reg_index["rs1"];
	int vd = cur_data.map_reg_index["vd"];
	ValidationConfig config = { .check_align = true,
				    .check_overlap = true,
				    .check_vm = true };
	int illegal = !(
		VectorRegValidator::validate(VregOperand::one_pow(vd),
					     {
						     VregOperand::one_pow(vs2),
					     },
					     vm_bit, config));
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts1, typename Ts2, typename Td>
int run_self_result(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int rs1 = cur_data.map_reg_index["rs1"];
	int vd = cur_data.map_reg_index["vd"];
	int SEW = sizeof(Ts2) * 8;

	Ts1 *rs1_data = static_cast<Ts1 *>(
		cur_data.map_preinst_typed_value["rs1"].get());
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

	g_fflags_gold = 0;
	vfrm_scope frm_scope(vector_cfg.frm);
	for (int j = 0; j < vector_cfg.len; j++) {
		int row = j / 8;
		int col = j % 8;

		if (j < vector_cfg.vstart ||
		    (!vm_bit && !(vm_data[row] & (1ull << col)))) {
			continue;
		}

		// vfnmsub.vf: vd[i] = -(f[rs1] * vd[i]) + vs2[i]
		//            = fma(-rs1, vd, vs2)
		Td vd_orig = selfcheck_data[j];
		Td tmp;
		if constexpr (std::is_same_v<typename Td::value_type, double>) {
			tmp.m_data.fdata = std::fma(-rs1_data->m_data.fdata,
						    vd_orig.m_data.fdata,
						    vs2_data[j].m_data.fdata);
		} else {
			// For fp16 and float, promote to double for exact
			// fused multiply-add (double has enough mantissa bits
			// to represent the exact product without rounding)
			Td ta = rs1_data[0];
			ta.m_set_sign(ta.m_get_sign() ^ 1);
			Td tb = vd_orig;
			Td tc = vs2_data[j];
			uint64_t ef = 0;
			tmp = fma_exact<Td>(ta, tb, tc, vector_cfg.frm, ef);
			g_fflags_gold |= ef;
		}
		selfcheck_data[j] = tmp;
	}
	if constexpr (std::is_same_v<typename Td::value_type, double>)
		g_fflags_gold = frm_scope.flags();
	return 0;
}

template <typename Ts1, typename Ts2, typename Td>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	if (random_mode) {
		cur_data.register_type_with_random<Ts2>("vs2", vector_cfg.len);
		cur_data.register_type_with_random<Td>("vd", vector_cfg.len);
		cur_data.register_type_with_random<Ts1>("rs1", 1);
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
	}

	global_flag_ptr->illegal = check_illegal(cur_data);

	std::vector<uint32_t> insts;

	save_context(insts);
	vreg_initialize(insts);

	load_multi_vector<Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vlenb });

	load_multi_float<Ts1>(insts, cur_data, { "rs1" });

	store_multi_preinst_float<Ts1>(insts, cur_data, { "rs1" });

	store_multi_preinst_vector<Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vlenb });

	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);
	frm_set_precondition(insts);
	fflags_set_precondition(insts);

	insts.push_back(vector_cfg.inst);

	int fflags_slot = fflags_readback(insts);

	store_multi_afterinst_float<Ts1>(insts, cur_data, { "rs1" });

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

	save_multi_preinst_value_to_common<Ts1, Td, Ts2, uint8_t>(
		cur_data, { "rs1", "vd", "vs2", "vm" },
		{ 1, vector_cfg.len, vector_cfg.len, vlenb });

	run_self_result<Ts1, Ts2, Td>(cur_data);
	relax_agnostic<Td>(cur_data, "vd", vector_cfg.len);

	int is_error =
		check_multi_error<Td>(cur_data, { "vd" }, { vector_cfg.len });
	is_error |= check_fflags(cur_data, fflags_slot, g_fflags_gold);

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
	init_float_program();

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
		case sew_e8:
			break;
		case sew_e16:
			has_error = per_run<c_check_f<fp16, uint16_t>,
					    c_check_f<fp16, uint16_t>,
					    c_check_f<fp16, uint16_t> >(
				it, cur_cfg, cur_data);
			break;
		case sew_e32:
			has_error = per_run<c_check_f<float, uint32_t>,
					    c_check_f<float, uint32_t>,
					    c_check_f<float, uint32_t> >(
				it, cur_cfg, cur_data);
			break;
		case sew_e64:
			has_error = per_run<c_check_f<double, uint64_t>,
					    c_check_f<double, uint64_t>,
					    c_check_f<double, uint64_t> >(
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
