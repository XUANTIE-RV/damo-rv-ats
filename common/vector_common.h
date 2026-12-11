/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __vector_common__
#define __vector_common__

/* The baremetal artifact generator belongs to the vector pattern: it emits a
 * "zero all vector registers" + vsetvli/vxrm prologue and records the golden
 * result as a vector register the baremetal side reads back with vse8.v.  Opt
 * framework.h into it (before that header is parsed) and include it here, so the
 * recording hooks are live for this layer and for everything derived from it
 * (the vector floating-point and vector-crypto layers).  Layers that cannot
 * produce such an artifact - the scalar layer, and any layer whose destination
 * is not a vector register - leave the macro at 0 and reject --baremetal at
 * their init entry instead. */
#define DAMO_BAREMETAL_GEN 1
#include "baremetal_gen.h"

#include "framework.h"
#include "float_type.h"

#define OPIVV 0x0
#define OPFVV 0x1
#define OPMVV 0x2
#define OPIVI 0x3
#define OPIVX 0x4
#define OPFVF 0x5
#define OPMVX 0x6
#define OPCFG 0x7

#define opcode_vector 0x57

#define CSR_VSTART 0x008
#define CSR_VXSAT 0X009 //Vector Fixed-Point Saturation Flag
#define CSR_VXRM 0x00A //Vector Fixed-Point Rounding Mode Register
#define CSR_VCSR 0x00F //Vector Control and Status Register
#ifndef CSR_FFLAGS
#define CSR_FFLAGS 0x001 //Floating-Point Accrued Exception Flags
#endif
#ifndef CSR_FRM
#define CSR_FRM 0x002 //Floating-Point Dynamic Rounding Mode
#endif
#ifndef CSR_FCSR
#define CSR_FCSR 0x003 //Floating-Point Control and Status (frm+fflags)
#endif
#define CSR_VL 0xC20
#define CSR_VTYPE 0xC21
#define CSR_VLENB 0xC22

uint64_t vlenb = 0; // Vector Length in Bytes

#define lmul_m1 0
#define lmul_m2 1
#define lmul_m4 2
#define lmul_m8 3
#define lmul_mf8 5
#define lmul_mf4 6
#define lmul_mf2 7

// lmul value to name mapping
const char *lmul_str(uint8_t lmul)
{
	switch (lmul) {
	case lmul_m1:
		return "m1";
	case lmul_m2:
		return "m2";
	case lmul_m4:
		return "m4";
	case lmul_m8:
		return "m8";
	case lmul_mf8:
		return "mf8";
	case lmul_mf4:
		return "mf4";
	case lmul_mf2:
		return "mf2";
	default:
		return "unknown";
	}
}

#define sew_e8 0
#define sew_e16 1
#define sew_e32 2
#define sew_e64 3

/* ELEN: the widest SEW the vector extensions modelled here support (64).  It,
 * not VLEN, bounds which fractional LMUL/SEW pairs an implementation is
 * REQUIRED to accept: norm:vtype_sew_val mandates SEW_MIN..LMUL*ELEN for a
 * given fractional LMUL, and norm:vtype_vill_val lets an implementation set
 * vtype.vill for any vtype it does not support, which then traps every later
 * vtype-dependent vector instruction (norm:vtype_vill_op).  A pair with
 * SEW > LMUL*ELEN is therefore implementation defined and must not be drawn as
 * legal by the shared generator: with ELEN=64 the pairs mf8+e16, mf8+e32,
 * mf4+e32, mf4+e64 and mf2+e64 sit outside the required envelope, while
 * mf8+e8, mf4+e8/e16 and mf2+e8/e16/e32 sit inside it. */
constexpr uint64_t ELEN = 64;

/* Layer opt-in for the implementation-defined pairs above: an extension whose
 * own spec mandates support for one of them registers a predicate here, so the
 * generator draws that pair and the validator stops predicting SIGILL for it.
 * Null by default, which keeps every layer inside the required envelope.  Keep
 * a predicate as narrow as the spec clause it cites - registering one turns an
 * optional configuration into a hard assertion on the DUT. */
bool (*wide_fractional_lmul_ok)(uint64_t lmul, uint64_t sew) = nullptr;

/* True when SEW lies inside the envelope an implementation must support at the
 * given LMUL.  Integral LMUL is never gated here, and the reserved encoding 4
 * is rejected by the callers themselves. */
static inline bool sew_within_elen(uint64_t lmul, uint64_t sew)
{
	if (lmul < lmul_mf8)
		return true;
	/* ELEN >> (8 - lmul) is LMUL*ELEN in bits: mf8 -> 8, mf4 -> 16,
	 * mf2 -> 32.  8 << sew is SEW in bits: e8 -> 8 .. e64 -> 64. */
	return (ELEN >> (8 - lmul)) >= (8 << sew);
}

/* Legality of a (lmul, sew) pair as seen by both the generator and the
 * validator: inside the ELEN envelope, or mandated by the running layer.  Both
 * sites must ask this one question - gating only the generator makes the
 * validator mis-predict SIGILL, and gating only the validator lets a compliant
 * DUT set vill and trap the whole iteration. */
static inline bool fractional_lmul_supported(uint64_t lmul, uint64_t sew)
{
	if (sew_within_elen(lmul, sew))
		return true;
	return wide_fractional_lmul_ok && wide_fractional_lmul_ok(lmul, sew);
}

// sew value to name mapping
const char *sew_str(uint8_t sew)
{
	switch (sew) {
	case sew_e8:
		return "e8";
	case sew_e16:
		return "e16";
	case sew_e32:
		return "e32";
	case sew_e64:
		return "e64";
	default:
		return "unknown";
	}
}

// vxrm value to name mapping
const char *vxrm_str(uint8_t vxrm)
{
	switch (vxrm) {
	case 0:
		return "RNU round to nearest-up";
	case 1:
		return "RNE round to nearest-even";
	case 2:
		return "RDN round down";
	case 3:
		return "ROD round to odd";
	default:
		return "unknown";
	}
}

// vxsat value to name mapping
const char *vxsat_str(uint8_t vxsat)
{
	switch (vxsat) {
	case 0:
		return "Wrapping Mode";
	case 1:
		return "Saturation Mode";
	default:
		return "unknown";
	}
}

// vta value to name mapping
const char *vta_str(uint8_t vta)
{
	switch (vta) {
	case 0:
		return "Tail Element undisturbed";
	case 1:
		return "Tail Element Agnostic";
	default:
		return "unknown";
	}
}

// vma value to name mapping
const char *vma_str(uint8_t vma)
{
	switch (vma) {
	case 0:
		return "Masked Element undisturbed";
	case 1:
		return "Masked Element Agnostic";
	default:
		return "unknown";
	}
}

// altfmt value to name mapping (vtype[8]; selects which FP8 format is in use)
const char *altfmt_str(uint8_t altfmt)
{
	switch (altfmt) {
	case 0:
		return "E4M3";
	case 1:
		return "E5M2";
	default:
		return "unknown";
	}
}

/* Opt-in floating-point CSR mode: when set, m_rand draws fcsr.frm and
 * get_value/set_value record "frm" instead of the fixed-point "vcsr".  Default
 * false keeps the integer vector flow and its RNG stream completely unchanged.
 * Two entry points set it: init_float_program() (float_common.h, for goldens
 * written with native host arithmetic) and vector_frm_opt_in() below. */
inline bool g_float_frm_mode = false;

/* Whether frm may be drawn at every SEW instead of only e32/e64.  The e32/e64
 * restriction exists purely because a golden written with native C++ arithmetic
 * on a narrow format lowers to host libgcc soft-float, which ignores fcsr.frm -
 * so the DUT would round per frm while the golden rounded per its own default
 * and the two would drift by an ulp.  A golden that is bit-exact (change_f and
 * friends take frm as an explicit argument) has no such dependency, and the
 * narrow-format conversion sets run at SEW=e8, so they need this to get any frm
 * coverage at all. */
inline uint64_t g_frm_sew_min = sew_e32;
inline uint64_t g_frm_sew_max = sew_e64;

/* Opt a test set into frm randomization/recording without pulling in the whole
 * f-register datapath layer.  Call before init_vector_program().
 *
 * all_sew=true widens the window to every SEW and is for goldens that are
 * bit-exact (change_f and friends take frm as an explicit argument), so they
 * have no dependency on how the host rounds.
 *
 * The default window is e32..e64.  Measured host-side fidelity to fcsr.frm on
 * this toolchain, per rounding mode (RNE/RTZ/RDN/RUP/RMM):
 *   native fp32/fp64 arithmetic          all five correct
 *   double -> fp32, long double -> fp32  all five correct
 *   long double -> fp64                  RMM rounds the wrong way
 *   double -> fp16                       RMM rounds the wrong way
 *   native fp16 arithmetic               ignores frm entirely
 *   std::fma()                           ignores frm entirely
 * A golden that ends in one of the broken paths must therefore narrow the
 * window further with vector_frm_opt_in_sew() instead of drawing a mode it
 * cannot reproduce, which would report the harness as a DUT deviation. */
static inline void vector_frm_opt_in(bool all_sew = false)
{
	g_float_frm_mode = true;
	if (all_sew) {
		g_frm_sew_min = sew_e8;
		g_frm_sew_max = sew_e64;
	}
}

/* Opt in with an explicit SEW window, for goldens whose final narrowing is only
 * faithful to frm on part of the width range (see the table above). */
static inline void vector_frm_opt_in_sew(uint64_t sew_min, uint64_t sew_max)
{
	g_float_frm_mode = true;
	g_frm_sew_min = sew_min;
	g_frm_sew_max = sew_max;
}

/* RAII rounding-mode scope for a floating-point golden model.  The golden runs
 * as native code under the same RISC-V hart, so c_check_f's native operators
 * round according to the hardware fcsr.frm.  This scope programs frm to the
 * tested value (covering RNE/RTZ/RDN/RUP/RMM exactly, unlike host fesetround
 * which lacks RMM), clears the accrued fflags so the golden reads back exactly
 * the flags its own computation raises, and restores both on exit.  It lives
 * here rather than in the float datapath layer because frm is a vector-config
 * precondition (c_vector_cfg::frm) and every vector-layer set may need it. */
struct vfrm_scope {
	uint64_t saved_frm;
	uint64_t saved_fflags;

