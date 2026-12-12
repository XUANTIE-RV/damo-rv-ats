/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "../common/float_common.h"

const std::vector<InstField> vop_inst_fields = {
	{ 31, 26, 0x31, true, RegClass::NotReg, "funct6" },
	{ 25, 25, 0x00, false, RegClass::NotReg, "vm" },
	{ 24, 20, 0x00, false, RegClass::Vector, "vs2" },
	{ 19, 15, 0x00, false, RegClass::Vector, "vs1" },
	{ 14, 12, OPFVV, true, RegClass::NotReg, "funct3" },
	{ 11, 7, 0x00, false, RegClass::Vector, "vd" },
	{ 6, 0, opcode_vector, true, RegClass::NotReg, "opcode" }
};

// =============================================================================
// vfwredusum.vs: Widening unordered floating-point sum reduction
// norm:vfwredosum_vfwredusum_op_reduction reduces the SEW-width elements as in
// the single-width case, and the spec note makes vfwredusum.vs behave
// analogously to vfredusum.vs: norm:vfredusum_op lets the implementation
// realise the reduction as ANY binary reduction tree, rounding each node to a
// format at least as precise as SEW, and optionally adding one extra additive
// identity. The exact result bits are therefore implementation-defined for
// general float operands, and a bit-exact comparison against full-random
// operands would false-fail a correct tree-reduction DUT.
// To keep the bit-exact check valid without over-constraining it, the stimulus
// is restricted to exactly-representable integers whose every partial sum is
// also exact, so any reduction order and any intermediate precision >= SEW
// collapse to identical bits (see gen_unordered_sum_stimulus below).
// vs2 elements are SEW-width, promoted to 2*SEW before adding.
// vs1[0] and vd[0] are 2*SEW-width.
// vstart != 0 raises illegal instruction exception.
// SEW must be < e64 (2*SEW must exist).
// =============================================================================
/* Golden accumulator of the floating-point exception flags raised
 * by this reduction; reset each run_self_result. */
static uint64_t g_fflags_gold = 0;

/* Order/precision-independent stimulus for the unordered sum reduction.
 *
 * Because norm:vfredusum_op (inherited by vfwredusum per the spec note)
 * permits any reduction tree, any intermediate format at least as precise as
 * SEW, and one optional additive identity, the result bits for general float
 * operands are implementation-defined and a bit-exact ordered-sum golden would
 * false-fail a conforming DUT that reduces in a different order. Restricting
 * the operands to exactly-representable integers whose every partial sum stays
 * exact makes any reduction order and any intermediate precision >= SEW
 * collapse to the identical bits, so the bit-exact check remains valid and
 * just as strict.
 *
 *   - vs2 lanes and the vs1[0] scalar seed are NON-NEGATIVE integers, with
 *     vs2[0] and vs1[0] forced >= 1, so every partial sum is an exact integer
 *     and the total is >= 1: it can never be a signed zero, whose sign would
 *     otherwise depend on both reduction order and rounding mode (x + (-x) is
 *     +0.0 under RNE but -0.0 under RDN). Forcing vs2[0] >= 1 also covers the
 *     legal vs1==vs2 alias, where the vs2 load (last) also sets the seed.
 *   - magnitudes are bounded so vs1[0] + vl * vs2 stays inside the exactly-
 *     representable integer range of both the SEW source format and the
 *     (wider) 2*SEW destination format.
 *   - exact integer additions raise no exception flags, so the golden fflags
 *     stay 0 and match any conforming reduction order. */
