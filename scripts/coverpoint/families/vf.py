"""Floating-point vector family: COVERPOINTS/Vf.csv plus the BF16 matrices
(Zvfbfmin.csv, Zvfbfwma.csv) that share the same encoding space.

Owns the floating-point encoding tables and the FP-only coverpoint generators
(cp_fd, cp_fs1, cp_fs1_edges, cr_vs2_fs1_edges, cp_csr_fflags,
cp_csr_frm); everything else is shared with the integer family."""

import random
import struct
from typing import Dict, List, Set

from ..case import TestCase, TestCaseBuilder
from ..consts import (LMUL_M1, LMUL_M2, LMUL_M4, SEW_E16, SEW_E32, SEW_E64)
from ..coverpoints import CoverpointGenerators
from ..edges import EdgeValues, fp_edge_table
from ..vtype import VectorConfig
from .base import (
    ASM_COUNT_NOTE, STD_VEC_NOTE, ColumnNote, Family, FamilyTables, GAP,
    INCIDENTAL,
)

# fcsr.fflags bit positions.
_NV, _DZ, _OF, _UF, _NX = 0x10, 0x08, 0x04, 0x02, 0x01
# The matrix spells the flag set of an instruction as letters, either compact
# (cp_csr_fflags: "vdoun") or underscored (cp_custom_vfp_flags: "nv_nx_of").
_FLAG_ORDER = (("v", _NV), ("d", _DZ), ("o", _OF), ("u", _UF), ("n", _NX))

# Significand width per format, used to build values that are inexact on
# purpose.
_FRAC_BITS = {16: 10, 32: 23, 64: 52}


def _fp_bits(value: float, bits: int) -> int:
    """Bit pattern of a numeric value in the given IEEE format width."""
    fmt = {16: ">e", 32: ">f", 64: ">d"}[bits]
    return int.from_bytes(struct.pack(fmt, value), "big")


def _variant_flags(variant: str) -> List[int]:
    """Flags a matrix variant declares, in NV/DZ/OF/UF/NX order."""
    letters = variant.replace("_", "")
    return [flag for ch, flag in _FLAG_ORDER if ch in letters]


# Instruction root -> operation class.  The class decides which operand pair
# raises a given flag: max/max overflows a multiply but not a divide, and a
# divide-by-zero needs the zero in the divisor position.
_ROOT_KIND = {
    "vfadd": "add", "vfredusum": "add", "vfredosum": "add",
    "vfwadd": "add", "vfwredusum": "add", "vfwredosum": "add",
    "vfsub": "sub", "vfwsub": "sub", "vfrsub": "rsub",
    "vfmul": "mul",
    "vfmacc": "fma_acc", "vfmsac": "fma_acc",
    "vfnmacc": "fma_acc", "vfnmsac": "fma_acc",
    "vfmadd": "fma_add", "vfmsub": "fma_add",
    "vfnmadd": "fma_add", "vfnmsub": "fma_add",
    "vfwmul": "wmul",
    "vfwmacc": "wfma", "vfwmsac": "wfma",
    "vfwnmacc": "wfma", "vfwnmsac": "wfma",
    "vfwmaccbf16": "wfma",
    "vfdiv": "div", "vfrdiv": "rdiv",
    "vfmin": "minmax", "vfmax": "minmax",
    "vfredmin": "minmax", "vfredmax": "minmax",
    "vmfeq": "minmax", "vmfne": "minmax", "vmflt": "minmax",
    "vmfle": "minmax", "vmfgt": "minmax", "vmfge": "minmax",
    "vfsqrt": "sqrt", "vfrec7": "rec7", "vfrsqrt7": "rsqrt7",
}


# Instruction funct6 encoding map
FUNCT6 = {
    # FP arithmetic (vfrsub.vf is funct6=0x27 per the V spec / assembler;
    # 0x03 is vfredosum.vs, not vfrsub)
    "vfadd": 0x00, "vfsub": 0x02, "vfrsub": 0x27,
    "vfmul": 0x24, "vfdiv": 0x20, "vfrdiv": 0x21,
    "vfmin": 0x04, "vfmax": 0x06,
    # FP unary (funct6=0x13, OPFVV; distinguished by the fixed vs1 field)
    "vfsqrt": 0x13, "vfrsqrt7": 0x13, "vfrec7": 0x13,
    "vfclass": 0x13,
    # FP sign-injection
    "vfsgnj": 0x08, "vfsgnjn": 0x09, "vfsgnjx": 0x0A,
    # FP multiply-accumulate
    "vfmacc": 0x2C, "vfnmacc": 0x2D, "vfmsac": 0x2E, "vfnmsac": 0x2F,
    "vfmadd": 0x28, "vfnmadd": 0x29, "vfmsub": 0x2A, "vfnmsub": 0x2B,
    # FP widening arithmetic
    "vfwadd": 0x30, "vfwsub": 0x32, "vfwmul": 0x38,
    # FP widening multiply-accumulate
    "vfwmacc": 0x3C, "vfwnmacc": 0x3D, "vfwmsac": 0x3E, "vfwnmsac": 0x3F,
    # FP convert (shared funct6, distinguished by vs1 field)
    "vfcvt": 0x12, "vfwcvt": 0x12, "vfncvt": 0x12,
    # FP compare
    "vmfeq": 0x18, "vmfne": 0x1C, "vmflt": 0x1B, "vmfle": 0x19,
    "vmfgt": 0x1D, "vmfge": 0x1F,
    # FP reduction
    "vfredusum": 0x01, "vfredosum": 0x03,
    "vfredmax": 0x07, "vfredmin": 0x05,
    "vfwredusum": 0x31, "vfwredosum": 0x33,
    # FP merge/move
    "vfmerge": 0x17, "vfmv": 0x17,
    "vfmv.v": 0x17, "vfmv.f": 0x10, "vfmv.s": 0x10,
    # FP slide
    "vfslide1up": 0x0E, "vfslide1down": 0x0F,
    # Zvfbfmin / Zvfbfwma.  Keyed by full root name on purpose: the prefix
    # fallback in _lookup_funct6() would otherwise resolve "vfwmaccbf16"
    # through the "vfwmacc" entry and silently emit funct6 0x3C instead of
    # 0x3B (SPEC/zvfbfwma.adoc: '111011').
    "vfwcvtbf16": 0x12, "vfncvtbf16": 0x12, "vfwmaccbf16": 0x3B,
}