	explicit vfrm_scope(uint64_t frm)
	{
		saved_frm = CSRR(CSR_FRM);
		saved_fflags = CSRR(CSR_FFLAGS);
		CSRW(CSR_FRM, frm);
		CSRW(CSR_FFLAGS, 0);
	}

	/* Flags raised by the golden computation since the scope opened. */
	uint64_t flags() const
	{
		return CSRR(CSR_FFLAGS) & 0x1f;
	}

	~vfrm_scope()
	{
		CSRW(CSR_FRM, saved_frm);
		CSRW(CSR_FFLAGS, saved_fflags);
	}

	vfrm_scope(const vfrm_scope &) = delete;
	vfrm_scope &operator=(const vfrm_scope &) = delete;
};

struct c_vector_cfg {
	uint64_t lmul;
	uint64_t sew;
	uint64_t vma;
	uint64_t vta;
	uint64_t len;
	uint64_t vstart;
	uint64_t vxrm;
	uint64_t vxsat;
	uint32_t inst = 0;
	uint64_t rs1_data;
	/* Optional 1-bit field at vtype[8]: 0 selects the E4M3 FP8 format,
	 * 1 selects E5M2. It is a legal vtype bit, NOT a reserved one: an
	 * implementation may define vtype[8] for itself (the NOTE following
	 * norm:vtype_fields_sz allows further standard and custom vector
	 * extensions to extend these fields) and accept it, with no vill, at
	 * every legal SEW, so no legality model may treat it as reserved.
	 * Sets that do not use it ignore this bit, so it defaults to 0 and is
	 * only randomized when a test explicitly opts in via
	 * init_vector_cfg(..., randomize_altfmt=true). */
	uint64_t altfmt;
	/* fcsr.frm dynamic rounding mode (0=RNE,1=RTZ,2=RDN,3=RUP,4=RMM).
	 * Only randomized/recorded in float mode (g_float_frm_mode). */
	uint64_t frm = 0;
	/* fcsr.fflags precondition (NV/DZ/OF/UF/NX bits).  fflags is sticky, so the
	 * coverage crosses separate "raised this round" (0->1) from "already set
	 * and stays set" (1->1); the latter is unreachable without a non-zero
	 * precondition.  Defaults to 0, which reproduces the original
	 * clear-before-instruction behaviour exactly.  Replayed from CSR["fflags"];
	 * m_rand() does not draw it, so the random-mode RNG stream is untouched. */
	uint64_t fflags = 0;

	std::vector<std::string> class_name;
	std::vector<uint64_t *> class_value_ptr;

	c_vector_cfg()
	{
		class_name.push_back("lmul");
		class_value_ptr.push_back(&lmul);
		class_name.push_back("sew");
		class_value_ptr.push_back(&sew);
		class_name.push_back("len");
		class_value_ptr.push_back(&len);
		class_name.push_back("vma");
		class_value_ptr.push_back(&vma);
		class_name.push_back("vta");
		class_value_ptr.push_back(&vta);
		class_name.push_back("vstart");
		class_value_ptr.push_back(&vstart);
		class_name.push_back("vxrm");
		class_value_ptr.push_back(&vxrm);
		class_name.push_back("vxsat");
		class_value_ptr.push_back(&vxsat);
		class_name.push_back("rs1_data");
		class_value_ptr.push_back(&rs1_data);
		/* Appended last so the on-disk field order of the fields above
		* stays unchanged for any previously recorded .data files. */
		class_name.push_back("altfmt");
		class_value_ptr.push_back(&altfmt);
		class_name.push_back("frm");
		class_value_ptr.push_back(&frm);
		class_name.push_back("fflags");
		class_value_ptr.push_back(&fflags);
	}

	/* Extract vector configuration fields (lmul, sew, vta, vma, vxrm, vxsat,
	 * vl, vstart, altfmt) from a c_cfg's CSR map (vtype, vcsr, vl, vstart). */
	void set_value(const c_cfg &cfg)
	{
		INFO << "Set c_vector_cfg value from c_cfg...\n";
		for (auto t : class_value_ptr) {
			*t = 0;
		}

		auto vtype_val = cfg.CSR.find("vtype");
		auto vcsr_val = cfg.CSR.find("vcsr");
		auto vl_val = cfg.CSR.find("vl");
		auto vstart_val = cfg.CSR.find("vstart");
		if (vtype_val != cfg.CSR.end()) {
			lmul = get_bits_range(vtype_val->second, 2, 0);
			sew = get_bits_range(vtype_val->second, 5, 3);
			vta = get_bit(vtype_val->second, 6);
			vma = get_bit(vtype_val->second, 7);
			altfmt = get_bit(vtype_val->second, 8);
		} else {
			throw std::invalid_argument(
				"Error Missing 'vtype' in CSR for vector config");
		}

		if (vcsr_val != cfg.CSR.end()) {
			vxrm = get_bits_range(vcsr_val->second, 2, 1);
			vxsat = get_bit(vcsr_val->second, 0);
		}
		auto frm_val = cfg.CSR.find("frm");
		if (frm_val != cfg.CSR.end()) {
			frm = frm_val->second;
		}
		auto fflags_val = cfg.CSR.find("fflags");
		if (fflags_val != cfg.CSR.end()) {
			fflags = fflags_val->second & 0x1f;
		}

		if (vl_val != cfg.CSR.end()) {
			len = vl_val->second;
		} else {
			throw std::invalid_argument(
				"Error Missing 'vl' in CSR for vector config");
		}

		if (vstart_val != cfg.CSR.end()) {
			vstart = vstart_val->second;
		} else {
			vstart = 0;
		}

		inst = cfg.INST;
	}

	/* Pack the current vector configuration fields back into a c_cfg object,
	 * encoding vtype from lmul/sew/vta/vma/altfmt and vcsr from vxrm plus
	 * the vxsat precondition bit. */
	c_cfg get_value()
	{
		INFO << "Set c_cfg value from c_vector_cfg..." << std::endl;
		c_cfg cfg;

		auto vtype = (altfmt << 8) | (vta << 6) | (vma << 7) |
			     (sew << 3) | lmul;
		cfg.CSR["vtype"] = vtype;
		cfg.CSR["vl"] = len;
		cfg.CSR["vstart"] = vstart;
		if (g_float_frm_mode) {
			/* Float: record fcsr.frm (the rounding mode that actually
			 * affects results) in place of the fixed-point vcsr, which
			 * IEEE floating-point instructions never consult. */
			cfg.CSR["frm"] = frm;
			if (fflags) {
				cfg.CSR["fflags"] = fflags;
			}
		} else {
			/* vcsr carries vxrm in [2:1] and vxsat in bit 0, exactly
			 * what set_value() reads back for the integer flow. */
			cfg.CSR["vcsr"] = (vxrm << 1) | (vxsat ? 1 : 0);
		}
		cfg.INST = inst;

		return cfg;
	}

	/* Randomly generate a legal vector configuration (SEW, LMUL, VL, vxrm).
	 * Ensures the LMUL/SEW combination satisfies LMUL*VLEN >= SEW constraint,
	 * avoids reserved LMUL=4, and picks VL within the valid element count. */
	void m_rand()
	{
		INFO << "Randomizing Vector Configuratoin..." << std::endl;

		sew = get_rand_bound<int>(0, 3);
		lmul = get_rand_bound<int>(0, 7);

		int total_bits = (lmul < 4) ? (vlenb * (1 << lmul)) :
					      (vlenb / (1 << (8 - lmul)));
		/* Two independent bounds gate a fractional LMUL/SEW pair: total_bits
		 * carries the real vlenb and enforces VLMAX >= 1, while
		 * fractional_lmul_supported() enforces the ELEN envelope that decides
		 * what an implementation has to accept at all. */
		while (lmul == 4 || total_bits < (1 << sew) ||
		       !fractional_lmul_supported(lmul, sew)) {
			lmul = get_rand_bound<int>(0, 7);
			total_bits = (lmul < 4) ? (vlenb * (1 << lmul)) :
						  (vlenb / (1 << (8 - lmul)));
		}
		/* Randomize tail/mask agnostic policies.  Agnostic inactive
		 * elements may stay old or become all-ones (non-deterministic);
		 * relax_agnostic() accepts both in the golden check. */
		vma = get_rand_bound<int>(0, 1);
		vta = get_rand_bound<int>(0, 1);
		/* Randomize the sticky vxsat precondition (0/1).  Saturating cases
		 * inject it before the tested word and verify the accrued post value
		 * (precondition | this-round saturation); other cases neither read
		 * nor depend on it, so their vd results are unchanged. */
		vxsat = get_rand_bound<int>(0, 1);
		vxrm = get_rand_bound<int>(0, 3);
		/* fcsr.frm: drawn only in float mode so the integer RNG stream is
		 * untouched.  Valid modes 0..4 (RNE/RTZ/RDN/RUP/RMM); 5..7 reserved.
		 * fflags is a sticky output that does not affect later results, so
		 * it is verified by the golden model rather than randomized.
		 * Restricted to e32/e64: the golden's native arithmetic on narrow
		 * e16 lowers to host libgcc soft-float which ignores frm, so e16
		 * stays RNE (frm=0) to avoid false 1-ulp mismatches. */
		if (g_float_frm_mode && sew >= g_frm_sew_min &&
		    sew <= g_frm_sew_max)
			frm = get_rand_bound<int>(0, 4);
		else
			frm = 0;
		/* altfmt belongs to the FP8 sets only; keep it cleared here so
		 * unrelated sets are unaffected unless the caller explicitly opts
		 * in via init_vector_cfg(randomize_altfmt=true). */
		altfmt = 0;

		len = get_rand_bound<int>(0, (total_bits / (1 << sew)));
		/* Randomize vstart over [0, VLMAX-1] (VLMAX >= 1 is guaranteed by
		 * the LMUL/SEW constraint above).  Elements below vstart keep their
		 * pre-instruction value: golden models skip j < vstart, and the
		 * instructions that require vstart=0 (reductions, mask ops,
		 * vcompress) declare check_vstart so a non-zero vstart is predicted
		 * illegal.  vstart >= vl leaves the whole destination undisturbed.
		 * VSTART_MODE_DEFAULT="zero" pins vstart=0 instead, to focus
		 * stimulus on the legal execution path on implementations that trap
		 * on non-zero vstart (permitted by norm:vstart_vtype_dep); the
		 * default "random" keeps the draw below unchanged. */
		vstart = (vstart_mode == "zero") ?
				 0 :
				 get_rand_bound<int>(
					 0, (total_bits / (1 << sew)) - 1);
		for (int i = 0; i < class_value_ptr.size(); i++) {
			DEBUG << "- " << std::hex << class_name[i] << " =0x"
			      << *class_value_ptr[i] << std::dec << std::endl;
		}
	}

