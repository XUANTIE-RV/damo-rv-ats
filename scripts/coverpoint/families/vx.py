"""Integer vector family: COVERPOINTS/Vx.csv plus the bit-manipulation
matrices that share the same encoding space (Zvbb.csv).

Owns the integer encoding tables and the integer-specific coverpoint generator
(cp_csr_vxsat).  The remaining columns are served by the family-independent
generators, except the custom variants registered in COLUMN_NOTES below.
"""

from typing import List, Set

from ..case import TestCase
from ..consts import LMUL_M1, LMUL_M2, SEW_E8
from ..coverpoints import CoverpointGenerators
from ..vtype import VectorConfig
from .base import (
    ASM_COUNT_NOTE, STD_VEC_NOTE, ColumnNote, Family, FamilyTables, GAP,
)


# Instruction funct6 encoding map
FUNCT6 = {
    # Integer add/sub
    "vadd": 0x00, "vsub": 0x02, "vrsub": 0x03,
    # Widening add/sub
    "vwadd": 0x31, "vwaddu": 0x30, "vwsub": 0x33, "vwsubu": 0x32,
    # Widening add-to-word (vwadd.wv / vwadd.wx etc.)
    # Note: vwadd.wv and vwadd.vv share the same funct6 but differ in semantics
    # The .w variants reuse the same funct6 as their non-w counterparts
    # Integer min/max
    "vminu": 0x04, "vmin": 0x05, "vmaxu": 0x06, "vmax": 0x07,
    # Logical
    "vand": 0x09, "vor": 0x0A, "vxor": 0x0B,
    # Carry
    "vadc": 0x10, "vmadc": 0x11, "vsbc": 0x12, "vmsbc": 0x13,
    # Merge/Move
    "vmerge": 0x17, "vmv": 0x17,
    # Compare
    "vmseq": 0x18, "vmsne": 0x19, "vmsltu": 0x1A, "vmslt": 0x1B,
    "vmsleu": 0x1C, "vmsle": 0x1D, "vmsgtu": 0x1E, "vmsgt": 0x1F,
    # Saturating add/sub
    "vsaddu": 0x20, "vsadd": 0x21, "vssubu": 0x22, "vssub": 0x23,
    # Shift
    "vsll": 0x25, "vsrl": 0x28, "vsra": 0x29,
    "vnsrl": 0x28, "vnsra": 0x29,
    # Saturating shift
    "vssrl": 0x2A, "vssra": 0x2B,
    "vnclipu": 0x2E, "vnclip": 0x2F,
    # Multiply
    "vmul": 0x25, "vmulhu": 0x24, "vmulh": 0x27, "vmulhsu": 0x26,
    # Widening multiply
    "vwmul": 0x3B, "vwmulu": 0x38, "vwmulsu": 0x3A,
    # Divide
    "vdivu": 0x20, "vdiv": 0x21, "vremu": 0x22, "vrem": 0x23,
    # Multiply-accumulate
    "vmacc": 0x2D, "vnmsac": 0x2F, "vmadd": 0x29, "vnmsub": 0x2B,
    # Widening multiply-accumulate
    "vwmacc": 0x3D, "vwmaccu": 0x3C, "vwmaccsu": 0x3F, "vwmaccus": 0x3E,
    # Average add/sub
    "vaaddu": 0x08, "vaadd": 0x09, "vasubu": 0x0A, "vasub": 0x0B,
    # Fractional multiply
    "vsmul": 0x27,
    # Slide
    "vslideup": 0x0E, "vslidedown": 0x0F,
    "vslide1up": 0x0E, "vslide1down": 0x0F,
    # Gather
    "vrgather": 0x0C, "vrgatherei16": 0x0E,
    # Compress
    "vcompress": 0x17,
    # Extension
    "vzext": 0x12, "vsext": 0x12,
    # Reduction
    "vredsum": 0x00, "vredand": 0x01, "vredor": 0x02, "vredxor": 0x03,
    "vredminu": 0x04, "vredmin": 0x05, "vredmaxu": 0x06, "vredmax": 0x07,
    "vwredsum": 0x31, "vwredsumu": 0x30,
    # Mask logical
    "vmand": 0x19, "vmnand": 0x1D, "vmandn": 0x18,
    "vmxor": 0x1B, "vmor": 0x1A, "vmnor": 0x1E, "vmorn": 0x1C, "vmxnor": 0x1F,
    # Mask population / find
    "vcpop": 0x10, "vfirst": 0x10,
    "vmsbf": 0x14, "vmsif": 0x14, "vmsof": 0x14,
    # Iota / ID
    "viota": 0x14, "vid": 0x14,
    # Whole register move
    "vmv1r": 0x27, "vmv2r": 0x27, "vmv4r": 0x27, "vmv8r": 0x27,
    # Scalar move (different funct6 from vmv.v.*)
    "vmv.x": 0x10,  # vmv.x.s: funct6=0x10 (parsed base_name="vmv.x")
    "vmv.s": 0x10,  # vmv.s.x: funct6=0x10 (parsed base_name="vmv.s")
    # Zvbb: Vector Basic Bit-manipulation
    "vandn": 0x01,
    "vbrev": 0x12, "vbrev8": 0x12, "vrev8": 0x12,
    "vclz": 0x12, "vctz": 0x12,
    "vrol": 0x15, "vror": 0x14,
    "vwsll": 0x35,
    # vcpop.v (Zvbb per-element popcount, vs1=0x0E, funct6=0x12) is distinct
    # from vcpop.m (mask popcount, funct6=0x10). Keyed by full name so that
    # _lookup_funct6() resolves it before the "vcpop" base entry below.
    "vcpop.v": 0x12,
    # Zvbc: carry-less multiply over GF(2), low / high half of the product.
    # Same encoding space as the integer family (OPMVV / OPMVX), which is why
    # the zvbc family reuses these tables; see families/zvbc.py.
    "vclmul": 0x0C, "vclmulh": 0x0D,
}

