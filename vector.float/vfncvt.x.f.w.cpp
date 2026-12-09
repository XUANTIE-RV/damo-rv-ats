/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/float_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x12, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x11, true, RegClass::NotReg, "vs1" },
	{ 14, 12, OPFVV, true, RegClass::NotReg, "funct3" },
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
	int vd = cur_data.map_reg_index["vd"];
	int illegal = !(VectorRegValidator::validate(
		VregOperand::one_pow(vd), { VregOperand::two_pow(vs2) }, vm_bit,
		Presets::NARROW));
	illegal = illegal || (vector_cfg.sew <= sew_e8);
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts2, typename Td> int run_self_result(c_data &cur_data)
{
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

	g_fflags_gold = 0;
	vfrm_scope frm_scope(vector_cfg.frm);
	uint64_t cvt_flags = 0;
	for (int j = 0; j < vector_cfg.len; j++) {
		int row = j / 8;
		int col = j % 8;
		if (j < vector_cfg.vstart ||
		    (!vm_bit && !(vm_data[row] & (1ull << col)))) {
			continue;
		}

		// vfncvt.x.f.w: double-width float → signed integer (current rounding mode, default RNE)
		if (vs2_data[j].m_is_nan()) {
			selfcheck_data[j] = std::numeric_limits<Td>::max(),
			cvt_flags |= 0x10;
		} else if (vs2_data[j].m_is_inf()) {
			selfcheck_data[j] =
				(vs2_data[j].m_get_sign()) ?
					std::numeric_limits<Td>::min() :
					std::numeric_limits<Td>::max(),
			cvt_flags |= 0x10;
		} else {
			double orig =
				static_cast<double>(vs2_data[j].m_data.fdata);
			// Round per the dynamic rounding mode
			double val = std::nearbyint(orig);
			// Out-of-range clips and raises NV only: NX is raised
			// solely when NV is not set, so the host rounding of an
			// out-of-range operand must not leak into the golden.
			if (val > static_cast<double>(
					  std::numeric_limits<Td>::max())) {
				selfcheck_data[j] =
					std::numeric_limits<Td>::max();
				cvt_flags |= 0x10;
			} else if (val <
				   static_cast<double>(
					   std::numeric_limits<Td>::min())) {
				selfcheck_data[j] =
					std::numeric_limits<Td>::min();
				cvt_flags |= 0x10;
			} else {
				selfcheck_data[j] = static_cast<Td>(val);
				if (val != orig)
					cvt_flags |= 0x01;
			}
		}
	}
	g_fflags_gold = cvt_flags;
	return 0;
}

template <typename Ts2, typename Td>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	if (random_mode) {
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
	fflags_set_precondition(insts);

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
			has_error =
				per_run<c_check_f<float, uint32_t>, int16_t>(
					it, cur_cfg, cur_data);
			break;
		case sew_e32:
			has_error =
				per_run<c_check_f<double, uint64_t>, int32_t>(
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