	friend std::ostream &operator<<(std::ostream &os,
					const c_vector_cfg &cfg)
	{
		std::ios_base::fmtflags saved_flags = os.flags();
		for (int i = 0; i < cfg.class_value_ptr.size(); i++) {
			os << std::hex << cfg.class_name[i] << ":"
			   << *cfg.class_value_ptr[i] << " ";
		}
		os << std::hex << "inst:" << cfg.inst;
		os.flags(saved_flags);
		return os;
	}

	friend std::istream &operator>>(std::istream &is, c_vector_cfg &cfg)
	{
		for (int i = 0; i < cfg.class_value_ptr.size(); i++) {
			is >> *cfg.class_value_ptr[i];
		}
		return is;
	}

	void print()
	{
		INFO << "Print c_vector_cfg... " << std::endl;
		INFO << "vlenb = 0x" << std::hex << vlenb << std::dec << " ("
		     << vlenb << ") " << std::endl;
		INFO << "vstart= 0x" << std::hex << vstart << std::dec << " ("
		     << vstart << ") " << std::endl;
		INFO << "vl    = 0x" << std::hex << len << std::dec << " ("
		     << len << ") " << std::endl;
		INFO << "- lmul =" << std::hex << lmul << " " << lmul_str(lmul)
		     << std::dec << std::endl;
		INFO << "- sew  =" << std::hex << sew << " " << sew_str(sew)
		     << std::dec << std::endl;
		INFO << "- vta  =" << std::hex << vta << " " << vta_str(vta)
		     << std::dec << std::endl;
		INFO << "- vma  =" << std::hex << vma << " " << vma_str(vma)
		     << std::dec << std::endl;
		INFO << "- vxrm =" << std::hex << vxrm << " " << vxrm_str(vxrm)
		     << std::dec << std::endl;
		INFO << "- vxsat=" << std::hex << vxsat << " "
		     << vxsat_str(vxsat) << std::dec << std::endl;
		INFO << "- altfmt=" << std::hex << altfmt << " "
		     << altfmt_str(altfmt) << std::dec << std::endl;
	}
};

c_flag vector_flag;
c_vector_cfg vector_cfg;
uint64_t vl_placeholder[10000];
int vl_top = 0;

/* Initialize the vector test environment: read VLENB CSR to get the vector
 * register length in bytes, and set up the global illegal-instruction flag. */
void init_vector_program()
{
	INFO << "init vector ... \n";
	vlenb = CSRR(CSR_VLENB);
	if (global_flag_ptr == nullptr)
		global_flag_ptr = new c_flag();
	*global_flag_ptr = vector_flag;
}

/* Initialize the vector configuration for a single test iteration.
 * In random mode: randomize SEW/LMUL/VL and generate a random instruction
 * encoding.  Legality is whatever that draw produced - the natural
 * SEW/LMUL/encoding distribution already covers both the legal golden path and
 * the reserved-encoding SIGILL path, and the case's per_run() asks
 * check_illegal() exactly once per iteration for the authoritative verdict.
 * In fixed mode: load configuration from the pre-recorded global_cfg array.
 * randomize_altfmt: opt-in flag for the sets whose vtype carries a 1-bit altfmt
 * field (E4M3 vs E5M2 FP8 format select) at vtype[8].  It is only randomized
 * for the sew_e8 draw and forced to 0 otherwise -- not because altfmt=1 with
 * SEW>=16 would have to raise vill on the vsetvli itself (an implementation may
 * define vtype[8] and accept it at every legal SEW), but because altfmt only
 * selects the FP8 format, so a non-zero value carries no meaning at SEW>=16 and
 * would only perturb the golden model of unrelated instructions. Left false by
 * default so every other set is unaffected. */
void init_vector_cfg(int it, c_cfg &cur_cfg, c_data &cur_data,
		     std::function<int(c_data &)> check_illegal,
		     const std::vector<InstField> vop_inst_fields,
		     bool randomize_altfmt = false)
{
	(void)check_illegal; /* per_run() calls it and assigns the result to
			      * global_flag_ptr->illegal right before the run;
			      * that single call is what bumps illegal_counter,
			      * so calling it here too would double-count. */
	if (random_mode) {
		vector_cfg.m_rand();
		if (randomize_altfmt) {
			vector_cfg.altfmt = (vector_cfg.sew == sew_e8) ?
						    get_rand_bound<int>(0, 1) :
						    0;
		}
		vector_cfg.inst = get_inst(vop_inst_fields);
		cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);
		cur_cfg = vector_cfg.get_value();
	} else {
		cur_cfg = global_cfg[it];
		vector_cfg.set_value(cur_cfg);
		cur_data.set_value_from_inst(vop_inst_fields, vector_cfg.inst);
	}

	INFO << "CSR: " << c_cfg::to_json(cur_cfg).at("CSR") << std::endl;
	vector_cfg.print();

	/* Begin baremetal iteration recording.
	 * NOTE: altfmt is not forwarded to record_vector_config(); baremetal
	 * replay of the FP8 sets would therefore always use altfmt=0.
	 * This is a known limitation of the baremetal path (out of scope for
	 * user-mode QEMU verification) and does not affect the qemu target. */
	if (global_baremetal_gen.is_enabled()) {
		global_baremetal_gen.begin_iteration(it);
		global_baremetal_gen.record_vector_config(
			vector_cfg.lmul, vector_cfg.sew, vector_cfg.len,
			vector_cfg.vstart, vector_cfg.vxrm, vector_cfg.vma,
			vector_cfg.vta);
	}
}

/* Release the slots this round took: the vector layer's own VL pool plus the
 * base-layer value/address pools. */
void reset_data()
{
	vl_top = 0;
	reset_placeholders();
}

/* ---- vxsat sticky-flag verification (fixed-point saturating cases) ----
 * vsadd/vsaddu/vssub/vssubu, vsmul and vnclip/vnclipu set vcsr.vxsat when
 * any active destination element saturates.  vxsat is sticky: the post
 * value is the precondition OR this round's saturation.  m_rand()
 * randomizes the precondition; a case injects it before the tested word,
 * reads it back after, and compares against a golden accumulator.
 * csrrw/csrr use x28-x31 scratch while the vector GPR operand pool is
 * x8-x27, so injecting/reading around the tested word clobbers no operand.
 * The readback must stay before restore_context(). */

/* Inject the randomized vxsat precondition (after vsetvli/vstart/vxrm,
 * immediately before the tested word). */
static inline void vxsat_set_precondition(std::vector<uint32_t> &insts)
{
	csrrw(insts, CSR_VXSAT, vector_cfg.vxsat);
}

/* Read back vxsat right after the tested word; returns the val_placeholder
 * slot whose value the host reads once run_instruction() has returned. */
static inline int vxsat_readback(std::vector<uint32_t> &insts)
{
	return csrr(insts, CSR_VXSAT);
}

/* Compare the read-back vxsat with the golden expectation.  sat_gold is the
 * per-iteration accumulator (1 if any active element saturated this round);
 * the expected post value is precondition | sat_gold.  Uses the non-field
 * key "vxsat" so it never collides with an instruction-field name. */
static inline int check_vxsat(c_data &cur_data, int slot, uint64_t sat_gold)
{
	uint64_t after = val_placeholder[slot] & 1;
	uint64_t expect = (vector_cfg.vxsat | sat_gold) & 1;

	cur_data.map_afterinst_typed_value["vxsat"] =
		make_zero_buffer<uint64_t>(1);
	static_cast<uint64_t *>(
		cur_data.map_afterinst_typed_value["vxsat"].get())[0] = after;

	cur_data.map_selfcheck_typed_value["vxsat"] =
		make_zero_buffer<uint64_t>(1);
	static_cast<uint64_t *>(
		cur_data.map_selfcheck_typed_value["vxsat"].get())[0] = expect;

	return check_single_error<uint64_t>(cur_data, "vxsat", 1);
}

/* Inject the randomized fcsr.frm rounding mode (float mode only), after
 * vsetvli/vstart and immediately before the tested word. */
static inline void frm_set_precondition(std::vector<uint32_t> &insts)
{
	csrrw(insts, CSR_FRM, vector_cfg.frm);
}

/* Clear the accrued floating-point exception flags before the tested word so
 * the post-instruction readback reflects only this round (fflags is sticky). */
static inline void fflags_clear(std::vector<uint32_t> &insts)
{
	csrrw(insts, CSR_FFLAGS, 0);
}

/* Establish the fflags precondition before the tested word.  With the default
 * vector_cfg.fflags == 0 this is exactly fflags_clear(); a non-zero value lets
 * the sticky "already set and stays set" coverage bins be reached. */
static inline void fflags_set_precondition(std::vector<uint32_t> &insts)
{
	csrrw(insts, CSR_FFLAGS, vector_cfg.fflags);
}

/* Read back fflags right after the tested word; returns the val_placeholder
 * slot whose value the host reads once run_instruction() has returned. */
static inline int fflags_readback(std::vector<uint32_t> &insts)
{
	return csrr(insts, CSR_FFLAGS);
}

/* Compare the read-back fflags against the golden accumulator.  fflags is
 * sticky, so the expected post value is the precondition OR the flags this
 * round raised (NV/DZ/OF/UF/NX).  With the default precondition of 0 this is
 * exactly the flags raised this round.  Uses the non-field key "fflags" so it
 * never collides with an instruction-field name. */
static inline int check_fflags(c_data &cur_data, int slot, uint64_t fflags_gold)
{
	uint64_t after = val_placeholder[slot] & 0x1f;
	uint64_t expect = (vector_cfg.fflags | fflags_gold) & 0x1f;

	cur_data.map_afterinst_typed_value["fflags"] =
		make_zero_buffer<uint64_t>(1);
	static_cast<uint64_t *>(
		cur_data.map_afterinst_typed_value["fflags"].get())[0] = after;

	cur_data.map_selfcheck_typed_value["fflags"] =
		make_zero_buffer<uint64_t>(1);
	static_cast<uint64_t *>(
		cur_data.map_selfcheck_typed_value["fflags"].get())[0] = expect;

	return check_single_error<uint64_t>(cur_data, "fflags", 1);
}