# Fixed vs1/rs1 field (bits[19:15]) selectors
FIXED_RS1 = {
    # funct6=0x10 group (OPMVV): vcpop.m / vfirst.m
    "vcpop.m": 0x10,
    "vfirst.m": 0x11,
    # funct6=0x14 group (OPMVV): mask-set / iota / id
    "vmsbf.m": 0x01,
    "vmsof.m": 0x02,
    "vmsif.m": 0x03,
    "viota.m": 0x10,
    "vid.v": 0x11,
    # Extension instructions (funct6=0x12, OPMVV)
    "vzext.vf2": 0x06,
    "vzext.vf4": 0x04,
    "vzext.vf8": 0x02,
    "vsext.vf2": 0x07,
    "vsext.vf4": 0x05,
    "vsext.vf8": 0x03,
    # Scalar move (funct6=0x17, OPMVV)
    "vmv.x.s": 0x00,
    # Whole register move: rs1 = nreg - 1
    "vmv1r.v": 0,
    "vmv2r.v": 1,
    "vmv4r.v": 3,
    "vmv8r.v": 7,
    # Zvbb unary ops (funct6=0x12, OPMVV): the vs1 field is a fixed operation
    # selector, not a source register (see vbrev/vbrev8/vrev8/vclz/vctz/vcpop).
    "vbrev.v": 0x0A,
    "vbrev8.v": 0x08,
    "vrev8.v": 0x09,
    "vclz.v": 0x0C,
    "vctz.v": 0x0D,
    "vcpop.v": 0x0E,
}

# Instructions whose vs2 field must be a fixed value
FIXED_VS2 = {
    "vid.v": 0,
    "vmv.v.v": 0,
    "vmv.v.x": 0,
    "vmv.v.i": 0,
    "vmv.s.x": 0,
}

# Instructions whose vm bit must be 0 (masked encoding only)
VM_FIXED_ZERO = {
    "vadc.vvm", "vadc.vxm", "vadc.vim",
    "vsbc.vvm", "vsbc.vxm",
    "vmerge.vvm", "vmerge.vxm", "vmerge.vim",
    "vmadc.vvm", "vmadc.vxm", "vmadc.vim",
    "vmsbc.vvm", "vmsbc.vxm",
}

