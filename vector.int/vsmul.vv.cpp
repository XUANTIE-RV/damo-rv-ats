/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/vector_common.h"

/* Per-iteration golden accumulator for the sticky vxsat flag: set to 1 when
 * any active destination element saturates, reset at the top of
 * run_self_result().  Expected post vxsat = randomized precondition OR this
 * accumulator (see check_vxsat() in vector_common.h). */
static uint64_t g_vxsat_gold = 0;

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x27, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Vector, "vs1" },
	{ 14, 12, OPIVV, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

int check_illegal(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int vs1 = cur_data.map_reg_index["vs1"];
	int vd = cur_data.map_reg_index["vd"];
	ValidationConfig config = { .check_align = true,
				    .check_overlap = true,
				    .check_vm = true };
	int illegal = !(
		VectorRegValidator::validate(VregOperand::one_pow(vd),
					     {
						     VregOperand::one_pow(vs1),
						     VregOperand::one_pow(vs2),
					     },
					     vm_bit, config));
	print_illegal_status(illegal);
	return illegal;
}

template <typename Ts1, typename Ts2, typename Td>
int run_self_result(c_data &cur_data)
{
	g_vxsat_gold = 0;
	int vm_bit = cur_data.map_reg_index["vm"];
	int SEW = sizeof(Ts2) * 8;

	Ts1 *vs1_data = static_cast<Ts1 *>(
		cur_data.map_preinst_typed_value["vs1"].get());
	Ts2 *vs2_data = static_cast<Ts2 *>(
		cur_data.map_preinst_typed_value["vs2"].get());

	uint8_t *vm_data;
	if (!vm_bit)
		vm_data = static_cast<uint8_t *>(
			cur_data.map_preinst_typed_value["vm"].get());

	cur_data.map_selfcheck_typed_value["vd"] =
		c_data::process_from_common<Td>(
			cur_data.map_preinst_reg_value["vd"]);
	Td *selfcheck_data = static_cast<Td *>(
		cur_data.map_selfcheck_typed_value["vd"].get());

	int vxrm = vector_cfg.vxrm;
	using UT = typename std::make_unsigned<Td>::type;
	Td max_val = static_cast<Td>((static_cast<UT>(1) << (SEW - 1)) - 1);
	Td min_val = static_cast<Td>(static_cast<UT>(1) << (SEW - 1));

	for (int j = 0; j < vector_cfg.len; j++) {
		int row = j / 8;
		int col = j % 8;
		if (j < vector_cfg.vstart ||
		    (!vm_bit && !(vm_data[row] & (1ull << col))))
			continue;

		int d = SEW - 1;
		if constexpr (sizeof(Td) == 8) {
			__int128 product = static_cast<__int128>(vs2_data[j]) *
					   static_cast<__int128>(vs1_data[j]);
			__uint128_t uproduct =
				static_cast<__uint128_t>(product);
			uint64_t r = 0;
			if (vxrm == 0) {
				r = (uproduct >> (d - 1)) & 1;
			} else if (vxrm == 1) {
				uint64_t low_bits =
					uproduct & ((static_cast<__uint128_t>(1)
						     << (d - 1)) -
						    1);
				r = ((uproduct >> (d - 1)) & 1) &
				    (low_bits != 0 || ((uproduct >> d) & 1));
			} else if (vxrm == 2) {
				r = 0;
			} else {
				uint64_t low_bits =
					uproduct &
					((static_cast<__uint128_t>(1) << d) -
					 1);
				r = !((uproduct >> d) & 1) & (low_bits != 0);
			}
			__int128 shifted = (product >> d) + r;
			if (shifted > max_val) {
				selfcheck_data[j] = max_val;
				g_vxsat_gold = 1;
			} else if (shifted < min_val) {
				selfcheck_data[j] = min_val;
				g_vxsat_gold = 1;
			} else
				selfcheck_data[j] = static_cast<Td>(shifted);
		} else if constexpr (sizeof(Td) == 4) {
			int64_t product = static_cast<int64_t>(vs2_data[j]) *
					  static_cast<int64_t>(vs1_data[j]);
			uint64_t uproduct = static_cast<uint64_t>(product);
			uint64_t r = 0;
			if (vxrm == 0)
				r = (uproduct >> (d - 1)) & 1;
			else if (vxrm == 1) {
				uint64_t low = uproduct &
					       ((1ULL << (d - 1)) - 1);
				r = ((uproduct >> (d - 1)) & 1) &
				    (low != 0 || ((uproduct >> d) & 1));
			} else if (vxrm == 2)
				r = 0;
			else {
				uint64_t low = uproduct & ((1ULL << d) - 1);
				r = !((uproduct >> d) & 1) & (low != 0);
			}
			int64_t shifted = (product >> d) + r;
			if (shifted > max_val) {
				selfcheck_data[j] = max_val;
				g_vxsat_gold = 1;
			} else if (shifted < min_val) {
				selfcheck_data[j] = min_val;
				g_vxsat_gold = 1;
			} else
				selfcheck_data[j] = static_cast<Td>(shifted);
		} else if constexpr (sizeof(Td) == 2) {
			int32_t product = static_cast<int32_t>(vs2_data[j]) *
					  static_cast<int32_t>(vs1_data[j]);
			uint32_t uproduct = static_cast<uint32_t>(product);
			uint32_t r = 0;
			if (vxrm == 0)
				r = (uproduct >> (d - 1)) & 1;
			else if (vxrm == 1) {
				uint32_t low = uproduct & ((1U << (d - 1)) - 1);
				r = ((uproduct >> (d - 1)) & 1) &
				    (low != 0 || ((uproduct >> d) & 1));
			} else if (vxrm == 2)
				r = 0;
			else {
				uint32_t low = uproduct & ((1U << d) - 1);
				r = !((uproduct >> d) & 1) & (low != 0);
			}
			int32_t shifted = (product >> d) + r;
			if (shifted > max_val) {
				selfcheck_data[j] = max_val;
				g_vxsat_gold = 1;
			} else if (shifted < min_val) {
				selfcheck_data[j] = min_val;
				g_vxsat_gold = 1;
			} else
				selfcheck_data[j] = static_cast<Td>(shifted);
		} else {
			int16_t product = static_cast<int16_t>(vs2_data[j]) *
					  static_cast<int16_t>(vs1_data[j]);
			uint16_t uproduct = static_cast<uint16_t>(product);
			uint16_t r = 0;
			if (vxrm == 0)
				r = (uproduct >> (d - 1)) & 1;
			else if (vxrm == 1) {
				uint16_t low = uproduct & ((1U << (d - 1)) - 1);
				r = ((uproduct >> (d - 1)) & 1) &
				    (low != 0 || ((uproduct >> d) & 1));
			} else if (vxrm == 2)
				r = 0;
			else {
				uint16_t low = uproduct & ((1U << d) - 1);
				r = !((uproduct >> d) & 1) & (low != 0);
			}
			int16_t shifted = (product >> d) + r;
			if (shifted > max_val) {
				selfcheck_data[j] = max_val;
				g_vxsat_gold = 1;
			} else if (shifted < min_val) {
				selfcheck_data[j] = min_val;
				g_vxsat_gold = 1;
			} else
				selfcheck_data[j] = static_cast<Td>(shifted);
		}
	}
	return 0;
}

template <typename Ts1, typename Ts2, typename Td>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);
	if (random_mode) {
		cur_data.register_type_with_random<Ts1>("vs1", vector_cfg.len);
		cur_data.register_type_with_random<Ts2>("vs2", vector_cfg.len);
		cur_data.register_type_with_random<Td>("vd", vector_cfg.len);
		if (!cur_data.map_reg_index["vm"])
			cur_data.register_type_with_random<uint8_t>("vm",
								    vlenb);
		cur_data.set_value_to_cfg(cur_cfg);
		cur_cfg.DESC = cur_data.get_DESC_from_inst(vop_inst_fields,
							   vector_cfg.inst);
		if (record_mode)
			global_cfg.push_back(cur_cfg);
	} else {
		cur_data.set_value_from_cfg(cur_cfg);
	}

	global_flag_ptr->illegal = check_illegal(cur_data);
	std::vector<uint32_t> insts;
	save_context(insts);
	vreg_initialize(insts);

	load_multi_vector<Td, Ts1, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vector_cfg.lmul, vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });
	store_multi_preinst_vector<Td, Ts1, Ts2, uint8_t>(
		insts, cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vector_cfg.lmul, vector_cfg.lmul, vector_cfg.lmul, lmul_m1 },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });

	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);
	csrrw(insts, CSR_VXRM, vector_cfg.vxrm);
	vxsat_set_precondition(insts);
	insts.push_back(vector_cfg.inst);
	int vxsat_slot = vxsat_readback(insts);

	store_multi_afterinst_vector<Td>(insts, cur_data, { "vd" },
					 { vector_cfg.lmul },
					 { vector_cfg.len });
	restore_context(insts);
	run_instruction(insts);

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	save_multi_preinst_value_to_common<Td, Ts1, Ts2, uint8_t>(
		cur_data, { "vd", "vs1", "vs2", "vm" },
		{ vector_cfg.len, vector_cfg.len, vector_cfg.len, vlenb });
	run_self_result<Ts1, Ts2, Td>(cur_data);
	relax_agnostic<Td>(cur_data, "vd", vector_cfg.len);

	int is_error =
		check_multi_error<Td>(cur_data, { "vd" }, { vector_cfg.len });
	is_error |= check_vxsat(cur_data, vxsat_slot, g_vxsat_gold);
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
			has_error = per_run<int8_t, int8_t, int8_t>(it, cur_cfg,
								    cur_data);
			break;
		case sew_e16:
			has_error = per_run<int16_t, int16_t, int16_t>(
				it, cur_cfg, cur_data);
			break;
		case sew_e32:
			has_error = per_run<int32_t, int32_t, int32_t>(
				it, cur_cfg, cur_data);
			break;
		case sew_e64:
			has_error = per_run<int64_t, int64_t, int64_t>(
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