/* Load a memory address into a GPR for use by the target instruction (e.g. rs1
 * for load/store instructions). Also records the memory operand for baremetal
 * generation so the data buffer is embedded in the baremetal binary.
 * @param mem_size: size in bytes of the memory buffer pointed to by mem_ptr.
 *   Pass 0 if unknown or not applicable (e.g. store instructions). */
void load_addr_to_gpr(std::vector<uint32_t> &insts, void *mem_ptr, int gpr,
		      size_t mem_size = 0)
{
	addr_placeholder[addr_top++] = mem_ptr;
	uintptr_t data_ptr = (uintptr_t)(&(addr_placeholder[addr_top - 1]));
	load_reg(insts, data_ptr, gpr);

	if (global_baremetal_gen.is_enabled()) {
		/* For store instructions, mem_size may be 0 due to missing
		 * "mem_data" key in some .cpp files. Use a safe default
		 * (VLEN*8 bytes = 128 bytes) to ensure the mem_op is recorded
		 * so that rs1 gets set in baremetal. */
		size_t effective_size = mem_size > 0 ? mem_size : 128;
		global_baremetal_gen.record_mem_operand(gpr, mem_ptr,
							effective_size);
	}
}

//vsetvli
//0 vtypeei[10:0] rs1 111 rd 1010111

/* Generate a VSETVLI instruction to configure the vector unit with the given
 * LMUL, SEW, VMA, VTA, altfmt (the optional vtype[8] FP8 format select, 0 by
 * default so unrelated sets are unaffected; it is a legal vtype bit at every
 * SEW, see c_vector_cfg::altfmt), and requested vector length (VL).
 * Loads VL into x28 first, then emits the vsetvli encoding. */
void vsetvli_lmul_sew(std::vector<uint32_t> &insts, int lmul, int sew, int vl,
		      int vma = 0, int vta = 0, int altfmt = 0)
{
	uint32_t vtypei =
		(altfmt << 8) + (vma << 7) + (vta << 6) + (sew << 3) + lmul;
	vl_placeholder[vl_top++] = vl;
	uintptr_t ptr = (uintptr_t)(&(vl_placeholder[vl_top - 1]));
	load_reg(insts, ptr, 28);
	uint32_t inst = (vtypei << 20) + (28 << 15) + ((0b111) << 12) +
			(28 << 7) + (0b1010111);
	insts.push_back(inst);
}

void vmv_v_i(std::vector<uint32_t> &insts, uint32_t imm, uint32_t vd)
{
	// vmv.v.i vd, imm
	// [31:26]=010111 [25]=1 [24:20]=00000 [19:15]=imm [14:12]=011 [11:7]=vd [6:0]=1010111
	uint32_t inst = (0b010111 << 26) | (1 << 25) | (imm << 15) |
			(0b011 << 12) | (vd << 7) | 0b1010111;
	insts.push_back(inst);
}

/* Initialize the whole vector register file (v0-v31) per the --vreg-init
 * command-line mode: "zero" broadcasts 0 (default), "ones" broadcasts
 * all-1, "none" leaves the file untouched (prior-round residue).  The
 * all-1 fill uses vmv.v.i -1 (the 5-bit immediate 0x1F), which at SEW=e8
 * sign-extends to 0xFF in every byte.  Operand registers are afterwards
 * overwritten by load_multi_vector regardless of mode, so the mode only
 * governs non-operand registers and tail elements beyond vl. */
void vreg_initialize(std::vector<uint32_t> &insts)
{
	/* Clear vstart first: the operand load / preinst-snapshot sequence
	 * that follows must cover the full register even when the previous
	 * round trapped and left vstart non-zero.  The tested instruction's
	 * own vstart is programmed later by per_run. */
	csrrw(insts, CSR_VSTART, 0);
	if (vreg_init_mode == "none")
		return;
	uint32_t imm = (vreg_init_mode == "ones") ? 0x1F : 0;
	vsetvli_lmul_sew(insts, lmul_m1, sew_e8, vlenb);
	for (int i = 0; i < 32; i++)
		vmv_v_i(insts, imm, i);
}

/* Mask-agnostic relaxation for the golden check.  When vma=1, masked-off
 * destination elements may retain their old value OR be overwritten with
 * all-ones (SPEC norm:vreg_agnostic_op, non-deterministic).  The golden
 * selfcheck seeds them with the preinst value; here we accept the all-ones
 * alternative so the exact compare validates membership in {old, all-ones}.
 * Elements below vstart stay undisturbed regardless of vma.  Tail (vta) is
 * outside the [0,vl) compare window for element-wise cases.
 * 'force_agnostic' overrides the vma gate for the iterations where SPEC
 * norm:vreg_overlap_agn makes the instruction mask-agnostic regardless of
 * vtype.vma (source and destination groups overlap with different EEW); see
 * vreg_overlap_forced_agnostic().
 * 'accept_zero' widens the accepted set to {old, all-ones, all-zero} for
 * extensions that define a policy bit selecting zero as the agnostic write
 * value; standard RVV only ever allows {old, all-ones}, so callers that do not
 * model such a policy bit leave it false and keep the original strictness. */
template <typename Td>
void relax_agnostic(c_data &cur_data, const std::string &reg, uint64_t vl,
		    bool force_agnostic = false, bool accept_zero = false)
{
	if (vector_cfg.vma == 0 && !force_agnostic)
		return;
	if (cur_data.map_reg_index["vm"] != 0)
		return; /* unmasked: no masked-off elements */
	auto &after = cur_data.map_afterinst_typed_value[reg];
	auto &self = cur_data.map_selfcheck_typed_value[reg];
	auto &vm = cur_data.map_preinst_typed_value["vm"];
	if (!after || !self || !vm)
		return;
	Td *a = static_cast<Td *>(after.get());
	Td *s = static_cast<Td *>(self.get());
	uint8_t *m = static_cast<uint8_t *>(vm.get());
	Td ones;
	if constexpr (std::is_fundamental_v<Td>) {
		ones = static_cast<Td>(~Td(0));
	} else {
		/* c_check_f bit-level wrapper: all-ones is the storage
		 * integer filled with 1s (covers fp16/bf16/fp32/fp64). */
		ones.m_data.idata = ~typename Td::storage_type(0);
	}
	uint64_t ones_bits = save_to_uint64<Td>(ones);
	Td zero;
	if constexpr (std::is_fundamental_v<Td>) {
		zero = Td(0);
	} else {
		zero.m_data.idata = typename Td::storage_type(0);
	}
	for (uint64_t i = vector_cfg.vstart; i < vl; i++) {
		int row = i / 8, col = i % 8;
		if (m[row] & (1ull << col))
			continue; /* active element: the golden value stands */
		uint64_t bits = save_to_uint64<Td>(a[i]);
		if (bits == ones_bits)
			s[i] = ones;
		else if (accept_zero && bits == 0)
			s[i] = zero;
	}
}

/* Mask-agnostic relaxation at bit granularity, for the instructions whose
 * destination is a mask register and which can actually be masked: the
 * compares and vmsbf.m/vmsif.m/vmsof.m.  relax_agnostic() above works on Td
 * elements and therefore cannot serve a mask register, whose elements are
 * single bits, so those cases relax their mask tail inline (the bits past vl,
 * which norm:vreg_mask_tail_agn always treats as tail-agnostic regardless of
 * vta) but leave the inactive bits inside [vstart, vl) seeded with the preinst
 * value, i.e. pinned to mask-undisturbed.  norm:vector_inactive_element lets a
 * DUT overwrite them with 1s when vma=1, and norm:vreg_agnostic_op lets it
 * make that choice per element in any combination, so accept a bit the DUT set
 * and keep every other pattern a real mismatch.  Elements below vstart are
 * never agnostic, and norm:vstart_vl_dep suppresses agnostic writes entirely
 * when there is no body element, which the loop bounds handle. */
void relax_mask_agnostic(c_data &cur_data, const std::string &reg, uint64_t vl)
{
	if (vector_cfg.vma == 0)
		return;
	if (cur_data.map_reg_index["vm"] != 0)
		return; /* unmasked: no inactive elements */
	auto &after = cur_data.map_afterinst_typed_value[reg];
	auto &self = cur_data.map_selfcheck_typed_value[reg];
	auto &vm = cur_data.map_preinst_typed_value["vm"];
	if (!after || !self || !vm)
		return;
	uint8_t *a = static_cast<uint8_t *>(after.get());
	uint8_t *s = static_cast<uint8_t *>(self.get());
	uint8_t *m = static_cast<uint8_t *>(vm.get());
	/* A mask register holds VLEN bits whatever LMUL says
	 * (norm:instrgrp_vmask_disregard_vlmul), and vl of a mask-producing
	 * instruction never exceeds VLEN; clamp anyway so a bad caller cannot
	 * read past the snapshot. */
	uint64_t bits = vlenb * 8;
	if (vl > bits)
		vl = bits;
	for (uint64_t i = vector_cfg.vstart; i < vl; i++) {
		uint64_t row = i / 8, col = i % 8;
		if (!(m[row] & (1u << col)) && (a[row] & (1u << col)))
			s[row] |= (1u << col);
	}
}

/* Shared all-ones acceptance over the element range [first, last) of 'reg'.
 * An agnostic destination element may retain its old value OR be overwritten
 * with all-ones (norm:vreg_agnostic_op); the golden selfcheck seeds it with
 * the preinst value, i.e. it models only the undisturbed choice, so accept the
 * all-ones alternative when that is exactly what the DUT produced.  Nothing
 * else is accepted: any other bit pattern stays a real mismatch.  Callers are
 * responsible for keeping the range inside their own compare window. */
template <typename Td>
void accept_all_ones(c_data &cur_data, const std::string &reg, uint64_t first,
		     uint64_t last)
{
	auto &after = cur_data.map_afterinst_typed_value[reg];
	auto &self = cur_data.map_selfcheck_typed_value[reg];
	if (!after || !self)
		return;
	Td *a = static_cast<Td *>(after.get());
	Td *s = static_cast<Td *>(self.get());
	Td ones;
	if constexpr (std::is_fundamental_v<Td>) {
		ones = static_cast<Td>(~Td(0));
	} else {
		/* c_check_f bit-level wrapper: all-ones is the storage
		 * integer filled with 1s (covers fp16/bf16/fp32/fp64). */
		ones.m_data.idata = ~typename Td::storage_type(0);
	}
	uint64_t ones_bits = save_to_uint64<Td>(ones);
	for (uint64_t i = first; i < last; i++) {
		if (save_to_uint64<Td>(a[i]) == ones_bits)
			s[i] = ones;
	}
}