# Bases whose .vv/.vs/.v/.wv suffix uses OPMVV, .vx/.wx uses OPMVX
OPMVV_BASES = {
    # Average add/sub
    "vaaddu", "vaadd", "vasubu", "vasub",
    # Multiply
    "vmul", "vmulhu", "vmulh", "vmulhsu",
    # Divide
    "vdivu", "vdiv", "vremu", "vrem",
    # Multiply-accumulate
    "vmacc", "vnmsac", "vmadd", "vnmsub",
    # Widening add/sub (vv, vx, wv, wx)
    "vwadd", "vwaddu", "vwsub", "vwsubu",
    # Widening multiply
    "vwmul", "vwmulu", "vwmulsu",
    # Widening multiply-accumulate
    "vwmacc", "vwmaccu", "vwmaccsu", "vwmaccus",
    # Note: vwredsum/vwredsumu use OPIVV (not OPMVV), so excluded here
    # Note: vsmul is NOT in OPMVV -- it uses OPIVV/OPIVX (default path)
    # Reduction
    "vredsum", "vredand", "vredor", "vredxor",
    "vredminu", "vredmin", "vredmaxu", "vredmax",
    # Mask logical
    "vmand", "vmnand", "vmandn",
    "vmxor", "vmor", "vmnor", "vmorn", "vmxnor",
    # Mask population / find
    "vcpop", "vfirst",
    "vmsbf", "vmsif", "vmsof",
    # Iota / ID
    "viota", "vid",
    # Compress
    "vcompress",
    # Extension
    "vzext", "vsext",
    # Slide1 (only .vx variants; vslideup/vslidedown themselves are OPIVX)
    "vslide1up", "vslide1down",
    # Scalar move
    "vmv",
    "vmv.x",  # vmv.x.s uses OPMVV (funct3=2)
    "vmv.s",  # vmv.s.x uses OPMVX (funct3=6), routed via suffix "x"
    # Zvbb/Zvbc unary ops
    "vbrev", "vbrev8", "vclz", "vctz", "vcpop", "vrev8",
    "vclmul", "vclmulh",
}

# Bases whose .vv/.v/.vs suffix uses OPFVV, .vf uses OPFVF
# (floating-point bases live in families/vf.py)
OPFVV_BASES: Set[str] = set()

# DESC field lists for the Zvbb instructions whose test source decomposes the
# encoding differently from the canonical funct6/vm/vs2/<src>/funct3/<dst>/
# opcode layout:
#
# * the unary forms name the fixed [19:15] operation selector "rs1", while the
#   canonical layout would call it "vs1" and so report a register index that is
#   really an opcode extension;
# * vror.vi carries a 6-bit immediate split across bit 26 ("imm5") and the
#   [19:15] field ("imm4_0"), with only the top five funct6 bits fixed.
#
# DESC is descriptive - the replay path re-derives every register index from
# the instruction word - but scripts/analyze_data.py reads register indices out
# of it, so the generated string uses the same names as the test source.
_ZVBB_UNARY_DESC = [("funct6", 31, 26), ("vm", 25, 25), ("vs2", 24, 20),
                    ("rs1", 19, 15), ("funct3", 14, 12), ("vd", 11, 7),
                    ("opcode", 6, 0)]
_VROR_VI_DESC = [("funct5", 31, 27), ("imm5", 26, 26), ("vm", 25, 25),
                 ("vs2", 24, 20), ("imm4_0", 19, 15), ("funct3", 14, 12),
                 ("vd", 11, 7), ("opcode", 6, 0)]

DESC_FIELDS = {
    "vbrev.v": _ZVBB_UNARY_DESC,
    "vbrev8.v": _ZVBB_UNARY_DESC,
    "vrev8.v": _ZVBB_UNARY_DESC,
    "vclz.v": _ZVBB_UNARY_DESC,
    "vctz.v": _ZVBB_UNARY_DESC,
    "vcpop.v": _ZVBB_UNARY_DESC,
    "vror.vi": _VROR_VI_DESC,
}

TABLES = FamilyTables(
    funct6=FUNCT6,
    fixed_rs1=FIXED_RS1,
    fixed_vs2=FIXED_VS2,
    vm_fixed_zero=VM_FIXED_ZERO,
    opmvv_bases=OPMVV_BASES,
    opfvv_bases=OPFVV_BASES,
    desc_fields=DESC_FIELDS,
)


