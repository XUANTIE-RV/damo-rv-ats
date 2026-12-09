/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/vector_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 29, 0x07, true, RegClass::NotReg, "nf" },
	{ 28, 28, 0x00, true, RegClass::NotReg, "mew" },
	{ 27, 26, 0x03, true, RegClass::NotReg, "mop" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Int, "rs1" },
	{ 14, 12, 0x06, true, RegClass::NotReg, "width" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, 0x07, true, RegClass::NotReg, "opcode" }
};

static constexpr int NFIELDS = 8;
static constexpr uint64_t MEM_BUF_BYTES = 8192;

/* Index EEW=32, so index EMUL = (32/SEW)*LMUL = lmul + (sew_e32 - sew) */
static int get_index_emul_signed()
{
	int tmp_lmul = (vector_cfg.lmul > 4) ? (int)vector_cfg.lmul - 8 :
					       (int)vector_cfg.lmul;
	return tmp_lmul + ((int)sew_e32 - (int)vector_cfg.sew);
}

static uint64_t get_index_emul()
{
	return lmul_pow(vector_cfg.lmul, (int)sew_e32 - (int)vector_cfg.sew);
}

int check_illegal(c_data &cur_data)
{
	int nf = cur_data.map_reg_index["nf"];
	int vm_bit = cur_data.map_reg_index["vm"];
	int vd = cur_data.map_reg_index["vd"];
	int vs2 = cur_data.map_reg_index["vs2"];

	int idx_emul_signed = get_index_emul_signed();
	if (idx_emul_signed < -3 || idx_emul_signed > 3) {
		print_illegal_status(1);
		return 1;
	}

	/* Data EMUL = LMUL (since data EEW = SEW) */
	int data_emul_signed = (vector_cfg.lmul > 4) ?
				       (int)vector_cfg.lmul - 8 :
				       (int)vector_cfg.lmul;

	if (!is_legal_nf(vd, nf + 1, vector_cfg.lmul)) {
		print_illegal_status(1);
		return 1;
	}

	/* Check vd alignment to data EMUL */
	if (data_emul_signed >= 0 && (vd % (1 << data_emul_signed)) != 0) {
		print_illegal_status(1);
		return 1;
	}

	/* Check vs2 alignment to index EMUL */
	if (idx_emul_signed >= 0 && (vs2 % (1 << idx_emul_signed)) != 0) {
		print_illegal_status(1);
		return 1;
	}

	/* Check vm: masked instruction cannot have vd overlap v0 */
	if (!is_legal_vm(vm_bit, vd)) {
		print_illegal_status(1);
		return 1;
	}

	/* Check vd + index EMUL register group size does not exceed 32 */
	int idx_group_size = (idx_emul_signed >= 0) ? (1 << idx_emul_signed) :
						      1;
	if (vs2 + idx_group_size > 32) {
		print_illegal_status(1);
		return 1;
	}

	/* For indexed segment loads, ALL nf destination register groups
	 * cannot overlap the source index register group (vs2).
	 * Data EMUL stride per field: */
	int vd_stride = (data_emul_signed >= 0) ? (1 << data_emul_signed) : 1;
	int vs2_start = vs2;
	int vs2_end = vs2 + idx_group_size;

	for (int f = 0; f < NFIELDS; f++) {
		int field_start = vd + f * vd_stride;
		int field_end = field_start + vd_stride;
		/* Check if [field_start, field_end) overlaps [vs2_start, vs2_end) */
		if (field_start < vs2_end && vs2_start < field_end) {
			print_illegal_status(1);
			return 1;
		}
	}

	int illegal = 0;
	print_illegal_status(illegal);
	return illegal;
}

template <typename Td, typename Tidx> int run_self_result(c_data &cur_data)
{
	int vm_bit = cur_data.map_reg_index["vm"];

	uint8_t *mem_data = static_cast<uint8_t *>(
		cur_data.map_reg_typed_value["mem_data"].get());

	Tidx *vs2_data = static_cast<Tidx *>(
		cur_data.map_preinst_typed_value["vs2"].get());

	uint8_t *vm_data = nullptr;
	if (!vm_bit) {
		vm_data = static_cast<uint8_t *>(
			cur_data.map_preinst_typed_value["vm"].get());
	}

	for (int f = 0; f < NFIELDS; f++) {
		std::string field_name = "vd_f" + std::to_string(f);

		cur_data.map_selfcheck_typed_value[field_name] =
			c_data::process_from_common<Td>(
				cur_data.map_preinst_reg_value[field_name]);
		Td *selfcheck_data = static_cast<Td *>(
			cur_data.map_selfcheck_typed_value[field_name].get());

		for (uint64_t j = 0; j < vector_cfg.len; j++) {
			int row = j / 8;
			int col = j % 8;

			if (j < vector_cfg.vstart ||
			    (!vm_bit && !(vm_data[row] & (1ull << col)))) {
				continue;
			}

			uint64_t byte_offset = (uint64_t)vs2_data[j] +
					       (uint64_t)f * sizeof(Td);
			selfcheck_data[j] = *(Td *)(mem_data + byte_offset);
		}
	}
	return 0;
}