/* Tail-agnostic relaxation for the golden check of instructions that write
 * only element 0 of the destination register, so that every other element of
 * that register (0 < index < VLEN/SEW) is tail and follows the current vta
 * policy: SPEC norm:vreduction_tail_policy for the reductions, norm:vmv-s-x_op
 * / norm:vfmv-s-f_op for vmv.s.x / vfmv.s.f.  An agnostic tail element may
 * retain its old value OR be overwritten with all-ones, in any combination
 * (norm:vreg_agnostic_op).  The golden selfcheck seeds the whole register with
 * the preinst value, i.e. it models only the undisturbed choice; here we accept
 * the all-ones alternative so the exact compare validates membership in
 * {old, all-ones}.  norm:vstart_vl_dep suppresses agnostic writes entirely when
 * there is no body element, hence the vl/vstart gate: with vta=0, or with no
 * body, the tail must stay undisturbed and a DUT overwriting it with ones is a
 * real failure that must not be relaxed away.  'window_end' is the caller's
 * compare window and is clamped to the destination register's element capacity
 * (vlenb / sizeof(Td)): vmv.s.x and vfmv.s.f ignore LMUP and vector register
 * groups (norm:vmv-x-s_vmv-s-x_ignoreLMUP), so at LMUP>1 the elements past
 * VLEN/SEW belong to untouched sibling registers and are not tail at all. */
template <typename Td>
void relax_tail_agnostic(c_data &cur_data, const std::string &reg,
			 uint64_t first, uint64_t window_end)
{
	if (vector_cfg.vta == 0)
		return;
	if (vector_cfg.len == 0 || vector_cfg.vstart >= vector_cfg.len)
		return; /* no body element: agnostic writes are suppressed */
	uint64_t capacity = vlenb / sizeof(Td);
	uint64_t end = window_end < capacity ? window_end : capacity;
	accept_all_ones<Td>(cur_data, reg, first, end);
}

/* Tail-agnostic relaxation over an explicit element range [first, last), for
 * instructions whose tail starts at a data-dependent position inside the
 * compare window instead of at element 0.  vcompress.vm is the case in point:
 * norm:vcompress_op treats every element of vd past the packed ones as tail
 * under the current tail policy, so with vta=1 the elements in [popcount, vl)
 * may be overwritten with all-ones even though they sit inside the [0, vl)
 * window.  Unlike relax_tail_agnostic() there is no clamp to a single
 * register's capacity, because the window may span a register group; 'last'
 * must already be within the caller's window. */
template <typename Td>
void relax_tail_agnostic_span(c_data &cur_data, const std::string &reg,
			      uint64_t first, uint64_t last)
{
	if (vector_cfg.vta == 0)
		return;
	if (vector_cfg.len == 0 || vector_cfg.vstart >= vector_cfg.len)
		return; /* no body element: agnostic writes are suppressed */
	accept_all_ones<Td>(cur_data, reg, first, last);
}

/* Generate a vector unit-stride load instruction (vle8/16/32/64) to load
 * 'vl' elements from memory address 'addr' into vector register 'vd'.
 * Automatically computes EEW and width encoding from sizeof(T).
 * Sets vsetvli with the given lmul before the load. nf=0, vm=1 (unmasked).
 *
 * The vd field in the encoded instruction occupies bits [11:7] (5 bits, max 31).
 * If vd >= 32, the high bits would spill into the width field [14:12] and
 * produce a malformed vle/vse encoding, leading to undefined QEMU behavior
 * and heap corruption. Guard against this here so callers don't have to. */
template <typename T>
void load_vector(std::vector<uint32_t> &insts, uint32_t vd, void *addr,
		 int lmul, int vl)
{
	if (vd >= 32) {
		ERROR << "load_vector: vd=" << vd
		      << " out of 5-bit range, skipping instruction emit"
		      << std::endl;
		return;
	}
	uint32_t eew = 0;
	for (int tmp = sizeof(T); tmp != 1; tmp = tmp / 2, eew++)
		;

	/* Record for baremetal generation */
	if (global_baremetal_gen.is_enabled()) {
		size_t data_bytes = vl * sizeof(T);
		global_baremetal_gen.record_vector_load(vd, sizeof(T), lmul, vl,
							addr, data_bytes);
	}

	vsetvli_lmul_sew(insts, lmul, eew, vl);

	uint32_t width = eew;
	if (width != 0) {
		width = 4 + eew;
	}
	addr_placeholder[addr_top++] = addr;
	uintptr_t ptr = (uintptr_t)(&(addr_placeholder[addr_top - 1]));
	load_reg(insts, ptr, 28);
	uint32_t inst = (1 << 25) + (28 << 15) + (width << 12) + (vd << 7) +
			(0b0000111);
	insts.push_back(inst);
}

/* Load test data for a single vector register from c_data into the actual
 * vector register by generating vle instructions. Skips unmasked vm registers. */
template <typename T>
void load_single_vector(std::vector<uint32_t> &insts, c_data &cur_data,
			const std::string &reg_name, uint64_t lmul, uint64_t vl)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		DEBUG << "load multi vector:" << reg_name
		      << " not found in data\n";
		return;
	}

	if (reg_name == "vm" && cur_data.map_reg_index["vm"]) {
		DEBUG << "load multi vector: not " << reg_name << ",skip\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];

	// When vl=0, ensure at least 1 element so load_vector has a valid
	// buffer.  Instructions like vmv.x.s / vcpop.m still read vs2[0]
	// even when vl=0, and vreg_initialize has already cleared the register
	// file, so loading a single zero element is both safe and correct.
	if (cur_data.map_reg_value[reg_name].empty()) {
		cur_data.map_reg_value[reg_name].push_back(0);
	}
	uint64_t effective_vl = (vl == 0) ? 1 : vl;

	cur_data.map_reg_typed_value[reg_name] = c_data::process_from_common<T>(
		cur_data.map_reg_value[reg_name]);
	void *data = cur_data.map_reg_typed_value[reg_name].get();

	if constexpr (!std::is_fundamental_v<T>) {
		std::string storage_reg_name = "storage_" + reg_name;
		size_t elem_bits =
			fp_traits<typename T::value_type>::total_bits;
		size_t total_bytes = (elem_bits * effective_vl + 7) / 8;

		SafeVoidPtr storage_ptr =
			compact_pack_to_storage<T>(data, effective_vl);

		cur_data.map_reg_typed_value[storage_reg_name] = storage_ptr;
		load_vector<uint8_t>(insts, vd, storage_ptr.get(), lmul,
				     total_bytes);
	} else {
		load_vector<T>(insts, vd, data, lmul, effective_vl);
	}
}

/* Recursively load multiple vector registers from test data. Each type in the
 * template parameter pack corresponds to one register with its own LMUL and VL. */
template <typename T, typename... Rest>
void load_multi_vector(std::vector<uint32_t> &insts, c_data &cur_data,
		       std::vector<std::string> reg_names,
		       std::vector<uint64_t> lmuls, std::vector<uint64_t> vls)
{
	if (reg_names.size() != lmuls.size() ||
	    reg_names.size() != vls.size()) {
		throw std::runtime_error(
			"load multi vector: reg_names.size() != lmuls.size() || reg_names.size() != vls.size()");
	}

	load_single_vector<T>(insts, cur_data, *reg_names.begin(),
			      *lmuls.begin(), *vls.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());
	auto lmuls_rest = std::vector<uint64_t>(lmuls.begin() + 1, lmuls.end());
	auto vls_rest = std::vector<uint64_t>(vls.begin() + 1, vls.end());

	if constexpr (sizeof...(Rest) > 0) {
		load_multi_vector<Rest...>(insts, cur_data, reg_names_rest,
					   lmuls_rest, vls_rest);
	}
}

/* Generate a vector unit-stride store instruction (vse8/16/32/64) to store
 * 'vl' elements from vector register 'vd' to memory address 'addr'.
 * Automatically computes EEW and width encoding from sizeof(T).
 * Sets vsetvli with the given lmul before the store.
 *
 * Same vd >= 32 guard as load_vector: an out-of-range vd would corrupt the
 * width field in the encoding and trigger undefined QEMU behavior. */
template <typename T>
void store_vector(std::vector<uint32_t> &insts, uint32_t vd, void *addr,
		  int lmul, int vl)
{
	if (vd >= 32) {
		ERROR << "store_vector: vd=" << vd
		      << " out of 5-bit range, skipping instruction emit"
		      << std::endl;
		return;
	}
	uint32_t eew = 0;
	for (int tmp = sizeof(T); tmp != 1; tmp = tmp / 2, eew++)
		;
	vsetvli_lmul_sew(insts, lmul, eew, vl);

	uint32_t width = eew;
	if (width != 0) {
		width = 4 + eew;
	}
	addr_placeholder[addr_top++] = addr;
	uintptr_t ptr = (uintptr_t)(&(addr_placeholder[addr_top - 1]));
	load_reg(insts, ptr, 28);
	uint32_t inst = (1 << 25) + (28 << 15) + (width << 12) + (vd << 7) +
			(0b0100111);
	insts.push_back(inst);
}

/* Save a single vector register's content before instruction execution into
 * a zero-initialized buffer using vse instructions. Skips unmasked vm. */
