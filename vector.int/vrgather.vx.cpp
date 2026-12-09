/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/vector_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x0C, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Int, "rs1" },
	{ 14, 12, OPIVX, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

int check_illegal(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int vd = cur_data.map_reg_index["vd"];
	ValidationConfig config = { .check_align = true,
				    .check_overlap = true,
				    .check_vm = true,
				    .force_no_overlap = true };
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

	Ts2 *vs2_data = static_cast<Ts2 *>(
		cur_data.map_preinst_typed_value["vs2"].get());

	// x[rs1] is XLEN bits, treated as unsigned
	uint64_t *rs1_data = static_cast<uint64_t *>(
		cur_data.map_preinst_typed_value["rs1"].get());

	// Calculate VLMAX: total elements in the register group
	// vlenb is VLENB (bytes), so VLMAX = total_bytes / bytes_per_element
	uint64_t total_bytes = (vector_cfg.lmul < 4) ?
				       (vlenb * (1 << vector_cfg.lmul)) :
				       (vlenb / (1 << (8 - vector_cfg.lmul)));
	uint64_t VLMAX = total_bytes / (1 << vector_cfg.sew);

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

	// The index value from scalar register (full XLEN bits, treated as unsigned)
	uint64_t index = *rs1_data;

	for (int j = 0; j < vector_cfg.len; j++) {
		int row = j / 8;
		int col = j % 8;
		if (j < vector_cfg.vstart ||
		    (!vm_bit && !(vm_data[row] & (1ull << col)))) {
			continue;
		}

		// vd[i] = (x[rs1] >= VLMAX) ? 0 : vs2[x[rs1]]
		if (index >= VLMAX) {
			selfcheck_data[j] = 0;
		} else {
			selfcheck_data[j] = static_cast<Td>(vs2_data[index]);
		}
	}
	return 0;
}

template <typename Ts1, typename Ts2, typename Td>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	// Calculate VLMAX: total elements in the register group
	// vrgather can read vs2 at any index < VLMAX, so vs2 must have VLMAX elements
	// vlenb is VLENB (bytes), so VLMAX = total_bytes / bytes_per_element
	uint64_t total_bytes = (vector_cfg.lmul < 4) ?
				       (vlenb * (1 << vector_cfg.lmul)) :
				       (vlenb / (1 << (8 - vector_cfg.lmul)));
	uint64_t vlmax = total_bytes / (1 << vector_cfg.sew);

	if (random_mode) {
		cur_data.register_type_with_random<Ts2>("vs2", vlmax);
		cur_data.register_type_with_random<Td>("vd", vector_cfg.len);
		cur_data.register_type_with_random<uint64_t>("rs1", 1);
		if (cur_data.map_reg_index["vm"] == 0)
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
		{ vector_cfg.len, vlmax, vlenb });

	load_multi_int<uint64_t>(insts, cur_data, { "rs1" });

	store_multi_preinst_int<uint64_t>(insts, cur_data, { "rs1" });

	store_multi_preinst_vector<Td, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs2", "vm" },
		{ vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vlmax, vlenb });

	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);

	insts.push_back(vector_cfg.inst);

	store_multi_afterinst_int<uint64_t>(insts, cur_data, { "rs1" });

	store_multi_afterinst_vector<Td>(insts, cur_data, { "vd" },
					 { vector_cfg.lmul },
					 { vector_cfg.len });

	restore_context(insts);

	run_instruction(insts);

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	save_multi_preinst_value_to_common<Td, Ts2, uint8_t, uint64_t>(
		cur_data, { "vd", "vs2", "vm", "rs1" },
		{ vector_cfg.len, vlmax, vlenb, 1 });

	run_self_result<Ts1, Ts2, Td>(cur_data);
	relax_agnostic<Td>(cur_data, "vd", vector_cfg.len);

	int is_error =
		check_multi_error<Td>(cur_data, { "vd" }, { vector_cfg.len });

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

		int has_error = 0;
		switch (vector_cfg.sew) {
		case sew_e8:
			has_error = per_run<uint8_t, uint8_t, uint8_t>(
				it, cur_cfg, cur_data);
			break;
		case sew_e16:
			has_error = per_run<uint16_t, uint16_t, uint16_t>(
				it, cur_cfg, cur_data);
			break;
		case sew_e32:
			has_error = per_run<uint32_t, uint32_t, uint32_t>(
				it, cur_cfg, cur_data);
			break;
		case sew_e64:
			has_error = per_run<uint64_t, uint64_t, uint64_t>(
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