template <typename Td, typename Tidx>
int per_run(int it, c_cfg &cur_cfg, c_data &cur_data)
{
	cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);

	/* Data EMUL = LMUL (EEW=SEW) */
	int data_emul_signed = (vector_cfg.lmul > 4) ?
				       (int)vector_cfg.lmul - 8 :
				       (int)vector_cfg.lmul;
	uint64_t vd_bytes;
	if (data_emul_signed >= 0)
		vd_bytes = vlenb << data_emul_signed;
	else
		vd_bytes = vlenb >> (-data_emul_signed);

	/* Per-field vector register stride */
	int vd_stride = 1;
	if (data_emul_signed > 0)
		vd_stride = 1 << data_emul_signed;

	/* Index EMUL and bytes */
	int idx_emul_signed = get_index_emul_signed();
	uint64_t idx_bytes;
	if (idx_emul_signed >= 0)
		idx_bytes = vlenb << idx_emul_signed;
	else
		idx_bytes = vlenb >> (-idx_emul_signed);
	uint64_t idx_emul = get_index_emul();

	uint64_t sew_bytes = sizeof(Td);
	uint64_t idx_sew_bytes = sizeof(Tidx);
	uint64_t mem_size = MEM_BUF_BYTES;

	if (random_mode) {
		cur_data.register_type_with_random<uint8_t>("mem_data",
							    mem_size);
		for (int f = 0; f < NFIELDS; f++) {
			std::string field_name = "vd_f" + std::to_string(f);
			cur_data.register_type_with_random<Td>(
				field_name, vd_bytes / sew_bytes);
		}
		/* Generate random index values: SEW-aligned, within mem bounds */
		cur_data.map_reg_value["vs2"] =
			std::vector<uint64_t>(idx_bytes / idx_sew_bytes);
		{
			auto &v = cur_data.map_reg_value["vs2"];
			uint64_t max_offset = mem_size - NFIELDS * sew_bytes;
			uint64_t aligned_max =
				(max_offset / sew_bytes) * sew_bytes;
			uint64_t clamp = MEM_BUF_BYTES - NFIELDS * sew_bytes;
			if (aligned_max > clamp)
				aligned_max = (clamp / sew_bytes) * sew_bytes;
			for (uint64_t i = 0; i < idx_bytes / idx_sew_bytes;
			     i++) {
				uint64_t val =
					get_rand_bound<uint64_t>(
						0, aligned_max / sew_bytes) *
					sew_bytes;
				v[i] = val;
			}
		}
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

	int vm_bit = cur_data.map_reg_index["vm"];
	int rs1 = cur_data.map_reg_index["rs1"];
	int vs2 = cur_data.map_reg_index["vs2"];
	int vd = cur_data.map_reg_index["vd"];

	std::vector<uint32_t> insts;

	save_context(insts);
	vreg_initialize(insts);

	/* Load initial data for each field register group */
	for (int f = 0; f < NFIELDS; f++) {
		std::string field_name = "vd_f" + std::to_string(f);
		cur_data.map_reg_typed_value[field_name] =
			c_data::process_from_common<Td>(
				cur_data.map_reg_value[field_name]);
		if (vd + f * vd_stride >= 32)
			continue;
		load_vector<Td>(insts, vd + f * vd_stride,
				cur_data.map_reg_typed_value[field_name].get(),
				vector_cfg.lmul, vd_bytes / sew_bytes);
	}

	if (!vm_bit) {
		load_single_vector<uint8_t>(insts, cur_data, "vm", lmul_m1,
					    vlenb);
	}

	/* Load vs2 index data */
	cur_data.map_reg_typed_value["vs2"] = c_data::process_from_common<Tidx>(
		cur_data.map_reg_value["vs2"]);
	load_vector<Tidx>(insts, vs2, cur_data.map_reg_typed_value["vs2"].get(),
			  idx_emul, idx_bytes / idx_sew_bytes);

	/* Store pre-instruction snapshots for each field */
	for (int f = 0; f < NFIELDS; f++) {
		std::string field_name = "vd_f" + std::to_string(f);
		cur_data.map_preinst_typed_value[field_name] =
			make_zero_buffer<Td>(vd_bytes / sew_bytes);
		if (vd + f * vd_stride >= 32)
			continue;
		store_vector<Td>(
			insts, vd + f * vd_stride,
			cur_data.map_preinst_typed_value[field_name].get(),
			vector_cfg.lmul, vd_bytes / sew_bytes);
	}
	if (!vm_bit) {
		cur_data.map_preinst_typed_value["vm"] =
			make_zero_buffer<uint8_t>(vlenb);
		store_vector<uint8_t>(
			insts, 0, cur_data.map_preinst_typed_value["vm"].get(),
			lmul_m1, vlenb);
	}
	cur_data.map_preinst_typed_value["vs2"] =
		make_zero_buffer<Tidx>(idx_bytes / idx_sew_bytes);
	store_vector<Tidx>(insts, vs2,
			   cur_data.map_preinst_typed_value["vs2"].get(),
			   idx_emul, idx_bytes / idx_sew_bytes);

	/* Set actual vtype and vl for the target instruction */
	vsetvli_lmul_sew(insts, vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			 vector_cfg.vma, vector_cfg.vta);
	csrrw(insts, CSR_VSTART, vector_cfg.vstart);

	/* Prepare memory source data and load base address into rs1 */
	cur_data.map_reg_typed_value["mem_data"] =
		c_data::process_from_common<uint8_t>(
			cur_data.map_reg_value["mem_data"]);
	void *mem_ptr = cur_data.map_reg_typed_value["mem_data"].get();
	load_addr_to_gpr(insts, mem_ptr, rs1,
			 cur_data.map_reg_value["mem_data"].size());

	/* Execute the vloxseg8ei32.v instruction */
	insts.push_back(vector_cfg.inst);

	/* Store post-instruction results for each field */
	for (int f = 0; f < NFIELDS; f++) {
		std::string field_name = "vd_f" + std::to_string(f);
		cur_data.map_afterinst_typed_value[field_name] =
			make_zero_buffer<Td>(vd_bytes / sew_bytes);
		if (vd + f * vd_stride >= 32)
			continue;
		store_vector<Td>(
			insts, vd + f * vd_stride,
			cur_data.map_afterinst_typed_value[field_name].get(),
			vector_cfg.lmul, vd_bytes / sew_bytes);
	}

	restore_context(insts);
	run_instruction(insts);

	int has_illegal = check_afterinst_illegal();
	if (has_illegal >= 0)
		return has_illegal;

	/* Convert preinst typed values to common format for selfcheck */
	for (int f = 0; f < NFIELDS; f++) {
		std::string field_name = "vd_f" + std::to_string(f);
		cur_data.map_preinst_reg_value[field_name] =
			c_data::process_to_common<Td>(
				cur_data.map_preinst_typed_value[field_name],
				vd_bytes / sew_bytes);
	}
	cur_data.map_preinst_reg_value["vs2"] = c_data::process_to_common<Tidx>(
		cur_data.map_preinst_typed_value["vs2"],
		idx_bytes / idx_sew_bytes);
	if (!vm_bit) {
		cur_data.map_preinst_reg_value["vm"] =
			c_data::process_to_common<uint8_t>(
				cur_data.map_preinst_typed_value["vm"], vlenb);
	}

	run_self_result<Td, Tidx>(cur_data);
	/* Every field register of a segment follows the same mask policy
	 * (norm:vector_masked_inactive_behavior). */
	for (int f = 0; f < NFIELDS; f++)
		relax_agnostic<Td>(cur_data, "vd_f" + std::to_string(f),
				   vector_cfg.len);

	std::vector<std::string> check_names;
	std::vector<uint64_t> check_sizes;
	for (int f = 0; f < NFIELDS; f++) {
		check_names.push_back("vd_f" + std::to_string(f));
		check_sizes.push_back(vector_cfg.len);
	}

	int is_error =
		check_multi_error<Td>(cur_data, check_names, check_sizes);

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
			has_error = per_run<uint8_t, uint32_t>(it, cur_cfg,
							       cur_data);
			break;
		case sew_e16:
			has_error = per_run<uint16_t, uint32_t>(it, cur_cfg,
								cur_data);
			break;
		case sew_e32:
			has_error = per_run<uint32_t, uint32_t>(it, cur_cfg,
								cur_data);
			break;
		case sew_e64:
			has_error = per_run<uint64_t, uint32_t>(it, cur_cfg,
								cur_data);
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