template <typename T>
void store_single_preinst_vector(std::vector<uint32_t> &insts, c_data &cur_data,
				 const std::string &reg_name, uint64_t lmul,
				 uint64_t vl)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		DEBUG << "store multi preinst vector:" << reg_name
		      << " not found in data\n";
		return;
	}

	if (reg_name == "vm" && cur_data.map_reg_index["vm"]) {
		DEBUG << "store multi preinst vector: not " << reg_name
		      << ",skip \n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];

	// When vl=0, use effective_vl=1 to capture at least element 0.
	// Instructions like vmv.x.s / vcpop.m still read vs2[0] at vl=0,
	// so the selfcheck model needs the pre-instruction value.
	uint64_t effective_vl = (vl == 0) ? 1 : vl;

	cur_data.map_preinst_typed_value[reg_name] =
		make_zero_buffer<T>(effective_vl);
	void *data = cur_data.map_preinst_typed_value[reg_name].get();

	if constexpr (!std::is_fundamental_v<T>) {
		std::string storage_reg_name = "storage_" + reg_name;
		size_t elem_bits =
			fp_traits<typename T::value_type>::total_bits;
		size_t total_bytes = (elem_bits * effective_vl + 7) / 8;

		cur_data.map_preinst_typed_value[storage_reg_name] =
			make_zero_buffer<uint8_t>(total_bytes);
		void *storage_data =
			cur_data.map_preinst_typed_value[storage_reg_name].get();
		store_vector<uint8_t>(insts, vd, storage_data, lmul,
				      total_bytes);
	} else {
		store_vector<T>(insts, vd, data, lmul, effective_vl);
	}
}

/* Recursively save multiple vector registers' pre-instruction values. */
template <typename T, typename... Rest>
void store_multi_preinst_vector(std::vector<uint32_t> &insts, c_data &cur_data,
				std::vector<std::string> reg_names,
				std::vector<uint64_t> lmuls,
				std::vector<uint64_t> vls)
{
	if (reg_names.size() != lmuls.size() ||
	    reg_names.size() != vls.size()) {
		throw std::runtime_error(
			"store multi preinst vector: reg_names.size() != lmuls.size() || reg_names.size() != vls.size()");
	}

	store_single_preinst_vector<T>(insts, cur_data, *reg_names.begin(),
				       *lmuls.begin(), *vls.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());
	auto lmuls_rest = std::vector<uint64_t>(lmuls.begin() + 1, lmuls.end());
	auto vls_rest = std::vector<uint64_t>(vls.begin() + 1, vls.end());

	if constexpr (sizeof...(Rest) > 0) {
		store_multi_preinst_vector<Rest...>(
			insts, cur_data, reg_names_rest, lmuls_rest, vls_rest);
	}
}

/* Save a single vector register's content after instruction execution into
 * a zero-initialized buffer using vse instructions. Skips unmasked vm. */
template <typename T>
void store_single_afterinst_vector(std::vector<uint32_t> &insts,
				   c_data &cur_data,
				   const std::string &reg_name, uint64_t lmul,
				   uint64_t vl)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		DEBUG << "store multi afterinst vector:" << reg_name
		      << " not found in data\n";
		return;
	}

	if (reg_name == "vm" && cur_data.map_reg_index["vm"]) {
		DEBUG << "store multi afterinst vector: not " << reg_name
		      << ",skip\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];

	// When vl=0, use effective_vl=1 to capture at least element 0.
	// This mirrors the load_single_vector / store_single_preinst_vector
	// logic so the afterinst buffer is sized consistently.
	uint64_t effective_vl = (vl == 0) ? 1 : vl;

	cur_data.map_afterinst_typed_value[reg_name] =
		make_zero_buffer<T>(effective_vl);
	void *data = cur_data.map_afterinst_typed_value[reg_name].get();

	if constexpr (!std::is_fundamental_v<T>) {
		std::string storage_reg_name = "storage_" + reg_name;
		size_t elem_bits =
			fp_traits<typename T::value_type>::total_bits;
		size_t total_bytes = (elem_bits * effective_vl + 7) / 8;

		cur_data.map_afterinst_typed_value[storage_reg_name] =
			make_zero_buffer<uint8_t>(total_bytes);
		void *storage_data =
			cur_data.map_afterinst_typed_value[storage_reg_name]
				.get();
		store_vector<uint8_t>(insts, vd, storage_data, lmul,
				      total_bytes);
	} else {
		store_vector<T>(insts, vd, data, lmul, effective_vl);
	}
}

/* Recursively save multiple vector registers' post-instruction values. */
template <typename T, typename... Rest>
void store_multi_afterinst_vector(std::vector<uint32_t> &insts,
				  c_data &cur_data,
				  std::vector<std::string> reg_names,
				  std::vector<uint64_t> lmuls,
				  std::vector<uint64_t> vls)
{
	if (reg_names.size() != lmuls.size() ||
	    reg_names.size() != vls.size()) {
		throw std::runtime_error(
			"store multi afterinst vector: reg_names.size() != lmuls.size() || reg_names.size() != vls.size()");
	}

	store_single_afterinst_vector<T>(insts, cur_data, *reg_names.begin(),
					 *lmuls.begin(), *vls.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());
	auto lmuls_rest = std::vector<uint64_t>(lmuls.begin() + 1, lmuls.end());
	auto vls_rest = std::vector<uint64_t>(vls.begin() + 1, vls.end());

	if constexpr (sizeof...(Rest) > 0) {
		store_multi_afterinst_vector<Rest...>(
			insts, cur_data, reg_names_rest, lmuls_rest, vls_rest);
	}
}

/* After run_instruction() completes, unpack a single register's compact bit-packed
 * storage buffer back into its typed c_check_f[] array for both the pre-instruction
 * snapshot and the post-instruction result. Only active for non-fundamental types
 * (i.e. c_check_f<T,U>); fundamental types (uint8_t, float, etc.) are no-ops
 * because they were stored directly without bit-packing. */
template <typename T>
void unpack_single_after_run(c_data &cur_data, const std::string &reg_name,
			     uint64_t vl)
{
	if constexpr (!std::is_fundamental_v<T>) {
		std::string storage_reg_name = "storage_" + reg_name;

		// Unpack preinst snapshot: storage_xxx → typed vd/vs1/vs2 buffer
		auto preinst_storage_it =
			cur_data.map_preinst_typed_value.find(storage_reg_name);
		auto preinst_typed_it =
			cur_data.map_preinst_typed_value.find(reg_name);
		if (preinst_storage_it !=
			    cur_data.map_preinst_typed_value.end() &&
		    preinst_typed_it !=
			    cur_data.map_preinst_typed_value.end()) {
			compact_unpack_from_storage<T>(
				preinst_storage_it->second.get(), vl,
				preinst_typed_it->second.get());
			INFO << "Unpacked preinst storage for " << reg_name
			     << " (" << vl << " elements)\n";
		}

		// Unpack afterinst result: storage_xxx → typed vd buffer
		auto afterinst_storage_it =
			cur_data.map_afterinst_typed_value.find(
				storage_reg_name);
		auto afterinst_typed_it =
			cur_data.map_afterinst_typed_value.find(reg_name);
		if (afterinst_storage_it !=
			    cur_data.map_afterinst_typed_value.end() &&
		    afterinst_typed_it !=
			    cur_data.map_afterinst_typed_value.end()) {
			compact_unpack_from_storage<T>(
				afterinst_storage_it->second.get(), vl,
				afterinst_typed_it->second.get());
			INFO << "Unpacked afterinst storage for " << reg_name
			     << " (" << vl << " elements)\n";
		}
	}
}

/* Recursively unpack multiple registers' storage buffers after run_instruction().
 * Each type in the template parameter pack corresponds to one register. */
template <typename T, typename... Rest>
void unpack_multi_after_run(c_data &cur_data,
			    std::vector<std::string> reg_names,
			    std::vector<uint64_t> vls)
{
	if (reg_names.size() != vls.size()) {
		throw std::runtime_error(
			"unpack_multi_after_run: reg_names.size() != vls.size()");
	}

	unpack_single_after_run<T>(cur_data, reg_names[0], vls[0]);

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());
	auto vls_rest = std::vector<uint64_t>(vls.begin() + 1, vls.end());

	if constexpr (sizeof...(Rest) > 0) {
		unpack_multi_after_run<Rest...>(cur_data, reg_names_rest,
						vls_rest);
	}
}

/* Check the post-instruction illegal status. If the instruction was expected
 * to be illegal, verify that SIGILL was raised and reset data. If an unexpected
 * illegal signal occurred, log the error. Returns: 0 = handled illegal,
 * 1 = fatal error (early_stop), -1 = instruction was legal, proceed to check. */
int check_afterinst_illegal()
{
	if (global_flag_ptr->illegal) {
		/* Record illegal instruction for baremetal (will be skipped) */
		if (global_baremetal_gen.is_enabled()) {
			global_baremetal_gen.record_target_inst(vector_cfg.inst,
								true);
			global_baremetal_gen.end_iteration();
		}
		check_if_sigill();
		reset_data();
		if (global_flag_ptr->check_illegal_error) {
			ERROR << vector_cfg << std::endl;
			if (early_stop)
				return 1;
			global_flag_ptr->check_illegal_error = 0;
		}
		return 0;
	} else if (global_flag_ptr->check_illegal_error) {
		/* Record as illegal for baremetal */
		if (global_baremetal_gen.is_enabled()) {
			global_baremetal_gen.record_target_inst(vector_cfg.inst,
								true);
			global_baremetal_gen.end_iteration();
		}
		ERROR << vector_cfg << std::endl;
		global_flag_ptr->check_illegal_error = 0;
		/* Same as the expected-illegal branch above: this iteration is
		 * abandoned, so the placeholder slots it consumed must be
		 * released. Without this the vl/val/addr indices keep growing
		 * over every unexpected-SIGILL iteration and eventually run past
		 * the fixed size placeholder arrays, corrupting memory. */
		reset_data();
		if (early_stop)
			return 1;
		return 0;
	}

	/* Legal instruction: record target inst and end iteration for baremetal.
	 * Expected results are recorded later in check_single_error() via
	 * append_expected_to_last(), which works for all test types (vector.int/vector.float/vector.ldst/
	 * crypto) without modifying any .cpp test files. */
	if (global_baremetal_gen.is_enabled()) {
		global_baremetal_gen.record_target_inst(vector_cfg.inst, false);
		global_baremetal_gen.end_iteration();
	}
	return -1;
}

/* Compute the effective EMUL encoding by applying an emul_ratio offset to the
 * base LMUL value. The result wraps modulo 8 to stay within the 3-bit encoding.
 * emul_ratio: 0=1x, 1=2x, -1=0.5x, 2=4x, etc. */
uint64_t lmul_pow(uint64_t lmul_value, int emul_ratio)
{
	uint64_t emul = (lmul_value + emul_ratio) % 8;
	return emul;
}