# Fixed vs1/rs1 field (bits[19:15]) selectors
FIXED_RS1 = {
    # FP unary (funct6=0x2C, OPFVV, vs1 field determines operation)
    "vfsqrt.v": 0x00,
    "vfrsqrt7.v": 0x04,
    "vfrec7.v": 0x05,
    "vfclass.v": 0x10,
    # FP convert (funct6=0x12, OPFVV)
    "vfcvt.xu.f.v": 0x00, "vfcvt.x.f.v": 0x01,
    "vfcvt.f.xu.v": 0x02, "vfcvt.f.x.v": 0x03,
    "vfcvt.rtz.xu.f.v": 0x06, "vfcvt.rtz.x.f.v": 0x07,
    "vfwcvt.xu.f.v": 0x08, "vfwcvt.x.f.v": 0x09,
    "vfwcvt.f.xu.v": 0x0A, "vfwcvt.f.x.v": 0x0B,
    "vfwcvt.f.f.v": 0x0C,
    "vfwcvt.rtz.xu.f.v": 0x0E, "vfwcvt.rtz.x.f.v": 0x0F,
    "vfncvt.xu.f.w": 0x10, "vfncvt.x.f.w": 0x11,
    "vfncvt.f.xu.w": 0x12, "vfncvt.f.x.w": 0x13,
    "vfncvt.f.f.w": 0x14, "vfncvt.rod.f.f.w": 0x15,
    "vfncvt.rtz.xu.f.w": 0x16, "vfncvt.rtz.x.f.w": 0x17,
    # BF16 converts share VFUNARY0 (funct6=0x12, OPFVV) with the generic ones
    # and are told apart by their own vs1 selector (SPEC/zvfbfmin.adoc:
    # '01101' for the widening, '11101' for the narrowing form).
    "vfwcvtbf16.f.f.v": 0x0D, "vfncvtbf16.f.f.w": 0x1D,
    # FP scalar move
    "vfmv.f.s": 0x00,
    "vfmv.s.f": 0x00,
}

# Instructions whose vs2 field must be a fixed value
FIXED_VS2 = {
    # FP move instructions with fixed vs2
    "vfmv.v.f": 0,
    "vfmv.s.f": 0,
}

# Instructions whose vm bit must be 0 (masked encoding only)
VM_FIXED_ZERO = {
    "vfmerge.vfm",
}

# Bases whose .vv/.vs/.v/.wv suffix uses OPMVV, .vx/.wx uses OPMVX
# (integer bases live in families/vx.py)
OPMVV_BASES: Set[str] = set()

# Bases whose .vv/.v/.vs suffix uses OPFVV, .vf uses OPFVF
OPFVV_BASES = {
    # FP arithmetic
    "vfadd", "vfsub", "vfrsub", "vfmul", "vfdiv", "vfrdiv",
    "vfmin", "vfmax", "vfsqrt", "vfrec7", "vfrsqrt7",
    # FP sign-injection
    "vfsgnj", "vfsgnjn", "vfsgnjx",
    # FP multiply-accumulate
    "vfmacc", "vfnmacc", "vfmsac", "vfnmsac",
    "vfmadd", "vfnmadd", "vfmsub", "vfnmsub",
    # FP widening
    "vfwadd", "vfwsub", "vfwmul",
    "vfwmacc", "vfwnmacc", "vfwmsac", "vfwnmsac",
    # FP narrowing convert
    "vfncvt",
    # FP widening convert
    "vfwcvt",
    # FP convert
    "vfcvt",
    # FP class
    "vfclass",
    # FP compare
    "vmfeq", "vmfne", "vmflt", "vmfle", "vmfgt", "vmfge",
    # FP reduction
    "vfredusum", "vfredosum", "vfredmax", "vfredmin",
    "vfwredusum", "vfwredosum",
    # FP merge/move
    "vfmerge", "vfmv",
    # FP slide
    "vfslide1up", "vfslide1down",
    # BF16 converts and widening multiply-accumulate (Zvfbfmin / Zvfbfwma)
    "vfwcvtbf16", "vfncvtbf16", "vfwmaccbf16",
}