template <typename Ts2, typename Td>
void gen_unordered_sum_stimulus(c_data &cur_data, uint64_t len)
{
	/* Significand precision (bits) of the source and destination formats:
	 * every integer with |v| <= 2^precision is exactly representable. */
	constexpr int ps = fp_traits<typename Ts2::value_type>::man_bits + 1;
	constexpr int pd = fp_traits<typename Td::value_type>::man_bits + 1;
	const uint64_t src_max = (ps >= 63) ? ~0ull : (1ull << ps);
	const uint64_t dst_max = (pd >= 63) ? ~0ull : (1ull << pd);

	/* Per-lane bound keeping (len + 1) operands inside the exact range of
	 * the destination and each vs2 lane inside the SEW source range. The
	 * floor only guards a degenerate draw and is not reached for any
	 * supported VLEN/SEW/LMUL. */
	uint64_t m = dst_max / (len + 1);
	if (m > src_max)
		m = src_max;
	if (m < 1)
		m = 1;

	std::vector<uint64_t> vs2_raw;
	vs2_raw.reserve(len);
	for (uint64_t j = 0; j < len; j++) {
		int64_t lo = (j == 0) ? 1 : 0;
		int64_t v = get_rand_bound<int64_t>(lo, (int64_t)m);
		Ts2 e;
		e.m_data.fdata =
			static_cast<typename Ts2::value_type>((double)v);
		vs2_raw.push_back(save_to_uint64<Ts2>(e));
	}
	cur_data.map_reg_value["vs2"] = std::move(vs2_raw);

	/* Only lane 0 of vs1 is read (the scalar seed); the other lanes are
	 * don't-care, so keep the random fill and override lane 0 with a
	 * positive integer that guarantees a non-zero total. */
	int64_t seed = get_rand_bound<int64_t>(1, (int64_t)m);
	Td s;
	s.m_data.fdata = static_cast<typename Td::value_type>((double)seed);
	cur_data.map_reg_value["vs1"][0] = save_to_uint64<Td>(s);
}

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

		// Widening unordered sum: ordered accumulation. With the
		// exact-integer stimulus every partial sum is exact, so this
		// equals any reduction tree the DUT may choose bit-for-bit.
		// Promote vs2[j] from SEW to 2*SEW, then add to accumulator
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
		/* Widening only: keep the 2*SEW scalar vs1 out of the SEW vs2
		 * register group. On overlap vs1[0] is the 2*SEW
		 * reinterpretation of two packed SEW lanes -- a huge value that
		 * makes the sum inexact and reduction-order dependent, so no
		 * bit-exact golden exists for it. The overlap stays legal (any
		 * vector register may be the scalar operand); it simply has no
		 * deterministic unordered result, so re-draw vs1 elsewhere. */
		{
			int vs2r = cur_data.map_reg_index["vs2"];
			int nregs = (vector_cfg.lmul <= 3) ?
					    (1 << vector_cfg.lmul) :
					    1;
			int vs1r = cur_data.map_reg_index["vs1"];
			if (vs1r >= vs2r && vs1r < vs2r + nregs) {
				int nv;
				do {
					nv = get_rand_bound<int>(0, 31);
				} while (nv >= vs2r && nv < vs2r + nregs);
				vector_cfg.inst =
					(vector_cfg.inst & ~(0x1fu << 15)) |
					((uint32_t)nv << 15);
				cur_data.set_value_from_inst(vop_inst_fields,
							     vector_cfg.inst);
			}
		}
		// vs1 and vd are scalar operands (2*SEW-width), stored in single vector register
		cur_data.register_type_with_random<Td>("vs1", vlenb);
		cur_data.register_type_with_random<Td>("vd", vlenb);
		if (!cur_data.map_reg_index["vm"])
			cur_data.register_type_with_random<uint8_t>("vm",
								    vlenb);
		// Exact-integer stimulus: fills vs2 and overrides the vs1[0]
		// scalar seed so the unordered sum is order/precision
		// independent (see gen_unordered_sum_stimulus).
		gen_unordered_sum_stimulus<Ts2, Td>(cur_data, vector_cfg.len);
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

	/* Load order matters under the legal reduction register aliasing
	 * (norm:vreduction_vd_overlap_vs): a later load overwrites an earlier
	 * one sharing a physical register. The random vd fill and the v0 mask
	 * must not clobber the exact-integer operands, so vd and vm load first
	 * and the sources last, with vs2 -- the reduction input whose
	 * exactness the golden relies on -- loaded very last. vs1 and vd are
	 * 2*SEW-wide scalar operands (lmul_m1); vs2 is the SEW-wide vector. */
	load_multi_vector<Td, uint8_t, Td, Ts2>(
		insts, cur_data, { "vd", "vm", "vs1", "vs2" },
		{ lmul_m1, lmul_m1, lmul_m1, vector_cfg.lmul },
		{ vlenb, vlenb, vlenb, vector_cfg.len });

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