class VxCoverpointGenerators(CoverpointGenerators):
    """Coverpoint generators specific to the integer vector family."""

    def gen_cp_csr_vxsat(self) -> List[TestCase]:
        """Cover cp_csr_vxsat: the sticky flag's precondition {0,1}.

        The edge crosses already drive the *result* side (a saturating
        operation sets the flag).  What they cannot reach is the precondition:
        the flag is sticky, so a case that starts at 1 and does not saturate
        must still read back 1.  Emit precondition x {quiet, saturating} per
        supported SEW, with vl=1, LMUL=1 and no mask so the single active
        element decides the outcome.

        The matrix variant 'no_rv32_sew64' (vsmul.vx) marks the RV32 + SEW=64
        combination reserved; like the rest of the generator this models the
        RV64 build the test sets default to.
        """
        if not self.spec.get_cp_variant("cp_csr_vxsat"):
            return []

        root = self.spec.name.split(".")[0]
        unsigned = root.endswith("u")
        cases = []
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            mask = (1 << sew_bits) - 1
            sign_bit = 1 << (sew_bits - 1)
            # Operand pairs that cannot saturate / must saturate.  The .vi
            # forms use imm=1 so the signed/unsigned immediate question does
            # not arise.
            quiet = (0, 0)
            if root == "vsmul":
                # min_neg * min_neg >> (SEW-1) == 2^(SEW-1): always saturates
                loud = (sign_bit, sign_bit)
            elif root.startswith("vssub"):
                loud = (0 if unsigned else sign_bit, 1)
            else:  # vsadd / vsaddu
                loud = (mask if unsigned else sign_bit - 1, 1)

            for pre in (0, 1):
                for vs2_val, src_val in (quiet, loud):
                    cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1,
                                       vxsat=pre)
                    if self.builder.has_scalar_src:
                        cases.append(self.builder.build(
                            cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                            vs2_data=[vs2_val], rs1_data=src_val,
                        ))
                    elif self.builder.has_imm_src:
                        cases.append(self.builder.build(
                            cfg, vd=self.safe_rd(), vs2=4, rs1=0, vm_bit=1,
                            vs2_data=[vs2_val], imm_val=src_val,
                        ))
                    else:
                        cases.append(self.builder.build(
                            cfg, vd=self.safe_rd(), vs2=4, rs1=6, vm_bit=1,
                            vs2_data=[vs2_val], vs1_data=[src_val],
                        ))
        return cases

    def _vindex_corner_cases(self, sew: int, index_bits: int) -> List[TestCase]:
        """The two index shapes the gather/slide corner crosses ask for.

        * index >= VLMAX: element 0 of the index operand is all ones at the
          index EEW.  With LMUL=1 that exceeds VLMAX for the VLEN range these
          sets target (at SEW=8 up to VLEN=2048).
        * vl < index < VLMAX: element 0 is 2 while vl=1 and LMUL=2, so the
          index is past vl but still inside the register group.

        Both keep vstart=0 and a legal vtype, so the std_vec-gated
        vindexEdges crosses sample the same cases.  vd/vs2/vs1 groups are
        disjoint and none of them is v0; vs1=8 stays aligned for the widest
        index EMUL (4) these shapes can produce.
        """
        cases = []
        ones = (1 << index_bits) - 1
        cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=1)
        cases.append(self.builder.build(
            cfg, vd=2, vs2=4, rs1=8, vm_bit=1, vs1_data=[ones],
        ))
        cfg2 = VectorConfig(sew=sew, lmul=LMUL_M2, vl=1)
        if cfg2.is_legal(self.vlenb) and cfg2.vlmax(self.vlenb) > 2:
            cases.append(self.builder.build(
                cfg2, vd=2, vs2=4, rs1=8, vm_bit=1, vs1_data=[2],
            ))
        return cases

    def gen_cp_custom_vindexCorners(self) -> List[TestCase]:
        """Cover cp_custom_vindexCorners: gather index corner cases.

        The 'ei16' variant (vrgatherei16.vv) indexes at EEW=16 whatever SEW is;
        the plain variant indexes at SEW.
        """
        variant = self.spec.get_cp_variant("cp_custom_vindexCorners")
        if not variant:
            return []
        cases = []
        for sew in self.spec.supported_sew:
            bits = 16 if variant == "ei16" else (8 << sew)
            cases.extend(self._vindex_corner_cases(sew, bits))
        return cases

    def _vindex_vx_cases(self) -> List[TestCase]:
        """Cover cp_custom_vindexVX_rs1_not_truncated_{32,64}.

        The scalar index has to keep its high bit, so rs1 carries 0x80000001
        and 0x8000000000000001 while element 0 of vs2 is non-zero.
        """
        cases = []
        for sew in self.spec.supported_sew:
            cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=1)
            for rs1_val in (0x80000001, 0x8000000000000001):
                cases.append(self.builder.build(
                    cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                    vs2_data=[1], rs1_data=rs1_val,
                ))
        return cases

    def gen_cp_custom(self) -> List[TestCase]:
        """Dispatch the integer-family cp_custom variants.

        vindexVV / vindexVV_ei16 drive the vindexEdges crosses (same index
        shapes as vindexCorners, gated on std_vec instead), vindexVX drives the
        scalar-index truncation crosses.  Everything else - the narrowing
        shift_w* vd-vs2 overlap - stays with the shared generator.
        """
        variant = self.spec.get_cp_variant("cp_custom")
        if variant in ("vindexVV", "vindexVV_ei16"):
            cases = []
            for sew in self.spec.supported_sew:
                bits = 16 if variant == "vindexVV_ei16" else (8 << sew)
                cases.extend(self._vindex_corner_cases(sew, bits))
            return cases
        if variant == "vindexVX":
            return self._vindex_vx_cases()
        return super().gen_cp_custom()