class VfTestCaseBuilder(TestCaseBuilder):
    """Builder that keeps unordered-sum reduction stimuli order-independent.

    norm:vfredusum_op permits any reduction tree and any intermediate format at
    least as precise as SEW, so for general float operands the result bits are
    implementation-defined and a bit-exact ordered-sum golden false-fails a
    conforming tree-reduction DUT.  The test cases restrict their random-mode
    stimulus to exactly-representable non-negative integers whose every partial
    sum is exact; replay data has to honour the same restriction, otherwise the
    case is not portable across legal implementations.
    """

    # base name -> whether the destination (and the vs1 seed) is double width
    _UNORDERED_SUM = {"vfredusum": False, "vfwredusum": True}

    def build(self, vcfg, vd, vs2, rs1, vm_bit, **kw):
        root = self.encoder.base_name.split(".")[0]
        wide = self._UNORDERED_SUM.get(root)
        if wide:
            # The 2*SEW scalar seed must not land inside the SEW vs2 group:
            # vs1[0] would then be read as a packed reinterpretation of two
            # lanes, making the sum inexact and order-dependent.
            grp = (1 << vcfg.lmul) if vcfg.lmul < 4 else 1
            if vs2 <= rs1 < vs2 + grp:
                rs1 = (vs2 + grp) % 32
        case = super().build(vcfg, vd, vs2, rs1, vm_bit, **kw)
        if case is None or wide is None:
            return case
        sb = vcfg.sew_bits
        db = sb * 2 if wide else sb
        if db not in _FRAC_BITS:
            return case
        ps = _FRAC_BITS[sb] + 1
        pd = _FRAC_BITS[db] + 1
        vl = vcfg.vl
        # Every lane and the seed stay inside the exact-integer range of both
        # formats, so (vl + 1) operands sum exactly in any order.
        m = min((1 << pd) // (vl + 1), 1 << ps)
        if m < 1:
            m = 1
        if "vs2" in case.data:
            case.data["vs2"] = [
                hex(_fp_bits(float(random.randint(1 if j == 0 else 0, m)), sb))
                for j in range(len(case.data["vs2"]))]
        if "vs1" in case.data:
            case.data["vs1"] = [
                hex(_fp_bits(float(random.randint(1, m)), db))
                for _ in range(len(case.data["vs1"]))]
        return case


class VfCoverpointGenerators(CoverpointGenerators):
    """Floating-point coverpoint generators."""

    # Instruction roots whose 16-bit operand format is BF16 rather than IEEE
    # binary16.  BF16 keeps the FP32 exponent field, so a binary16 pattern is
    # a completely different number in it (0x3F80 is +1.0 as BF16 but a
    # subnormal as binary16) and every edge / quiet operand has to come from
    # the BF16 table.
    _BF16_ROOTS = {"vfwcvtbf16", "vfncvtbf16", "vfwmaccbf16"}

    # Roots whose golden honours fcsr.frm at every SEW, because the test case
    # calls vector_frm_opt_in(true): the BF16 narrowing convert rounds through
    # change_f() with an explicit frm, and the BF16 widening
    # multiply-accumulate runs native fp32 arithmetic inside a vfrm_scope.
    # Every other narrow-format golden lowers to soft-float and ignores frm,
    # which is what the e32/e64 window in gen_cp_csr_frm is for.
    _FRM_ALL_SEW_ROOTS = {"vfncvtbf16", "vfwmaccbf16"}

    @property
    def is_bf16(self) -> bool:
        """True when this instruction's 16-bit operands are BF16."""
        return self.spec.name.split(".")[0] in self._BF16_ROOTS

    def _fmt_edges(self, bits: int) -> Dict[str, int]:
        """IEEE edge values for a ``bits``-wide operand of this instruction."""
        if self.is_bf16 and bits == 16:
            return EdgeValues.bf16_edges()
        return EdgeValues.fp_edges(bits)

    def _fmt_bits(self, value: float, bits: int) -> int:
        """Bit pattern of ``value`` in this instruction's ``bits``-wide format.

        BF16 shares the FP32 exponent field and the values built here are all
        dyadic rationals, so truncating the FP32 pattern to its top 16 bits is
        exact for them.
        """
        if self.is_bf16 and bits == 16:
            return _fp_bits(value, 32) >> 16
        return _fp_bits(value, bits)

    # ----- Floating-Point Coverpoints -----


    def gen_cp_fd(self) -> List[TestCase]:
        """Cover cp_fd: FPR destination register assignments (f0-f31)."""
        variant = self.spec.get_cp_variant("cp_fd")
        if not variant:
            return []
        cases = []
        cfg = self.default_config()
        all_fprs = list(range(0, 32))
        for fd in all_fprs:
            vs2 = 4
            cases.append(self.builder.build(cfg, vd=fd, vs2=vs2, rs1=0, vm_bit=1))
        return cases

    def gen_cp_fs1(self) -> List[TestCase]:
        """Cover cp_fs1: FPR scalar source register assignments (f0-f31)."""
        variant = self.spec.get_cp_variant("cp_fs1")
        if not variant:
            return []
        cases = []
        cfg = self.default_config()
        sew_bits = cfg.sew_bits
        fp_mask = (1 << sew_bits) - 1
        all_fprs = list(range(0, 32))
        for fs1 in all_fprs:
            rs1_data = random.randint(0, fp_mask)
            cases.append(self.builder.build(cfg, vd=self.safe_rd(), vs2=4,
                                            rs1=fs1, vm_bit=1,
                                            rs1_data=rs1_data))
        return cases

    def gen_cp_fs1_edges(self) -> List[TestCase]:
        """Cover cp_fs1_edges: FPR scalar floating-point edge values."""
        variant = self.spec.get_cp_variant("cp_fs1_edges")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            if sew_bits < 16:
                continue  # No FP format below fp16
            edges = fp_edge_table(variant, sew_bits)
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            fp_mask = (1 << sew_bits) - 1
            for edge_name, edge_val in edges.items():
                cases.append(self.builder.build(
                    cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                    vs2_data=[random.randint(0, fp_mask)],
                    rs1_data=edge_val,
                ))
        return cases

    def gen_cr_vs2_fs1_edges(self) -> List[TestCase]:
        """Cover cr_vs2_fs1_edges: cross of vs2 FP edges x fs1 FP edges x SEW."""
        variant = self.spec.get_cp_variant("cr_vs2_fs1_edges")
        if not variant:
            return []
        vs2_variant = self.spec.get_cp_variant("cp_vs2_edges") or variant
        cases = []
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            if sew_bits < 16:
                continue
            vs2_edge_sew = self._get_vs2_edge_sew(sew_bits)
            if vs2_edge_sew > 64:
                continue
            vs2_edges = fp_edge_table(vs2_variant, vs2_edge_sew)
            fs1_edges = fp_edge_table(variant, sew_bits)
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            for vs2_val in vs2_edges.values():
                for fs1_val in fs1_edges.values():
                    cases.append(self.builder.build(
                        cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                        vs2_data=[vs2_val], rs1_data=fs1_val,
                    ))
        return cases

    def _op_kind(self) -> str:
        """Operation class of this instruction, for flag-operand selection."""
        name = self.spec.name
        root = name.split(".")[0]
        if root in ("vfcvt", "vfncvt", "vfwcvt", "vfncvtbf16", "vfwcvtbf16"):
            # Drop the rounding-mode infix (rtz/rod) so the operand types are
            # always the next two components: vfncvt.rtz.xu.f.w -> xu, f.
            parts = [p for p in name.split(".") if p not in ("rtz", "rod")]
            dst, src = parts[1], parts[2]
            if dst == "f" and src in ("x", "xu"):
                return "i2f"
            if dst in ("x", "xu") and src == "f":
                return "f2i"
            return "f2f_widen" if root.startswith("vfwcvt") else "f2f_narrow"
        return _ROOT_KIND.get(root, "minmax")

    def _flag_operands(self, kind: str, flag: int, sew_bits: int):
        """(vs2, src) bit patterns that raise ``flag`` for this operation.

        Returns None when the operation cannot raise that flag, so a variant
        declaring more than the operation can produce does not emit a case that
        silently raises nothing.  vs2 is double width for the narrowing and
        .w forms, which is where the overflow/underflow sources come from.
        """
        w2 = sew_bits * 2 if self.builder.vs2_is_wide else sew_bits
        wd = sew_bits * 2 if self.builder.vd_is_wide else sew_bits
        # A unary form has no source operand, and for the float->int narrowing
        # conversions SEW is the *integer* destination width (8/16/32) while the
        # float source is double width - so the source format is w2 there.
        has_src = (self.builder.has_fp_scalar_src or
                   self.builder.has_vector_src1)
        sbits = sew_bits if has_src else w2
        e2 = self._fmt_edges(w2)
        e1 = self._fmt_edges(sbits)
        # The float->int conversions have an integer destination, so vd is not
        # an IEEE value there (and SEW may be 8, which has no FP format).
        vd_is_fp = kind != "f2i" and wd in (16, 32, 64)
        ed = self._fmt_edges(wd) if vd_is_fp else None
        one2, one1 = self._fmt_bits(1.0, w2), self._fmt_bits(1.0, sbits)
        three2, three1 = self._fmt_bits(3.0, w2), self._fmt_bits(3.0, sbits)
        neg2, q34 = self._fmt_bits(-1.0, w2), self._fmt_bits(0.75, sbits)
        snan2, snan1 = e2["snan"], e1["snan"]
        max2, max1 = e2["pos_max"], e1["pos_max"]
        nmax2, nmax1 = e2["neg_max"], e1["neg_max"]
        sub2, sub1 = e2["pos_min_subnormal"], e1["pos_min_subnormal"]
        minn2, minn1 = e2["pos_min_normal"], e1["pos_min_normal"]
        maxd = ed["pos_max"] if ed else 0
        mind = ed["pos_min_normal"] if ed else 0
        subd = ed["pos_min_subnormal"] if ed else 0
        oned = self._fmt_bits(1.0, wd) if ed else 1

        if kind == "add":
            return {_NV: (snan2, one1, None), _OF: (max2, max1, None),
                    _NX: (max2, minn1, None)}.get(flag)
        if kind == "sub":
            # max - max is zero; overflow needs max - (-max).
            return {_NV: (snan2, one1, None), _OF: (max2, nmax1, None),
                    _NX: (max2, minn1, None)}.get(flag)
        if kind == "rsub":
            # vfrsub computes rs1 - vs2.
            return {_NV: (one2, snan1, None), _OF: (nmax2, max1, None),
                    _NX: (minn2, max1, None)}.get(flag)
        if kind == "mul":
            return {_NV: (snan2, one1, None), _OF: (max2, max1, None),
                    _UF: (sub2, sub1, None), _NX: (max2, q34, None)}.get(flag)
        if kind == "fma_acc":
            # vd = vs1*vs2 + vd, rounded once: the accumulator has to be tiny
            # for the final result to underflow.
            return {_NV: (snan2, one1, 0), _OF: (max2, max1, maxd),
                    _UF: (sub2, sub1, 0), _NX: (max2, q34, 0)}.get(flag)
        if kind == "fma_add":
            # vd = vs1*vd + vs2: here vd is the multiplicand.
            return {_NV: (0, snan1, oned), _OF: (0, max1, maxd),
                    _UF: (0, sub1, subd), _NX: (0, q34, maxd)}.get(flag)
        if kind == "wmul":
            # A widening product is exact, so only NV is reachable.
            return {_NV: (snan2, one1, None)}.get(flag)
        if kind == "wfma":
            # The widening product is exact; the accumulate is what rounds.
            # Overflow needs a product past the destination range, underflow a
            # product far below the destination's smallest subnormal - both
            # reachable only when the source format is much narrower than the
            # destination, which is what the BF16 matrix asks for.
            return {_NV: (snan2, one1, 0), _OF: (max2, max1, 0),
                    _UF: (sub2, sub1, 0),
                    _NX: (max2, one1, mind)}.get(flag)
        if kind == "div":
            return {_NV: (snan2, one1, None), _DZ: (one2, 0, None),
                    _OF: (max2, sub1, None), _UF: (sub2, max1, None),
                    _NX: (one2, three1, None)}.get(flag)
        if kind == "rdiv":
            # vfrdiv computes rs1 / vs2, so the divisor sits in vs2.
            return {_NV: (one2, snan1, None), _DZ: (0, one1, None),
                    _OF: (sub2, max1, None), _UF: (max2, sub1, None),
                    _NX: (three2, one1, None)}.get(flag)
        if kind == "minmax":
            return {_NV: (snan2, one1, None)}.get(flag)
        if kind == "sqrt":
            return {_NV: (neg2, None, None), _NX: (three2, None, None)}.get(flag)
        if kind == "rec7":
            # The 7-bit estimate is always representable, so NX only comes with
            # the overflow of a reciprocal of a tiny subnormal.
            return {_NV: (snan2, None, None), _DZ: (0, None, None),
                    _OF: (sub2, None, None), _NX: (sub2, None, None)}.get(flag)
        if kind == "rsqrt7":
            return {_NV: (neg2, None, None), _DZ: (0, None, None)}.get(flag)
        if kind == "i2f":
            # An integer just past the destination significand is inexact.
            return {_NX: ((1 << (_FRAC_BITS[sew_bits] + 1)) + 1,
                          None, None)}.get(flag)
        if kind == "f2i":
            return {_NV: (e2["pos_inf"], None, None),
                    _NX: (_fp_bits(1.5, w2), None, None)}.get(flag)
        if kind == "f2f_widen":
            return {_NV: (snan2, None, None)}.get(flag)
        if kind == "f2f_narrow":
            inexact = _fp_bits(1.0 + 2.0 ** -(_FRAC_BITS[sew_bits] + 2), w2)
            return {_NV: (snan2, None, None), _OF: (max2, None, None),
                    _UF: (sub2, None, None),
                    _NX: (inexact, None, None)}.get(flag)
        return None

    def _quiet_operands(self, kind: str, sew_bits: int):
        """Operands that raise nothing, for the sticky 1->1 half of a cross."""
        w2 = sew_bits * 2 if self.builder.vs2_is_wide else sew_bits
        wd = sew_bits * 2 if self.builder.vd_is_wide else sew_bits
        if kind == "i2f":
            return (1, 1, 1)
        has_src = (self.builder.has_fp_scalar_src or
                   self.builder.has_vector_src1)
        sbits = sew_bits if has_src else w2
        vd_quiet = (self._fmt_bits(1.0, wd)
                    if kind != "f2i" and wd in (16, 32, 64) else 1)
        return (self._fmt_bits(1.0, w2), self._fmt_bits(1.0, sbits), vd_quiet)

    def _flag_case(self, sew: int, vs2_val: int, src_val, pre: int,
                   vd_val=None):
        cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=1, fflags=pre)
        extra = {} if vd_val is None else {"vd_data": [vd_val]}
        if self.builder.has_fp_scalar_src:
            return self.builder.build(
                cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                vs2_data=[vs2_val], rs1_data=src_val, **extra)
        if self.builder.has_vector_src1:
            return self.builder.build(
                cfg, vd=self.safe_rd(), vs2=4, rs1=6, vm_bit=1,
                vs2_data=[vs2_val], vs1_data=[src_val], **extra)
        return self.builder.build(
            cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
            vs2_data=[vs2_val], **extra)

    def _flag_cases(self, flags: List[int]) -> List[TestCase]:
        """Two cases per (SEW, flag): raised this round, and already set.

        The coverage crosses sample {fflags_before, fflags_after} and bin each
        flag twice - 0->1 and 1->1.  fflags is sticky, so the 1->1 half only
        needs the precondition to carry the flag; quiet operands keep the round
        itself from raising anything else.
        """
        kind = self._op_kind()
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            quiet = self._quiet_operands(kind, sb)
            for flag in flags:
                pair = self._flag_operands(kind, flag, sb)
                if pair is None:
                    continue
                cases.append(self._flag_case(sew, pair[0], pair[1], 0, pair[2]))
                cases.append(self._flag_case(sew, quiet[0], quiet[1], flag,
                                             quiet[2]))
        return cases

    def gen_cp_csr_fflags(self) -> List[TestCase]:
        """Cover cp_csr_fflags: the flag set the matrix variant declares.

        The variant letters are the flags this instruction can raise, so the
        operand pairs are chosen per operation class instead of using one
        multiply/divide-shaped list for every instruction.
        """
        variant = self.spec.get_cp_variant("cp_csr_fflags")
        if not variant:
            return []
        return self._flag_cases(_variant_flags(variant))

    def gen_cp_custom_vfp_flags(self) -> List[TestCase]:
        """Cover cp_custom_vfp_flags_<flags>: same crosses, underscored name."""
        variant = self.spec.get_cp_variant("cp_custom_vfp_flags")
        if not variant:
            return []
        return self._flag_cases(_variant_flags(variant))

    def gen_cp_custom_vfp_flags_set(self) -> List[TestCase]:
        """Cover cp_custom_vfp_flags_set: the NV half of the flag crosses."""
        if not self.spec.get_cp_variant("cp_custom_vfp_flags_set"):
            return []
        return self._flag_cases([_NV])

    def gen_cp_custom_vfp_NaN_input(self) -> List[TestCase]:
        """Cover cp_custom_vfp_NaN_input: canonical qNaN and sNaN in vs2[0]."""
        if not self.spec.get_cp_variant("cp_custom_vfp_NaN_input"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            w2 = sb * 2 if self.builder.vs2_is_wide else sb
            has_src = (self.builder.has_fp_scalar_src or
                       self.builder.has_vector_src1)
            edges = EdgeValues.fp_edges(w2)
            for key in ("qnan", "snan"):
                cases.append(self._flag_case(
                    sew, edges[key],
                    _fp_bits(1.0, sb if has_src else w2), 0))
        return cases

    # Bit slices the estimate coverpoints sweep, per format (the ifdef'd
    # FpRecSqrtEst_all_inputs_vs2_0 / FpRecEst_sig_in coverpoints).
    _RSQRT_SLICE = {16: 4, 32: 17, 64: 46}
    _RECIP_SLICE = {16: 3, 32: 16, 64: 45}

    def _slice_sweep(self, shift_by_sew) -> List[TestCase]:
        """Drive every value of a 7-bit slice of vs2[0] (128 auto bins)."""
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            shift = shift_by_sew.get(sb)
            if shift is None:
                continue
            for v in range(128):
                cases.append(self._flag_case(sew, v << shift, None, 0))
        return cases

    def gen_cp_custom_FpRecSqrtEst_edges(self) -> List[TestCase]:
        """Cover cp_custom_FpRecSqrtEst_edges: all 128 values of vs2[0][10:4]
        (e16) / [23:17] (e32) / [52:46] (e64)."""
        if not self.spec.get_cp_variant("cp_custom_FpRecSqrtEst_edges"):
            return []
        return self._slice_sweep(self._RSQRT_SLICE)

    def gen_cp_custom_FpRecipEst_edges(self) -> List[TestCase]:
        """Cover cp_custom_FpRecipEst_edges: all 128 values of vs2[0][9:3]
        (e16) / [22:16] (e32) / [51:45] (e64)."""
        if not self.spec.get_cp_variant("cp_custom_FpRecipEst_edges"):
            return []
        return self._slice_sweep(self._RECIP_SLICE)

    def gen_cp_custom_FpRecSqrtEst_flag_edges(self) -> List[TestCase]:
        """Cover cp_custom_FpRecSqrtEst_flag_edges: -1.0 / -inf / -0.0 with
        fflags clear before the instruction."""
        if not self.spec.get_cp_variant("cp_custom_FpRecSqrtEst_flag_edges"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            e = EdgeValues.fp_edges(sb)
            for val in (e["neg_one"], e["neg_inf"], 1 << (sb - 1)):
                cases.append(self._flag_case(sew, val, None, 0))
        return cases

    def gen_cp_custom_FpRecipEst_flag_edges(self) -> List[TestCase]:
        """Cover cp_custom_FpRecipEst_flag_edges: cross of fflags-clear, frm
        and the sign / exponent / significand bins of vs2[0]."""
        if not self.spec.get_cp_variant("cp_custom_FpRecipEst_flag_edges"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            frac = _FRAC_BITS[sb]
            exp_bits = sb - frac - 1
            bias = (1 << (exp_bits - 1)) - 1
            exps = (0, 1, bias, (1 << exp_bits) - 4)
            fracs = (0, 1, (1 << (frac - 2)) - 1, 1 << (frac - 2),
                     (1 << (frac - 1)) - 1, 1 << (frac - 1), (1 << frac) - 1)
            for sign in (0, 1):
                for exp in exps:
                    for fr in fracs:
                        val = (sign << (sb - 1)) | (exp << frac) | fr
                        for frm in range(5):
                            cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=1,
                                               frm=frm)
                            cases.append(self.builder.build(
                                cfg, vd=self.safe_rd(), vs2=4, rs1=10,
                                vm_bit=1, vs2_data=[val]))
        return cases

    def gen_cp_custom_vfp_flags_inactive_not_set(self) -> List[TestCase]:
        """Cover cp_custom_vfp_flags_inactive_not_set: vl=1, masked, v0 bit0=0
        so element 0 is inactive, and vs2[0]=0 which would raise DZ if active.
        fflags must stay clear."""
        if not self.spec.get_cp_variant("cp_custom_vfp_flags_inactive_not_set"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=1)
            cases.append(self.builder.build(
                cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=0,
                vs2_data=[0], vm_data=[0]))
        return cases

    def gen_cp_custom_vfclass_onehot(self) -> List[TestCase]:
        """Cover cp_custom_vfclass_onehot: each of the 10 classification bits.

        vd is one-hot, so $clog2(vd[0]) bins 0..9 need one input per class:
        -inf, -normal, -subnormal, -0, +0, +subnormal, +normal, +inf, sNaN, qNaN.
        """
        if not self.spec.get_cp_variant("cp_custom_vfclass_onehot"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            e = EdgeValues.fp_edges(sb)
            sign = 1 << (sb - 1)
            vals = (e["neg_inf"], e["neg_one"],
                    e["pos_min_subnormal"] | sign, sign,
                    e["pos_zero"], e["pos_min_subnormal"],
                    e["pos_one"], e["pos_inf"], e["snan"], e["qnan"])
            for val in vals:
                cases.append(self._flag_case(sew, val, None, 0))
        return cases

    def gen_cp_custom_vfredosum_NAN_vl0(self) -> List[TestCase]:
        """Cover cp_custom_vfredosum_NAN_vl0: vl=0 with vs1[0] a qNaN."""
        if not self.spec.get_cp_variant("cp_custom_vfredosum_NAN_vl0"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            w1 = sb * 2 if self.builder.vd_is_wide else sb
            cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=0)
            cases.append(self.builder.build(
                cfg, vd=self.safe_rd(), vs2=4, rs1=6, vm_bit=1,
                vs2_data=[0], vs1_data=[EdgeValues.fp_edges(w1)["qnan"]]))
        return cases

    def gen_cp_custom_vfredosum_ordered_sum(self) -> List[TestCase]:
        """Cover cp_custom_vfredosum_ordered_sum: LMUL=2, vl>=2, vs1[0]=+max
        and vs2[0]=-max, so the ordered sum cancels to zero."""
        if not self.spec.get_cp_variant("cp_custom_vfredosum_ordered_sum"):
            return []
        cases = []
        for sew in self.spec.supported_sew:
            sb = 8 << sew
            cfg = VectorConfig(sew=sew, lmul=LMUL_M2, vl=4)
            if not cfg.is_legal(self.vlenb) or cfg.vlmax(self.vlenb) < 4:
                continue
            e = EdgeValues.fp_edges(sb)
            cases.append(self.builder.build(
                cfg, vd=8, vs2=4, rs1=16, vm_bit=1,
                vs2_data=[e["neg_max"], 0, 0, 0], vs1_data=[e["pos_max"]]))
        return cases

    def _ncvt_overflow_cases(self, frm: int) -> List[TestCase]:
        """Narrowing convert whose source is beyond the destination range.

        The destination format picks the source: SEW=32 narrows from fp64
        (Vf.csv), SEW=16 narrows from fp32 to BF16 (Zvfbfmin.csv).  In both
        the largest finite source rounds past the largest finite destination,
        so the result is an infinity and OF is raised.
        """
        if 2 in self.spec.supported_sew:
            sew, src_bits = SEW_E32, 64
        elif 1 in self.spec.supported_sew and self.is_bf16:
            sew, src_bits = SEW_E16, 32
        else:
            return []
        src = EdgeValues.fp_edges(src_bits)["pos_max"]
        cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=1, frm=frm)
        return [self.builder.build(
            cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1, vs2_data=[src])]

    def gen_cp_custom_vfncvt_rup_overflow(self) -> List[TestCase]:
        """Cover cp_custom_vfncvt_rup_overflow: SEW=32, frm=RUP, OF raised."""
        if not self.spec.get_cp_variant("cp_custom_vfncvt_rup_overflow"):
            return []
        return self._ncvt_overflow_cases(frm=3)

    def gen_cp_custom_vfncvt_rod_overflow(self) -> List[TestCase]:
        """Cover cp_custom_vfncvt_rod_overflow: SEW=32, source out of range."""
        if not self.spec.get_cp_variant("cp_custom_vfncvt_rod_overflow"):
            return []
        return self._ncvt_overflow_cases(frm=0)

    def gen_cp_custom(self) -> List[TestCase]:
        """Route the Vf cp_custom variants.

        The overflow crosses are spelled as a cp_custom *variant* by the BF16
        matrices and as their own *column* by Vf.csv; both reach the same
        stimulus.  wred wants the widening reductions at raised LMUL.  A
        widening destination needs EMUL = 2*LMUL <= 8, so LMUL=8 is reserved
        and only 1/2/4 are driven.  wvv_all/wvx_all/wwv_all want a source
        group in the top half of the wider destination group; the bins exist
        (see COLUMN_NOTES) but that shape is not emitted yet.
        """
        variant = self.spec.get_cp_variant("cp_custom")
        if variant.startswith("vfncvt_rup_overflow"):
            return self._ncvt_overflow_cases(frm=3)
        if variant.startswith("vfncvt_rod_overflow"):
            return self._ncvt_overflow_cases(frm=0)
        if variant == "wred":
            cases = []
            for sew in self.spec.supported_sew:
                for lmul in (LMUL_M1, LMUL_M2, LMUL_M4):
                    cfg = VectorConfig(sew=sew, lmul=lmul, vl=4)
                    if not cfg.is_legal(self.vlenb):
                        continue
                    if cfg.vlmax(self.vlenb) < 4:
                        continue
                    cases.append(self.builder.build(
                        cfg, vd=8, vs2=4, rs1=16, vm_bit=1))
            return cases
        if variant in ("wvv_all", "wvx_all", "wwv_all"):
            return []
        return super().gen_cp_custom()

    def gen_cp_csr_frm(self) -> List[TestCase]:
        """Cover cp_csr_frm: floating-point rounding modes (RNE/RTZ/RDN/RUP/RMM).

        By default only SEW=e32/e64 are driven.  Those goldens use native host
        arithmetic, which on a narrow format lowers to libgcc soft-float and
        ignores fcsr.frm: the DUT would round per frm while the golden rounds
        per its own default and the two drift by an ulp.  This is the same
        window the framework's g_frm_sew_min/g_frm_sew_max default to, so
        driving e16 there would produce false failures rather than coverage.

        Instructions that opt into frm at every SEW (vector_frm_opt_in(true),
        see _FRM_ALL_SEW_ROOTS) are exempt: their golden takes the rounding
        mode explicitly, so the narrow SEW is driven too.
        """
        variant = self.spec.get_cp_variant("cp_csr_frm")
        if not variant:
            return []
        all_sew = self.spec.name.split(".")[0] in self._FRM_ALL_SEW_ROOTS
        cases = []
        for sew_idx in self.spec.supported_sew:
            if not all_sew and not SEW_E32 <= sew_idx <= SEW_E64:
                continue
            # A narrowing form reads a double-width source; filling only SEW
            # bits of it would leave every case in the same subnormal corner.
            src_bits = (8 << sew_idx) * 2 if self.builder.vs2_is_wide \
                else (8 << sew_idx)
            fp_mask = (1 << min(src_bits, 64)) - 1
            # 5 standard rounding modes: RNE=0, RTZ=1, RDN=2, RUP=3, RMM=4
            for frm in range(5):
                cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1, frm=frm)
                cases.append(self.builder.build(
                    cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                    vs2_data=[random.randint(0, fp_mask)],
                ))
        return cases


TABLES = FamilyTables(
    funct6=FUNCT6,
    fixed_rs1=FIXED_RS1,
    fixed_vs2=FIXED_VS2,
    vm_fixed_zero=VM_FIXED_ZERO,
    opmvv_bases=OPMVV_BASES,
    opfvv_bases=OPFVV_BASES,
)

# A column (or cell variant) marked in the matrix but absent from this list is
# reported as an unregistered gap and fails the alignment check.
COLUMN_NOTES = [
    ASM_COUNT_NOTE,
    STD_VEC_NOTE,
    ColumnNote(
        "cp_custom", GAP,
        "wred is generated.  wvv_all / wvx_all / wwv_all are not, and they "
        "are real bins rather than incidental ones: the widening rows' "
        "covergroups define cp_custom_allVdOverlapTopVs1_vd_vs1_lmul{1,2,4} "
        "and .../Vs2_vd_vs2_lmul{1,2,4} in Vf16/Vf32_coverage.svh (vfwadd / "
        "vfwsub / vfwmul; .vv carries both crosses, .vf only the Vs2 one and "
        ".wv only the Vs1 one).  Hitting them needs a source group placed "
        "deliberately in the top half of the wider destination group, which "
        "norm:vreg_overlap_legal (SPEC/v-st-ext.adoc) allows; no generator "
        "emits that shape yet.",
        variants={"wvv_all", "wvx_all", "wwv_all"}),
    ColumnNote(
        "cp_custom_fmv_fs_vs2_all_lmul", INCIDENTAL,
        "The covergroup crosses vs2_all_regs with vtype_all_lmul, both already "
        "driven by cp_vs2 and cr_vtype_lmul."),
    ColumnNote(
        "cp_custom_fmv_sf_vd_all_lmul", INCIDENTAL,
        "The covergroup crosses vd_all_regs with vtype_all_lmul, both already "
        "driven by cp_vd and cr_vtype_lmul."),
    ColumnNote(
        "cp_custom_vfp_state", GAP,
        "The covergroup crosses fd_changed_value with mstatus.FS not-dirty; "
        "privileged CSR state cannot be programmed by unprivileged data replay."),
]

FAMILY = Family(
    name="vf",
    csv_names=["Vf.csv", "Zvfbfmin.csv", "Zvfbfwma.csv"],
    tables=TABLES,
    generator_class=VfCoverpointGenerators,
    builder_class=VfTestCaseBuilder,
    default_sew=SEW_E16,
    column_notes=COLUMN_NOTES,
    # Unary forms: vs2 is their only source operand (the vs1 field is a fixed
    # operation selector), so no vs1/rs1/imm DATA key is expected for them.
    #   FVV  vfclass.v / vfcvt.* / vfrec7.v / vfrsqrt7.v / vfsqrt.v
    #   FVW  vfncvt.* / vfncvtbf16.f.f.w   (narrowing: vs2 is double width)
    #   FWV  vfwcvt.* / vfwcvtbf16.f.f.v   (widening: vd is double width)
    # Any other Vf.csv Type value that the operand classes in coverpoint.consts
    # do not know is deliberately left unregistered here, so that --report
    # flags it instead of silently emitting cases without a source operand.
    no_source_types={"FVV", "FVW", "FWV"},
)