/* Circular right rotation of x by 'shift' bits within SEW-bit width. */
template <typename T> T ror(T x, T shift)
{
	int SEW = sizeof(T) * 8;
	shift = shift & (SEW - 1);

	return (x >> shift) | (x << ((SEW - shift) % SEW));
}

/* Circular left rotation of x by 'shift' bits within SEW-bit width. */
template <typename T> T rol(T x, T shift)
{
	int SEW = sizeof(T) * 8;
	shift = shift & (SEW - 1);

	return ((x << (shift % SEW))) | (x >> ((SEW - shift)));
}

/* Bit-reverse: reverse the order of all bits within the SEW-bit width of x. */
template <typename T> T brev(T x)
{
	int SEW = sizeof(T) * 8;
	//printf("SEW=%d\n",SEW);
	T result = 0;
	for (int i = 0; i < SEW; ++i) {
		result |= ((x >> i) & 1) << (SEW - 1 - i);
	}
	//printf("x=%x,result=%x\n",x,result);
	return result;
}

/*
 * Vector register should aligned with the passed-in LMUL (EMUL).
 * If LMUL < 0, i.e. fractional LMUL, any vector register is allowed.
 */
int is_align(const int vd, const int lmul)
{
	return (lmul > 4 || (vd % (1 << lmul) == 0));
}

/* Destination vector register group cannot overlap source mask register. */
int is_legal_vm(int vm_bit, int vd)
{
	return (vm_bit != 0 || vd != 0);
}

int is_overlapped(const int8_t astart, int8_t asize, const int8_t bstart,
		  int8_t bsize)
{
	const int8_t aend = astart + asize;
	const int8_t bend = bstart + bsize;

	return std::max(aend, bend) - std::min(astart, bstart) < asize + bsize;
}

int is_legal_nf(int vd, int nf, int lmul)
{
	int size = (lmul < 4) ? nf << lmul : nf;
	return size <= 8 && vd + size <= 32;
}

/*
 * Vector unit-stride, strided, unit-stride segment, strided segment
 * store check function.
 *
 * Rules to be checked here:
 *   1. EMUL must within the range: 1/8 <= EMUL <= 8. (Section 7.3)
 *   2. Destination vector register number is multiples of EMUL.
 *      (Section 3.4.2, 7.3)
 *   3. The EMUL setting must be such that EMUL * NFIELDS ≤ 8. (Section 7.8)
 *   4. Vector register numbers accessed by the segment load or store
 *      cannot increment past 31. (Section 7.8)
 */
int vext_check_store(int vd, int nf, int eew)
{
	int tmp_lmul = (vector_cfg.lmul > 4) ? vector_cfg.lmul - 8 :
					       vector_cfg.lmul;
	int emul = eew - vector_cfg.sew + tmp_lmul;
	if (emul < -3 || emul > 3)
		return 0;
	if (emul < 0)
		emul = emul + 8;
	return is_align(vd, emul) && is_legal_nf(vd, nf, emul);
}

/*
 * Vector unit-stride, strided, unit-stride segment, strided segment
 * load check function.
 *
 * Rules to be checked here:
 *   1. All rules applies to store instructions are applies
 *      to load instructions.
 *   2. Destination vector register group for a masked vector
 *      instruction cannot overlap the source mask register (v0).
 *      (Section 5.3)
 */
int vext_check_load(int vd, int nf, int eew, int vm_bit)
{
	return vext_check_store(vd, nf, eew) && is_legal_vm(vm_bit, vd);
}

struct VregOperand {
	int idx; //(0,31),-1 is disable
	int emul_ratio; //operate to vector_cfg.lmul, 0=1x, 1=2x, -1=0.5x, 2=4x, etc.
	bool scalar_elem = false; //only element 0 of this register is read
	/* Read at EEW=1 rather than at SEW<<emul_ratio, i.e. the operand is a
	 * mask.  Two mask reads share one EEW so they never conflict with each
	 * other, but a mask read conflicts with any overlapping non-mask read
	 * (SPEC norm:vreg_source_eew_rsv). */
	bool mask_operand = false;

	static VregOperand none()
	{
		return { -1, 0 };
	}
	static VregOperand one_pow(int idx)
	{
		return { idx, 0 };
	}
	static VregOperand two_pow(int idx)
	{
		return { idx, 1 };
	}
	static VregOperand half(int idx)
	{
		return { idx, -1 };
	}
	static VregOperand quad(int idx)
	{
		return { idx, 2 };
	}
	static VregOperand quarter(int idx)
	{
		return { idx, -2 };
	}
	static VregOperand eight_pow(int idx)
	{
		return { idx, 3 };
	}
	static VregOperand one_of_eight(int idx)
	{
		return { idx, -3 };
	}
	static VregOperand mask_dest(int idx)
	{
		if (vector_cfg.lmul < 4)
			return { idx, -(int)vector_cfg.lmul, false, true };
		return { idx, 8 - (int)vector_cfg.lmul, false, true };
	}
	/* A source operand read as a mask, i.e. at EEW=1 (vmsbf.m and friends
	 * take a mask register as input).  emul_ratio deliberately stays at 1x so
	 * the alignment and overlap checks see exactly what one_pow() gave them;
	 * only the EEW used by norm:vreg_source_eew_rsv differs. */
	static VregOperand mask_src(int idx)
	{
		return { idx, 0, false, true };
	}
	static VregOperand custom(int idx, int emul_ratio)
	{
		return { idx, emul_ratio };
	}
	/* Source operand that contributes its element 0 only, as the .vs forms
	 * of some custom vector extensions do. It keeps the regular
	 * group extent, so the overlap check against the destination sees the
	 * whole register range the DUT rejects, but scalar_elem exempts it from
	 * the group alignment and range limits: only element 0 is read, so an
	 * unaligned register (or one whose group runs past v31) is fine as long
	 * as the group stays out of the destination group, whose writes would
	 * otherwise clobber the scalar operand. */
	static VregOperand scalar(int idx)
	{
		return { idx, 0, true };
	}
	/* Scalar element read at an EEW that is emul_ratio steps from SEW, e.g.
	 * the 2*SEW accumulator operand vs1 of a widening reduction.  Keeps
	 * scalar_elem so the alignment/range checks still skip it (only element
	 * 0 is read) while norm:vreg_source_eew_rsv sees its true EEW. */
	static VregOperand scalar_pow(int idx, int emul_ratio)
	{
		return { idx, emul_ratio, true };
	}
};

enum class ArchConstraint { NONE, WIDEN, NARROW };

struct ValidationConfig {
	bool check_align = false;
	bool check_overlap = false;
	bool check_vm = false;
	bool check_vstart = false;
	bool force_no_overlap = false;

	ArchConstraint arch_constraint = ArchConstraint::NONE;

	std::function<bool(const std::optional<VregOperand> &,
			   const std::vector<VregOperand> &)>
		custom_checker = nullptr;

	/* Whether vm=0 actually predicates the instruction.  vadc/vsbc are
	 * encoded with vm=0 but operate on and write back all body elements - v0
	 * is their carry/borrow input, not a mask (SPEC
	 * norm:vadc_vsbc_masked_write_all_elem) - so they contribute no EEW=1
	 * mask read.  Their own reserved condition is vd==v0
	 * (norm:vadc_vsbc_vd_v0_rsv), already covered by the destination check.
	 * Declared before the source-EEW flags below so existing designated
	 * initializers that stop at .predicated stay in declaration order. */
	bool predicated = true;

	/* Independently enable the norm:vreg_source_eew_rsv source-EEW check
	 * without also turning on check_vm's destination-vs-v0 (is_legal_vm)
	 * rule.  Reductions and indexed stores must apply the source-EEW
	 * reservation but have no vector destination to guard: their scalar or
	 * source operands would otherwise be rejected by is_legal_vm, which for
	 * a macro-off RVV1.0-only target would be wrong. */
	bool check_source_eew = false;

	/* The destination register group is also READ back before it is written
	 * (an accumulate/MAC).  norm:vreg_source_eew_rsv must then treat dst as
	 * a read at its own EEW, so a widening MAC whose 2*SEW accumulator
	 * group overlaps a SEW source register is reserved. */
	bool dst_is_read = false;
};

namespace Presets
{
static const ValidationConfig STANDARD = { .check_align = true,
					   .check_overlap = true,
					   .check_vm = true };

static const ValidationConfig WIDEN = { .check_align = true,
					.check_overlap = true,
					.check_vm = true,
					.arch_constraint =
						ArchConstraint::WIDEN };

/* Widening accumulate/MAC: WIDEN plus dst_is_read, because the destination is
 * read back as the accumulator at 2*SEW, so norm:vreg_source_eew_rsv has to
 * include it in the read set to catch a 2*SEW-vs-SEW overlap with vs1/vs2. */
static const ValidationConfig WIDEN_ACC = [] {
	ValidationConfig c = WIDEN;
	c.dst_is_read = true;
	return c;
}();

static const ValidationConfig NARROW = { .check_align = true,
					 .check_overlap = true,
					 .check_vm = true,
					 .arch_constraint =
						 ArchConstraint::NARROW };

static const ValidationConfig GATHER = { .check_align = true,
					 .check_overlap = true,
					 .check_vm = true,
					 .force_no_overlap = true };
}