# Coverpoint columns of Vx.csv / Zvbb.csv that produce no stimulus.  A column
# (or cell variant) that is marked in the matrix but absent from this list is
# reported as an unregistered gap and fails the alignment check, so a newly
# added column cannot be silently ignored.
COLUMN_NOTES = [
    ASM_COUNT_NOTE,
    STD_VEC_NOTE,
    ColumnNote(
        "cp_custom", GAP,
        "Implemented: the narrowing shift_wv / shift_wx / shift_wi vd-vs2 "
        "overlap and the vindexVV / vindexVV_ei16 / vindexVX index corners.  "
        "Not implemented: wvv_all / wvx_all / wwv_all (vwadd.vv / vwadd.vx / "
        "vwadd.wv here and Zvbb's vwsll.vv / vwsll.vx / vwsll.vi), whose bins "
        "are cp_custom_allVdOverlapTopVs1_vd_vs1_lmul{1,2,4} and "
        ".../Vs2_vd_vs2_lmul{1,2,4} in Vx8/16/32 and Zvbb8/16/32 "
        "_coverage.svh - a source group placed in the top half of the wider "
        "destination group, which norm:vreg_overlap_legal "
        "(SPEC/v-st-ext.adoc) allows.  The alignment report lists every other "
        "marked variant with its row count."),
    ColumnNote(
        "cp_custom_vreductionw", GAP,
        "Widening reduction at LMUL=8 (vd/vs1 EMUL=16) for vwredsum.vs / "
        "vwredsumu.vs; bins are defined in COVERPOINTS/Vx*_coverage.svh."),
    ColumnNote(
        "cp_custom_shift_wi_all", GAP,
        "Marked for the four narrowing .wi rows, but no matching bin exists "
        "in COVERPOINTS/Vx*_coverage.svh (only shift_wv / shift_wx bins are "
        "generated); the coverage side needs a decision before stimulus can "
        "target it."),
]

# Values of the matrix "Type" column whose instructions take no vs1/rs1/
# immediate source: vs2 is their only source operand, so no source DATA key is
# expected for them.
#   MM    vmsbf.m / vmsif.m / vmsof.m  (mask set from vs2)
#   VEXT  vzext.vfN / vsext.vfN        (extension from vs2)
#   VID   vid.v                        (element index)
#   VM    viota.m                      (mask prefix sum from vs2)
#   VMVR  vmv1r.v ... vmv8r.v          (whole register move from vs2)
#   VV    vbrev.v / vbrev8.v / vrev8.v / vclz.v / vctz.v / vcpop.v
NO_SOURCE_TYPES: Set[str] = {"MM", "VEXT", "VID", "VM", "VMVR", "VV"}

FAMILY = Family(
    name="vx",
    csv_names=["Vx.csv", "Zvbb.csv"],
    tables=TABLES,
    generator_class=VxCoverpointGenerators,
    default_sew=SEW_E8,
    column_notes=COLUMN_NOTES,
    no_source_types=NO_SOURCE_TYPES,
)
