/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/float_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x33, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Vector, "vs1" },
	{ 14, 12, OPFVV, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

// =============================================================================
// vfwredosum.vs: Widening ordered floating-point sum reduction
// vd[0] = (((vs1[0] + promote(vs2[0])) + promote(vs2[1])) + ...)
// vs2 elements are SEW-width, promoted to 2*SEW before adding.
// vs1[0] and vd[0] are 2*SEW-width.
// Strictly ordered: additions performed in element order.
// Masked-off elements do not participate.
// vstart != 0 raises illegal instruction exception.
// SEW must be < e64 (2*SEW must exist).
// =============================================================================
/* Golden accumulator of the floating-point exception flags raised
 * by this reduction; reset each run_self_result. */
static uint64_t g_fflags_gold = 0;

int check_illegal(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int vs1 = cur_data.map_reg_index["vs1"];
	int vd = cur_data.map_reg_index["vd"];
	ValidationConfig config = {
		.check_align = true,
		.check_vstart = true,
		.check_source_eew = true,
	};
	int illegal = !(VectorRegValidator::validate(
			      VregOperand::none(),
			      {
				      VregOperand::scalar_pow(vs1, 1),
				      VregOperand::one_pow(vs2),
			      },
			      vm_bit, config)) ||
		      vector_cfg.sew >= sew_e64;
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts2, typename Td> int run_self_result(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];

	Td *vs1_data = static_cast<Td *>(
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

	// Initialize accumulator with scalar operand vs1[0] (2*SEW-width)
	Td accumulator = vs1_data[0];

	g_fflags_gold = 0;
	vfrm_scope frm_scope(vector_cfg.frm);
	for (int j = 0; j < vector_cfg.len; j++) {
		int row = j / 8;
		int col = j % 8;
		// Skip inactive elements (masked off)
		if (!vm_bit && !(vm_data[row] & (1ull << col))) {
			continue;
		}

		// Widening ordered sum: promote vs2[j] from SEW to 2*SEW,
		// then add to accumulator
		Td promoted;
		promoted.m_data.fdata = static_cast<typename Td::value_type>(
			vs2_data[j].m_data.fdata);
		accumulator = accumulator + promoted;
	}

	// If vl=0, no operation is performed and vd is not updated
	if (vector_cfg.len > 0)
		selfcheck_data[0] = accumulator;
	g_fflags_gold = frm_scope.flags();
	return 0;
}

template <typename Ts2, typename Td>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	if (random_mode) {
		// vs1 and vd are scalar operands (2*SEW-width), stored in single vector register
		cur_data.register_type_with_random<Td>("vs1", vlenb);
		cur_data.register_type_with_random<Ts2>("vs2", vector_cfg.len);
		cur_data.register_type_with_random<Td>("vd", vlenb);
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

	// vs1 and vd use lmul_m1 (scalar operands, 2*SEW-width)
	// vs2 uses vector_cfg.lmul (SEW-width vector)
	load_multi_vector<Td, Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ lmul_m1, lmul_m1, vector_cfg.lmul, lmul_m1 },
		{ vlenb, vlenb, vector_cfg.len, vlenb });

	store_multi_preinst_vector<Td, Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ lmul_m1, lmul_m1, vector_cfg.lmul, lmul_m1 },
		{ vlenb, vlenb, vector_cfg.len, vlenb });

	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);
	frm_set_precondition(insts);
	fflags_set_precondition(insts);

	insts.push_back(vector_cfg.inst);

	int fflags_slot = fflags_readback(insts);

	store_multi_afterinst_vector<Td>(insts, cur_data, { "vd" }, { lmul_m1 },
					 { vlenb });

	restore_context(insts);

	run_instruction(insts);

	unpack_multi_after_run<Td, Td, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vlenb, vlenb, vector_cfg.len, vlenb });

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	save_multi_preinst_value_to_common<Td, Td, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vlenb, vlenb, vector_cfg.len, vlenb });

	run_self_result<Ts2, Td>(cur_data);
	relax_tail_agnostic<Td>(cur_data, "vd", 1, vlenb);

	int is_error = check_multi_error<Td>(cur_data, { "vd" }, { vlenb });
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
					    c_check_f<float, uint32_t> >(
				it, cur_cfg, cur_data);
			break;
		case sew_e32:
			has_error = per_run<c_check_f<float, uint32_t>,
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
