/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/float_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x1C, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Vector, "vs1" },
	{ 14, 12, OPFVV, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

/* Golden accumulator of the floating-point exception flags (NV on
 * NaN per quiet/signaling semantics); reset each run_self_result. */
static uint64_t g_fflags_gold = 0;

int check_illegal(c_data &cur_data)
{
	int vs2 = cur_data.map_reg_index["vs2"];
	int vs1 = cur_data.map_reg_index["vs1"];
	int vd = cur_data.map_reg_index["vd"];
	int vm_bit = cur_data.map_reg_index["vm"];
	ValidationConfig config = { .check_align = true,
				    .check_overlap = true };
	int illegal = !(VectorRegValidator::validate(
		VregOperand::mask_dest(vd),
		{ VregOperand::one_pow(vs1), VregOperand::one_pow(vs2) },
		vm_bit, config));
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts1, typename Ts2> int run_self_result(c_data &cur_data)
{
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
		c_data::process_from_common<uint8_t>(
			cur_data.map_preinst_reg_value["vd"]);
	uint8_t *selfcheck_data = static_cast<uint8_t *>(
		cur_data.map_selfcheck_typed_value["vd"].get());

	g_fflags_gold = 0;
	vfrm_scope frm_scope(vector_cfg.frm);
	for (int j = 0; j < vector_cfg.len; j++) {
		if (j < vector_cfg.vstart) {
			continue;
		}
		if (!vm_bit && !((vm_data[j / 8] >> (j % 8)) & 1)) {
			continue;
		}

		int result =
			(vs2_data[j].m_data.fdata != vs1_data[j].m_data.fdata) ?
				1 :
				0;

		int byte_idx = j / 8;
		int bit_idx = j % 8;
		if (result)
			selfcheck_data[byte_idx] |= (1u << bit_idx);
		else
			selfcheck_data[byte_idx] &= ~(1u << bit_idx);
	}

	uint8_t *uncheck_data = static_cast<uint8_t *>(
		cur_data.map_afterinst_typed_value["vd"].get());
	for (int j = vector_cfg.len; j < vlenb * 8; j++) {
		int byte_idx = j / 8;
		int bit_idx = j % 8;
		selfcheck_data[byte_idx] |= uncheck_data[byte_idx] &
					    (1u << bit_idx);
	}

	g_fflags_gold = frm_scope.flags();
	return 0;
}

template <typename Ts1, typename Ts2>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	if (random_mode) {
		cur_data.register_type_with_random<Ts1>("vs1", vector_cfg.len);
		cur_data.register_type_with_random<Ts2>("vs2", vector_cfg.len);
		cur_data.register_type_with_random<uint8_t>("vd", vlenb);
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

	load_multi_vector<uint8_t, Ts1, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ lmul_m1, vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vlenb, vector_cfg.len, vector_cfg.len, vlenb });

	store_multi_preinst_vector<uint8_t, Ts1, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ lmul_m1, vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vlenb, vector_cfg.len, vector_cfg.len, vlenb });

	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);
	frm_set_precondition(insts);
	fflags_set_precondition(insts);

	insts.push_back(vector_cfg.inst);

	int fflags_slot = fflags_readback(insts);

	store_multi_afterinst_vector<uint8_t>(insts, cur_data, { "vd" },
					      { lmul_m1 }, { vlenb });

	restore_context(insts);
	run_instruction(insts);

	unpack_multi_after_run<uint8_t, Ts1, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vlenb, vector_cfg.len, vector_cfg.len, vlenb });

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	save_multi_preinst_value_to_common<uint8_t, Ts1, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vlenb, vector_cfg.len, vector_cfg.len, vlenb });

	run_self_result<Ts1, Ts2>(cur_data);

	relax_mask_agnostic(cur_data, "vd", vector_cfg.len);

	int is_error =
		check_multi_error<uint8_t>(cur_data, { "vd" }, { vlenb });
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
					    c_check_f<fp16, uint16_t> >(
				it, cur_cfg, cur_data);
			break;
		case sew_e32:
			has_error = per_run<c_check_f<float, uint32_t>,
					    c_check_f<float, uint32_t> >(
				it, cur_cfg, cur_data);
			break;
		case sew_e64:
			has_error = per_run<c_check_f<double, uint64_t>,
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