class VectorRegValidator {
    public:
	/* SPEC norm:vreg_source_eew_rsv: an encoding is reserved if one vector
	 * register would be read at two or more different EEWs by the same
	 * instruction.  A predicated instruction (vm=0) reads v0 as its mask at
	 * EEW=1 and every other operand is read at SEW<<emul_ratio, so the test
	 * reduces to "different EEW and overlapping register range" - which also
	 * covers a source pair whose EEWs differ, e.g. the .wv forms and the
	 * EEW=16 indices of vrgatherei16.  Mask operands are EEW=1 too, so they
	 * coexist with the predication mask instead of conflicting with it.
	 * Non-predicated instructions contribute no mask read, and the
	 * destination is written rather than read so it takes no part here; its
	 * own overlap rules live in check_overlap below. */
	static bool
	check_source_eew_conflict(const ValidationConfig &config, int vm_bit,
				  const std::optional<VregOperand> &dst,
				  const std::vector<VregOperand> &sources)
	{
		struct Read {
			int idx;
			int size;
			int ratio;
			bool mask;
		};
		std::vector<Read> reads;

		if (config.predicated && vm_bit == 0)
			reads.push_back({ 0, 1, 0, true });

		/* An accumulate/MAC reads its destination back at the
		 * destination EEW before writing it, so dst joins the read set
		 * (norm:vreg_source_eew_rsv). */
		if (config.dst_is_read && dst.has_value() && dst->idx != -1)
			reads.push_back({ dst->idx,
					  get_reg_group_count(vector_cfg.lmul,
							      dst->emul_ratio),
					  dst->emul_ratio, dst->mask_operand });

		for (const auto &src : sources) {
			if (src.idx == -1)
				continue;
			/* A scalar-element operand reads element 0 of a single
			 * register, so its overlap extent is one register even
			 * when its EEW (emul_ratio) is wider - e.g. the 2*SEW
			 * accumulator vs1 of a widening reduction. */
			int size = 1;
			if (!src.scalar_elem)
				size = get_reg_group_count(vector_cfg.lmul,
							   src.emul_ratio);
			reads.push_back({ src.idx, size, src.emul_ratio,
					  src.mask_operand });
		}

		for (size_t i = 0; i < reads.size(); ++i) {
			for (size_t j = i + 1; j < reads.size(); ++j) {
				const Read &a = reads[i];
				const Read &b = reads[j];
				bool same_eew = a.mask == b.mask &&
						(a.mask || a.ratio == b.ratio);
				if (same_eew)
					continue;
				if (is_overlapped(a.idx, a.size, b.idx, b.size))
					return false;
			}
		}
		return true;
	}

	static bool validate(const std::optional<VregOperand> &dst,
			     const std::vector<VregOperand> &sources,
			     int vm_bit, ValidationConfig config)
	{
		if (config.check_vstart && vector_cfg.vstart != 0)
			return false;

		if (config.check_vm) {
			if (dst.has_value()) {
				if (!is_legal_vm(vm_bit, dst->idx))
					return false;
			}
		}
		/* Post-RVV1.0 clarification norm:vreg_source_eew_rsv, off
		 * unless VREG_SOURCE_EEW_RSV is defined.  The ratified RVV 1.0
		 * text reserves only the destination overlap with v0, which is
		 * the check_vm rule above.  The source-EEW reservation is a
		 * separate concern, so it also runs for callers that opt in
		 * through check_source_eew without a destination to guard
		 * (reductions, indexed stores).  A build opts into the whole
		 * rule via CXXFLAGS; see README "Build Option:
		 * VREG_SOURCE_EEW_RSV". */
#ifdef VREG_SOURCE_EEW_RSV
		bool eew_guard = config.check_vm || config.check_source_eew;
		if (eew_guard &&
		    !check_source_eew_conflict(config, vm_bit, dst, sources))
			return false;
#endif

		if (!check_arch_constraints(config, dst, sources))
			return false;

		if (!check_vsetvli())
			return false;

		std::vector<VregOperand> all_regs;
		if (dst.has_value() && dst.value().idx != -1)
			all_regs.push_back(dst.value());

		for (const auto &src : sources) {
			if (src.idx != -1)
				all_regs.push_back(src);
		}

		if (config.check_align) {
			for (const auto &reg : all_regs) {
				/* A scalar element source is read as one
				 * element, so neither the group alignment nor
				 * the group extent limit applies to it; its
				 * group is still checked against the
				 * destination below. */
				if (reg.scalar_elem)
					continue;

				if (!is_reg_aligned(reg.idx, vector_cfg.lmul,
						    reg.emul_ratio))
					return false;

				int size = get_reg_group_count(vector_cfg.lmul,
							       reg.emul_ratio);
				if (reg.idx + size > 32)
					return false;
				if (size > 8)
					return false;
			}
		}

		if (config.check_overlap && dst.has_value()) {
			const auto &dst_reg = dst.value();
			int dst_size = get_reg_group_count(vector_cfg.lmul,
							   dst_reg.emul_ratio);

			for (const auto &src_reg : sources) {
				if (src_reg.idx == -1)
					continue;

				int src_size = get_reg_group_count(
					vector_cfg.lmul, src_reg.emul_ratio);

				/* Scalar element source: its whole register
				 * group must stay out of the destination group,
				 * not even the very same register is allowed,
				 * otherwise the destination writes would clobber
				 * the scalar operand. */
				if (src_reg.scalar_elem) {
					bool clobbered = is_overlapped(
						dst_reg.idx, dst_size,
						src_reg.idx, src_size);
					if (clobbered)
						return false;
					continue;
				}

				bool is_same_reg = (src_reg.idx == dst_reg.idx);
				if (is_same_reg && !config.force_no_overlap)
					continue;

				if (!check_no_overlap_rule(
					    dst_reg.idx, dst_size,
					    dst_reg.emul_ratio, src_reg.idx,
					    src_size, src_reg.emul_ratio)) {
					return false;
				}
			}
		}

		if (config.custom_checker)
			if (!config.custom_checker(dst, sources))
				return false;

		return true;
	}

	static inline int get_reg_group_count(int lmul_base, int emul_ratio)
	{
		int lmul = (lmul_base > 4) ? lmul_base - 8 : lmul_base;
		int emul = lmul + emul_ratio;
		if (emul < 0)
			return 1;
		return 1 << emul;
	}

	static inline bool is_reg_aligned(int val, int lmul_base,
					  int emul_ratio)
	{
		int lmul = (lmul_base > 4) ? lmul_base - 8 : lmul_base;
		int emul = lmul + emul_ratio;
		if (emul <= -4 || emul >= 4)
			return false;
		if (emul <= 0)
			return true;
		return (val & ((1 << emul) - 1)) == 0;
	}

	static bool is_overlapped(int start_a, int size_a, int start_b,
				  int size_b)
	{
		int end_a = start_a + size_a;
		int end_b = start_b + size_b;
		return std::max(end_a, end_b) - std::min(start_a, start_b) <
		       size_a + size_b;
	}

	static bool check_no_overlap_rule(int dst_idx, int dst_size,
					  int dst_ratio, int src_idx,
					  int src_size, int src_ratio)
	{
		if (dst_size > src_size) {
			int lmul = (vector_cfg.lmul > 4) ? vector_cfg.lmul - 8 :
							   vector_cfg.lmul;
			int src_emul = lmul + src_ratio;
			if (dst_idx < src_idx && src_emul >= 0 &&
			    is_overlapped(dst_idx, dst_size, src_idx,
					  src_size) &&
			    !is_overlapped(dst_idx, dst_size,
					   src_idx + src_size, src_size)) {
				return true;
			}
			return !is_overlapped(dst_idx, dst_size, src_idx,
					      src_size);
		}

		if (dst_size < src_size) {
			if (dst_idx == src_idx) {
				return true;
			}

			if (is_overlapped(dst_idx, dst_size, src_idx,
					  src_size)) {
				return false;
			}
			return true;
		}
		return !is_overlapped(dst_idx, dst_size, src_idx, src_size);
	}

	static bool
	check_arch_constraints(const ValidationConfig &config,
			       const std::optional<VregOperand> &dst,
			       const std::vector<VregOperand> &sources)
	{
		switch (config.arch_constraint) {
		case ArchConstraint::WIDEN: {
			if (vector_cfg.lmul == lmul_m8)
				return false;
			if (vector_cfg.sew >= sew_e64)
				return false;
			if (vector_cfg.sew + 1 > sew_e64)
				return false;
			break;
		}
		case ArchConstraint::NARROW: {
			if (vector_cfg.lmul == lmul_m8)
				return false;
			if (vector_cfg.sew >= sew_e64)
				return false;
			if (vector_cfg.sew + 1 > sew_e64)
				return false;
			break;
		}
		default:
			break;
		}
		return true;
	}

	/* Validate the current vtype configuration is legal:
	 * - LMUL must not be the reserved value 4, SEW must be < 4.
	 * - For fractional LMUL, LMUL*VLEN must hold at least one SEW-wide
	 *   element (VLMAX >= 1), and SEW must stay within LMUL*ELEN unless the
	 *   running layer opted in through wide_fractional_lmul_ok. */
	static bool check_vsetvli()
	{
		if (vector_cfg.lmul == 4 || vector_cfg.sew >= 4)
			return false;
		if (vector_cfg.lmul > 4 &&
		    (((vlenb * 8) >> (8 - vector_cfg.lmul)) <
		     (8 << vector_cfg.sew)))
			return false;
		if (!fractional_lmul_supported(vector_cfg.lmul, vector_cfg.sew))
			return false;
		return true;
	}
};

/* SPEC norm:vreg_overlap_agn: when the source and destination vector
 * register groups overlap and their EEWs differ, the instruction is mask-
 * and tail-agnostic regardless of the vtype.vma/vta settings, because an
 * implementation cannot preserve the old bytes of a destination that shares
 * registers with a differently-sized source.  The golden relaxation must
 * therefore not be gated on vma for those iterations.
 * 'dst_ratio'/'src_ratio' are EMUL ratios relative to vtype.LMUL, in the same
 * convention as VregOperand (0 = 1x, 1 = 2x, -1 = 0.5x), so unequal ratios
 * mean unequal EEW.  Only the group extents matter here: encodings that
 * overlap illegally are already rejected by check_illegal and never reach
 * the comparison, so a plain range intersection is sufficient. */
static inline bool vreg_overlap_forced_agnostic(int dst_idx, int dst_ratio,
						int src_idx, int src_ratio)
{
	if (dst_ratio == src_ratio)
		return false; /* same EEW: the rule does not apply */
	int dst_size = VectorRegValidator::get_reg_group_count(vector_cfg.lmul,
							       dst_ratio);
	int src_size = VectorRegValidator::get_reg_group_count(vector_cfg.lmul,
							       src_ratio);
	return VectorRegValidator::is_overlapped(dst_idx, dst_size, src_idx,
						 src_size);
}

/* Two-source form: the rule applies if either source group overlaps the
 * destination with a different EEW, so widening three-operand forms (whose
 * vs1 and vs2 share the narrow EEW) test both. */
static inline bool vreg_overlap_forced_agnostic(int dst_idx, int dst_ratio,
						int src1_idx, int src2_idx,
						int src_ratio)
{
	return vreg_overlap_forced_agnostic(dst_idx, dst_ratio, src1_idx,
					    src_ratio) ||
	       vreg_overlap_forced_agnostic(dst_idx, dst_ratio, src2_idx,
					    src_ratio);
}

#endif
