"""Vector cryptography families: COVERPOINTS/Zvkg.csv, Zvkned.csv, Zvknha.csv,
Zvknhb.csv, Zvksed.csv and Zvksh.csv.

One family serves all six matrices because the instructions share one encoding
space and one operand model; they differ only in element-group geometry, which
is derived per instruction and per SEW below.

Encoding (SPEC/vector-crypto.adoc, wavedrom blocks of each instruction)

* opcode is OP-VE (0x77), not the OP-V (0x57) the arithmetic families use;
* funct3 is OPMVV for every form, including the ``.vi`` ones;
* the vm bit is part of the encoding as a constant 1, so these instructions
  have no masked form and no "vm" DATA key is ever emitted;
* bits[19:15] carry either a vector source register (vghsh.vv, vsha2*.vv,
  vsm3me.vv), a fixed operation selector that distinguishes siblings sharing a
  funct6 (the vaes* / vsm4r / vgmul forms), or a 5-bit unsigned round immediate
  (vaeskf1.vi, vaeskf2.vi, vsm4k.vi, vsm3c.vi).

Element groups

Every instruction operates on element groups of EGW = EGS * SEW bits, EGS being
4 for all of them except the SM3 pair (EGS=8).  Three consequences drive the
whole generator, and each of them is a Reserved Encoding when violated, i.e. the
replayed case traps and the coverage bin it was meant to hit is never sampled:

* vl and vstart must be multiples of EGS, so no column may use vl=1;
* EMUL * VLEN must be at least EGW, which rules out fractional LMUL entirely at
  VLEN=128 and rules out LMUL=1 for the 256-bit groups (SM3, and SHA-2 at
  SEW=64);
* SEW is restricted per instruction (32 for all of them, 32 or 64 for SHA-2).

The matrices state those widths in their variant markers ("egs4_SEWS_32")
instead of EFFEW* columns, which coverpoint.spec turns into supported_sew.

Coverage-side sampling windows (COVERPOINTS/Zvk*_coverage.svh)

* the register-scan and comparison coverpoints sample at any legal LMUL, but
  their ignore_bins only spare the registers that a smaller VLEN would make
  illegal, so the scan step is derived from the smallest LMUL this instruction
  has a legal encoding at for the VLEN being generated;
* every *_edges coverpoint is gated on vlmul == 2 for EGS=4 and vlmul == 3 for
  EGS=8, and reads the group with get_vr_val_lmul4 / _lmul8, so edge cases are
  emitted at exactly that LMUL with vl = EGS (the first element group is the
  sampled one);
* the edge bins are the five whole-group patterns zero / ones / walkodd /
  walkeven / random over EGW bits, i.e. every element of the group repeats the
  same SEW-wide pattern;
* the "subbytes" variants of Zvkned add sixteen per-byte coverpoints over the
  first element group, binned at every sixteenth byte value, crossed with the
  five group patterns of the other operand;
* mask_enabled_agnostic_* samples insn[25] with bins enabled = {1'b1}, i.e. the
  agnostic cross wants the unmasked encoding - which is the only one these
  instructions have - so it is reached with vm=1 rather than vm=0.

COVERPOINTS/Zvknhb.csv carries two rows per instruction (SEW=32 and SEW=64);
coverpoint.spec merges them into one spec whose supported_sew is the union, and
the zvknh test set generates from that superset matrix so that one .data file
feeds both the Zvknha and the Zvknhb covergroups.
"""

import random
from typing import Dict, List, Optional, Set, Tuple

from ..case import TestCase, TestCaseBuilder
from ..consts import (
    ALL_LMUL, LMUL_M1, LMUL_M4, LMUL_M8, OPMVV, SEW_E32,
)
from ..coverpoints import CoverpointGenerators
from ..encode import InstructionEncoder
from ..vtype import VectorConfig
from .base import (
    ASM_COUNT_NOTE, ColumnNote, Family, FamilyTables, GAP, INCIDENTAL,
)

# OP-VE, the opcode every Zvk* instruction uses (SPEC/vector-crypto.adoc).
OP_VE = 0x77

# funct6 per instruction *full name*: the .vv and the .vs form of the AES and
# SM4 round instructions differ in funct6 (101000 / 101001), so a base-name
# entry would silently encode the wrong form.
FUNCT6 = {
    # Zvkg - GF(2^128) GCM
    "vghsh.vv": 0x2C,
    "vgmul.vv": 0x28,
    # Zvkned - AES rounds
    "vaesef.vv": 0x28, "vaesef.vs": 0x29,
    "vaesem.vv": 0x28, "vaesem.vs": 0x29,
    "vaesdf.vv": 0x28, "vaesdf.vs": 0x29,
    "vaesdm.vv": 0x28, "vaesdm.vs": 0x29,
    "vaeskf1.vi": 0x22, "vaeskf2.vi": 0x2A,
    "vaesz.vs": 0x29,
    # Zvknh[ab] - SHA-2
    "vsha2ms.vv": 0x2D, "vsha2ch.vv": 0x2E, "vsha2cl.vv": 0x2F,
    # Zvksed - SM4
    "vsm4k.vi": 0x21, "vsm4r.vv": 0x28, "vsm4r.vs": 0x29,
    # Zvksh - SM3
    "vsm3me.vv": 0x20, "vsm3c.vi": 0x2B,
}

# Fixed bits[19:15] operation selector, for the forms whose sibling set shares
# a funct6 (SPEC/vector-crypto.adoc encoding tables).
FIXED_RS1 = {
    "vgmul.vv": 0x11,
    "vaesef.vv": 0x03, "vaesef.vs": 0x03,
    "vaesem.vv": 0x02, "vaesem.vs": 0x02,
    "vaesdf.vv": 0x01, "vaesdf.vs": 0x01,
    "vaesdm.vv": 0x00, "vaesdm.vs": 0x00,
    "vaesz.vs": 0x07,
    "vsm4r.vv": 0x10, "vsm4r.vs": 0x10,
}

# Every form uses OPMVV, including the .vi ones (the round immediate lives in
# bits[19:15] but funct3 is still OPMVV).
OPMVV_BASES = {
    "vghsh", "vgmul",
    "vaesef", "vaesem", "vaesdf", "vaesdm", "vaeskf1", "vaeskf2", "vaesz",
    "vsha2ms", "vsha2ch", "vsha2cl",
    "vsm4k", "vsm4r", "vsm3me", "vsm3c",
}

# Element-group size in elements, per instruction root.  Everything not listed
# works on 128-bit groups of four SEW=32 elements; the SM3 pair works on
# 256-bit groups of eight (SPEC/vector-crypto.adoc Arguments tables).
EGS_BY_ROOT = {
    "vsm3me": 8,
    "vsm3c": 8,
}
DEFAULT_EGS = 4

# Matrix "Type" values whose vs2 operand is a single scalar element group
# broadcast to every group of the destination, rather than a vector of them.
SCALAR_EG_TYPES = {"VS_EGS4"}

# DESC field lists, taken from the vop_inst_fields each test case declares: the
# fixed operation selector is named "const_19_15" there and the round immediate
# "uimm", while the canonical layout would call both "vs1".
_CONST_SEL_DESC = [("funct6", 31, 26), ("vm", 25, 25), ("vs2", 24, 20),
                   ("const_19_15", 19, 15), ("funct3", 14, 12), ("vd", 11, 7),
                   ("opcode", 6, 0)]
_UIMM_DESC = [("funct6", 31, 26), ("vm", 25, 25), ("vs2", 24, 20),
              ("uimm", 19, 15), ("funct3", 14, 12), ("vd", 11, 7),
              ("opcode", 6, 0)]

DESC_FIELDS = {name: _CONST_SEL_DESC for name in FIXED_RS1}
DESC_FIELDS.update({name: _UIMM_DESC for name in
                    ("vaeskf1.vi", "vaeskf2.vi", "vsm4k.vi", "vsm3c.vi")})

TABLES = FamilyTables(
    funct6=FUNCT6,
    fixed_rs1=FIXED_RS1,
    opmvv_bases=OPMVV_BASES,
    desc_fields=DESC_FIELDS,
)


# ============================================================================
# Encoder / builder
# ============================================================================

class CryptoEncoder(InstructionEncoder):
    """OP-VE encoder: the shared one with the cryptography opcode and vm=1."""

    def encode(self, vd: int, vs2: int, rs1: int, vm: int,
               funct6: Optional[int] = None) -> int:
        # vm is a constant 1 in every Zvk* encoding, so whatever the caller
        # asked for is overridden here as well as in the builder.
        inst = super().encode(vd, vs2, rs1, 1, funct6=funct6)
        return (inst & ~0x7F) | OP_VE


class CryptoBuilder(TestCaseBuilder):
    """Test-case builder for the element-group operand model.

    Two things differ from the arithmetic builder:

    * no case is ever masked, so no "vm" DATA key is emitted;
    * every operand array is at least one element group long.  The .vs forms
      load their scalar element group with a fixed EGS element count whatever vl
      is (common/v_crypto_common.h crypto_per_run_vd_scalar_vs2), so a vl=0 case
      that only carried one placeholder element would be read out of bounds.
    """

    def __init__(self, encoder: InstructionEncoder, vlenb: int,
                 inst_type: str, suffix: str = "", base_name: str = "",
                 no_mask: bool = False):
        super().__init__(encoder, vlenb, inst_type, suffix=suffix,
                         base_name=base_name, no_mask=True)
        root = encoder.base_name.split(".")[0]
        self.egs = EGS_BY_ROOT.get(root, DEFAULT_EGS)

    def build(self, vcfg: VectorConfig, vd: int, vs2: int, rs1: int,
              vm_bit: int,
              vs2_data: Optional[List[int]] = None,
              rs1_data: Optional[int] = None,
              vs1_data: Optional[List[int]] = None,
              vm_data: Optional[List[int]] = None,
              vd_data: Optional[List[int]] = None,
              imm_val: Optional[int] = None) -> TestCase:
        needed = max(vcfg.vl, self.egs)
        vs2_data = self._pad(vs2_data, needed)
        vs1_data = self._pad(vs1_data, needed)
        vd_data = self._pad(vd_data, needed)
        return super().build(vcfg, vd=vd, vs2=vs2, rs1=rs1, vm_bit=1,
                             vs2_data=vs2_data, rs1_data=rs1_data,
                             vs1_data=vs1_data, vm_data=vm_data,
                             vd_data=vd_data, imm_val=imm_val)

    @staticmethod
    def _pad(values: Optional[List[int]], needed: int) -> Optional[List[int]]:
        """Extend an explicit operand array to ``needed`` elements.

        The pattern is repeated rather than padded with fresh random values, so
        an element-group edge pattern stays an element-group edge pattern when a
        caller asks for a group shorter than the register group it lands in."""
        if values is None or len(values) >= needed:
            return values
        out = list(values)
        while len(out) < needed:
            out.append(values[len(out) % len(values)])
        return out


# ============================================================================
# Coverpoint generators
# ============================================================================

# The five whole-group edge patterns of the *_edges coverpoints, as SEW-wide
# element values: the group pattern is the same SEW-wide word repeated EGS
# times, because {EGS*SEW{1'b0}} / {EGS*SEW{1'b1}} / {EGS*SEW/2{2'b10}} /
# {EGS*SEW/2{2'b01}} are all bit patterns with SEW-wide period.
def _group_edge_values(sew_bits: int) -> Dict[str, int]:
    mask = (1 << sew_bits) - 1
    walk_odd = 0
    walk_even = 0
    for i in range(sew_bits):
        if i % 2 == 1:
            walk_odd |= 1 << i
        else:
            walk_even |= 1 << i
    return {
        "zero": 0,
        "ones": mask,
        "walkodd": walk_odd,
        "walkeven": walk_even,
        "random": random.randint(0, mask),
    }


# Byte values binned by the Zvkned per-byte coverpoints:
# bins subbyte[] = {[0:255]} with (item % 16 == 0).
_SUBBYTE_STEP = 16


class ZvkCoverpointGenerators(CoverpointGenerators):
    """Generators for the element-group operand model."""

    # ----- element-group geometry -----

    def egs(self) -> int:
        """Element group size in elements (4, or 8 for the SM3 pair)."""
        root = self.encoder.base_name.split(".")[0]
        return EGS_BY_ROOT.get(root, DEFAULT_EGS)

    def egw_bits(self, sew_idx: int) -> int:
        """Element group width in bits at this SEW."""
        return self.egs() * (8 << sew_idx)

    def is_scalar_eg(self) -> bool:
        """True when vs2 is one scalar element group (the .vs forms)."""
        return self.inst_type in SCALAR_EG_TYPES

    def scalar_eg_regs(self, sew_idx: int) -> int:
        """Registers the scalar element group of the .vs forms occupies."""
        vlen_bits = self.vlenb * 8
        return (self.egw_bits(sew_idx) + vlen_bits - 1) // vlen_bits

    def legal_lmuls(self, sew_idx: int) -> List[int]:
        """LMULs this instruction has a legal encoding at.

        EMUL * VLEN must hold at least one element group, which is the same
        condition as VLMAX >= EGS; fractional LMULs therefore drop out unless
        VLEN alone is already wider than the group."""
        egw = self.egw_bits(sew_idx)
        out = []
        for lmul in ALL_LMUL:
            cfg = VectorConfig(sew=sew_idx, lmul=lmul)
            if not cfg.is_legal(self.vlenb):
                continue
            if self.vlenb * 8 * cfg.lmul_fraction >= egw:
                out.append(lmul)
        return out

    def min_lmul(self, sew_idx: int) -> int:
        """Smallest LMUL with a legal encoding, i.e. the register alignment an
        operand group has to honour at best."""
        lmuls = self.legal_lmuls(sew_idx)
        return lmuls[0] if lmuls else LMUL_M1

    @staticmethod
    def group_regs(lmul: int) -> int:
        """Registers one operand group occupies at this LMUL."""
        if lmul == LMUL_M8:
            return 8
        if lmul == LMUL_M4:
            return 4
        if lmul in (LMUL_M1, 5, 6, 7):
            return 1
        return 2

    def edge_lmul(self, sew_idx: int) -> int:
        """LMUL the *_edges coverpoints sample at (vlmul == 2 for EGS=4,
        vlmul == 3 for EGS=8), or the smallest legal one when that LMUL has no
        legal encoding at this VLEN."""
        want = LMUL_M8 if self.egs() == 8 else LMUL_M4
        lmuls = self.legal_lmuls(sew_idx)
        if want in lmuls:
            return want
        return lmuls[0] if lmuls else want

    def vl_choices(self, sew_idx: int, lmul: int) -> List[int]:
        """vl values the cp_csr_vl_edges_* bins ask for: one element group,
        VLMAX, and a legal middle value when there is room for one.  Every
        value is a multiple of EGS, since anything else is reserved."""
        egs = self.egs()
        vlmax = VectorConfig(sew=sew_idx, lmul=lmul).vlmax(self.vlenb)
        choices = {egs, vlmax}
        mid = vlmax // 2
        mid -= mid % egs
        if egs < mid < vlmax:
            choices.add(mid)
        return sorted(v for v in choices if 0 < v <= vlmax and v % egs == 0)

    def scan_regs(self, sew_idx: int) -> List[int]:
        """Register indices an operand group can start at."""
        step = self.group_regs(self.min_lmul(sew_idx))
        return list(range(0, 32, step))

    def base_config(self, sew_idx: Optional[int] = None) -> Tuple[int, VectorConfig]:
        """Smallest legal configuration: one element group at the smallest LMUL
        that can hold it."""
        if sew_idx is None:
            sew_idx = self.default_sew if self.default_sew in self.spec.supported_sew \
                else self.spec.supported_sew[0]
        lmul = self.min_lmul(sew_idx)
        vl = self.egs()
        vlmax = VectorConfig(sew=sew_idx, lmul=lmul).vlmax(self.vlenb)
        return sew_idx, VectorConfig(sew=sew_idx, lmul=lmul, vl=min(vl, vlmax))

    def default_config(self, sew: Optional[int] = None) -> VectorConfig:
        return self.base_config(sew)[1]

    # ----- register picking -----

    def _pick_group(self, sew_idx: int, exclude: Set[int],
                    size: Optional[int] = None) -> int:
        """First register index whose group stays clear of ``exclude``."""
        step = self.group_regs(self.min_lmul(sew_idx))
        span = size if size is not None else step
        for reg in range(0, 32, step):
            group = set(range(reg, reg + span))
            if group & exclude:
                continue
            if any(reg <= other < reg + span or other <= reg < other + step
                   for other in exclude):
                continue
            return reg
        return 0

    def _operand_regs(self, sew_idx: int, want_vs1: bool) -> Tuple[int, int, int]:
        """Disjoint (vd, vs2, vs1) group starts honouring the alignment."""
        vd = self._pick_group(sew_idx, {0})
        vs2_span = (self.scalar_eg_regs(sew_idx) if self.is_scalar_eg()
                    else self.group_regs(self.min_lmul(sew_idx)))
        vs2 = self._pick_group(sew_idx, set(range(vd, vd + self.group_regs(
            self.min_lmul(sew_idx)))), size=vs2_span)
        vs1 = 0
        if want_vs1:
            vs1 = self._pick_group(sew_idx, set(
                range(vd, vd + self.group_regs(self.min_lmul(sew_idx)))) |
                set(range(vs2, vs2 + vs2_span)))
        return vd, vs2, vs1

    # ----- register scan columns -----

    def gen_cp_vd(self) -> List[TestCase]:
        variant = self.spec.get_cp_variant("cp_vd")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self.default_config(sew_idx)
            for vd in self.scan_regs(sew_idx):
                vs2 = self._pick_group(sew_idx, set(
                    range(vd, vd + self.group_regs(self.min_lmul(sew_idx)))),
                    size=(self.scalar_eg_regs(sew_idx)
                          if self.is_scalar_eg() else None))
                vs1 = self._pick_group(sew_idx, {vd, vs2} | set(
                    range(vs2, vs2 + self.group_regs(self.min_lmul(sew_idx)))))
                cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=vs1,
                                                vm_bit=1))
        return cases

    def gen_cp_vs2(self) -> List[TestCase]:
        variant = self.spec.get_cp_variant("cp_vs2")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self.default_config(sew_idx)
            span = (self.scalar_eg_regs(sew_idx) if self.is_scalar_eg()
                    else self.group_regs(self.min_lmul(sew_idx)))
            step = span if self.is_scalar_eg() else self.group_regs(
                self.min_lmul(sew_idx))
            for vs2 in range(0, 32, step):
                vd = self._pick_group(sew_idx, set(range(vs2, vs2 + span)))
                vs1 = self._pick_group(sew_idx, {vd, vs2} | set(
                    range(vd, vd + self.group_regs(self.min_lmul(sew_idx)))))
                cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=vs1,
                                                vm_bit=1))
        return cases

    def gen_cp_vs1(self) -> List[TestCase]:
        variant = self.spec.get_cp_variant("cp_vs1")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self.default_config(sew_idx)
            for vs1 in self.scan_regs(sew_idx):
                vd = self._pick_group(sew_idx, {vs1})
                vs2 = self._pick_group(sew_idx, {vd, vs1} | set(
                    range(vd, vd + self.group_regs(self.min_lmul(sew_idx)))))
                cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=vs1,
                                                vm_bit=1))
        return cases

    # ----- register comparison columns -----
    #
    # The comparisons ask for operand groups that share a register index.  For
    # most of these instructions that is a Reserved Encoding (the vd group may
    # not overlap vs1/vs2, and the .vs forms may not overlap the scalar element
    # group), so the replayed case takes the expected-illegal path.  The matrix
    # marks the column, so the stimulus is emitted; whether the coverage side
    # can ever sample it is a question for the matrix, not something to hide by
    # skipping the column.

    def _gen_cmp(self, column: str, assign) -> List[TestCase]:
        variant = self.spec.get_cp_variant(column)
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self.default_config(sew_idx)
            for reg in self.scan_regs(sew_idx):
                vd, vs2, vs1 = assign(sew_idx, reg)
                cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=vs1,
                                                vm_bit=1))
        return cases

    def gen_cmp_vd_vs2(self) -> List[TestCase]:
        def assign(sew_idx, reg):
            other = self._pick_group(sew_idx, {reg})
            return reg, reg, other
        return self._gen_cmp("cmp_vd_vs2", assign)

    def gen_cmp_vd_vs1(self) -> List[TestCase]:
        def assign(sew_idx, reg):
            other = self._pick_group(sew_idx, {reg})
            return reg, other, reg
        return self._gen_cmp("cmp_vd_vs1", assign)

    def gen_cmp_vs1_vs2(self) -> List[TestCase]:
        def assign(sew_idx, reg):
            other = self._pick_group(sew_idx, {reg})
            return other, reg, reg
        return self._gen_cmp("cmp_vs1_vs2", assign)

    def gen_cmp_vd_vs1_vs2(self) -> List[TestCase]:
        def assign(sew_idx, reg):
            return reg, reg, reg
        return self._gen_cmp("cmp_vd_vs1_vs2", assign)

    # ----- immediate column -----

    def gen_cp_imm_5bit(self) -> List[TestCase]:
        """Round-number immediate: bins uimm[] = {[0:31]}, so all 32 values."""
        variant = self.spec.get_cp_variant("cp_imm_5bit")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self.default_config(sew_idx)
            vd, vs2, _ = self._operand_regs(sew_idx, want_vs1=False)
            for imm in range(0, 32):
                cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=0,
                                                vm_bit=1, imm_val=imm))
        return cases

    # ----- edge columns -----

    def _edge_config(self, sew_idx: int) -> VectorConfig:
        """Configuration the *_edges coverpoints sample at."""
        lmul = self.edge_lmul(sew_idx)
        vlmax = VectorConfig(sew=sew_idx, lmul=lmul).vlmax(self.vlenb)
        return VectorConfig(sew=sew_idx, lmul=lmul, vl=min(self.egs(), vlmax))

    def _group_pattern(self, sew_idx: int, name: str) -> List[int]:
        """One element group filled with the SEW-wide pattern ``name``."""
        value = _group_edge_values(8 << sew_idx)[name]
        return [value] * self.egs()

    def _byte_pattern(self, sew_idx: int, byte_value: int) -> List[int]:
        """One element group whose every byte is ``byte_value``, so that all
        sixteen per-byte coverpoints of the group see it at once."""
        bits = 8 << sew_idx
        word = 0
        for i in range(bits // 8):
            word |= byte_value << (i * 8)
        return [word] * self.egs()

    def _subbyte_values(self) -> List[int]:
        return list(range(0, 256, _SUBBYTE_STEP))

    @staticmethod
    def _is_subbytes(column_variant: str) -> bool:
        return "subbytes" in column_variant

    @staticmethod
    def _is_sm_subbytes(column_variant: str) -> bool:
        """True for the SM4 S-box variants, whose coverpoints sample a
        coverage-library helper's output rather than a register byte."""
        return "subbytes" in column_variant and "_sm_" in column_variant

    def _edge_operands(self, sew_idx: int) -> Tuple[int, int, int]:
        """Aligned, disjoint operand groups wide enough for the edge LMUL."""
        lmul = self.edge_lmul(sew_idx)
        step = self.group_regs(lmul)
        vd = step if step > 1 else 2
        vs2 = vd + step
        vs1 = vs2 + step
        if vs1 + step > 32:
            vs1 = 0
        return vd, vs2, vs1

    def _gen_edges(self, column: str, operand: str) -> List[TestCase]:
        """Edge cases for one operand: five whole-group patterns, or the
        sixteen binned byte values when the matrix asks for the subbytes
        variant of that operand."""
        variant = self.spec.get_cp_variant(column)
        if not variant:
            return []
        if self._is_sm_subbytes(variant):
            # COVERPOINTS/Zvksed.csv marks the SM4 variants, whose coverpoints
            # sample the S-box output of the coverage library's own
            # shangmi_*_subbyte() helper rather than a register byte; see the
            # family's column notes.
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self._edge_config(sew_idx)
            vd, vs2, vs1 = self._edge_operands(sew_idx)
            regs = {"vd": vd, "vs2": vs2, "vs1": vs1}
            data_keys = {"vd": "vd_data", "vs2": "vs2_data", "vs1": "vs1_data"}
            if self._is_subbytes(variant):
                payloads = [self._byte_pattern(sew_idx, b)
                            for b in self._subbyte_values()]
            else:
                payloads = [self._group_pattern(sew_idx, name)
                            for name in _group_edge_values(8 << sew_idx)]
            for payload in payloads:
                kwargs: Dict[str, List[int]] = {data_keys[operand]: payload}
                # The other operands stay random; only the scanned one carries
                # the pattern.  A .vs form reads a single scalar element group
                # out of vs2, which the builder already sizes.
                if self.builder.has_vector_src1 and "vs1_data" not in kwargs:
                    kwargs["vs1_data"] = self._group_pattern(sew_idx, "random")
                cases.append(self.builder.build(
                    cfg, vd=regs["vd"], vs2=regs["vs2"], rs1=regs["vs1"],
                    vm_bit=1, **kwargs))
        return cases

    def gen_cp_vs2_edges(self) -> List[TestCase]:
        return self._gen_edges("cp_vs2_edges", "vs2")

    def gen_cp_vd_edges(self) -> List[TestCase]:
        return self._gen_edges("cp_vd_edges", "vd")

    def gen_cp_vs1_edges(self) -> List[TestCase]:
        return self._gen_edges("cp_vs1_edges", "vs1")

    # ----- edge crosses -----

    def _cross_payloads(self, sew_idx: int, variant: str,
                        which: str) -> List[List[int]]:
        """Operand payloads for one side of an edge cross.

        ``variant`` is the marker of the cross column, which also says which
        side is the per-byte one: 'subbytes' puts the byte scan on vd, the
        'subbytes_vs2' spelling puts it on vs2."""
        byte_side = ("vs2" if "subbytes_vs2" in variant else
                     "vd" if "subbytes" in variant else None)
        if byte_side == which:
            return [self._byte_pattern(sew_idx, b)
                    for b in self._subbyte_values()]
        return [self._group_pattern(sew_idx, name)
                for name in _group_edge_values(8 << sew_idx)]

    def _gen_edge_cross(self, column: str, first: str,
                        second: str) -> List[TestCase]:
        variant = self.spec.get_cp_variant(column)
        if not variant:
            return []
        if self._is_sm_subbytes(variant):
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = self._edge_config(sew_idx)
            vd, vs2, vs1 = self._edge_operands(sew_idx)
            first_payloads = self._cross_payloads(sew_idx, variant, first)
            second_payloads = self._cross_payloads(sew_idx, variant, second)
            for lhs in first_payloads:
                for rhs in second_payloads:
                    kwargs: Dict[str, List[int]] = {
                        "vd_data": lhs if first == "vd" else (
                            rhs if second == "vd" else None),
                        "vs2_data": lhs if first == "vs2" else (
                            rhs if second == "vs2" else None),
                        "vs1_data": lhs if first == "vs1" else (
                            rhs if second == "vs1" else None),
                    }
                    kwargs = {k: v for k, v in kwargs.items() if v is not None}
                    # An operand that takes part in no side of the cross still
                    # has to carry a legal group; keep it random.
                    if self.builder.has_vector_src1 and "vs1_data" not in kwargs:
                        kwargs["vs1_data"] = self._group_pattern(sew_idx,
                                                                 "random")
                    cases.append(self.builder.build(
                        cfg, vd=vd, vs2=vs2, rs1=vs1, vm_bit=1, **kwargs))
        return cases

    def gen_cr_vs2_vs1_edges(self) -> List[TestCase]:
        return self._gen_edge_cross("cr_vs2_vs1_edges", "vs2", "vs1")

    def gen_cr_vs2_vd_edges(self) -> List[TestCase]:
        return self._gen_edge_cross("cr_vs2_vd_edges", "vs2", "vd")

    def gen_cr_vs1_vd_edges(self) -> List[TestCase]:
        return self._gen_edge_cross("cr_vs1_vd_edges", "vs1", "vd")

    # ----- configuration columns -----

    def gen_cr_vl_lmul(self) -> List[TestCase]:
        """SEW x LMUL x vl edges, restricted to the configurations this
        instruction has a legal encoding at: LMUL must hold an element group and
        vl must be a multiple of EGS."""
        variant = self.spec.get_cp_variant("cr_vl_lmul")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            for lmul in self.legal_lmuls(sew_idx):
                step = self.group_regs(lmul)
                vd, vs2, vs1 = step, step * 2, step * 3
                if vs1 + step > 32:
                    vs1 = 0
                for vl in self.vl_choices(sew_idx, lmul):
                    cfg = VectorConfig(sew=sew_idx, lmul=lmul, vl=vl,
                                       vta=random.randint(0, 1),
                                       vma=random.randint(0, 1))
                    cases.append(self.builder.build(cfg, vd=vd, vs2=vs2,
                                                    rs1=vs1, vm_bit=1))
        return cases

    def gen_cr_vtype_agnostic(self) -> List[TestCase]:
        """vta x vma with the unmasked encoding.

        mask_enabled_agnostic_* samples insn[25] and only bins it at 1, i.e. the
        cross wants vm=1 - which is also the only encoding these instructions
        have.  vl stays below VLMAX where possible so that the vta half of the
        cross has a tail to act on."""
        variant = self.spec.get_cp_variant("cr_vtype_agnostic")
        if not variant:
            return []
        cases = []
        egs = self.egs()
        for sew_idx in self.spec.supported_sew:
            lmuls = self.legal_lmuls(sew_idx)
            if not lmuls:
                continue
            for vta in (0, 1):
                for vma in (0, 1):
                    lmul = random.choice(lmuls)
                    vlmax = VectorConfig(sew=sew_idx, lmul=lmul).vlmax(self.vlenb)
                    vl = vlmax
                    if vlmax > egs:
                        below = vlmax - egs
                        below -= below % egs
                        vl = below if below > 0 else vlmax
                    cfg = VectorConfig(sew=sew_idx, lmul=lmul, vl=vl,
                                       vta=vta, vma=vma)
                    step = self.group_regs(lmul)
                    vd, vs2, vs1 = step, step * 2, step * 3
                    if vs1 + step > 32:
                        vs1 = 0
                    cases.append(self.builder.build(cfg, vd=vd, vs2=vs2,
                                                    rs1=vs1, vm_bit=1))
        return cases

    def gen_cp_vl_0(self) -> List[TestCase]:
        """vl=0, which is a multiple of every EGS and so stays legal."""
        variant = self.spec.get_cp_variant("cp_vl_0")
        if not variant:
            return []
        cases = []
        for sew_idx in self.spec.supported_sew:
            cfg = VectorConfig(sew=sew_idx, lmul=self.min_lmul(sew_idx), vl=0)
            vd, vs2, vs1 = self._operand_regs(sew_idx,
                                              want_vs1=self.builder.has_vector_src1)
            group = self._group_pattern(sew_idx, "random")
            kwargs: Dict[str, List[int]] = {"vs2_data": group, "vd_data": group}
            if self.builder.has_vector_src1:
                kwargs["vs1_data"] = group
            cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=vs1,
                                            vm_bit=1, **kwargs))
        return cases


# ============================================================================
# Family registration
# ============================================================================

# Columns of the six matrices that produce no stimulus.  A column marked in a
# matrix but absent from this list is reported as an unregistered gap, so
# nothing can be silently ignored.
COLUMN_NOTES = [
    ASM_COUNT_NOTE,
    ColumnNote(
        "cp_custom", GAP,
        "Marked nist_gcm_SEWS_32 (Zvkg.csv), act3_crypto_SEWS_32 "
        "(Zvkned.csv) and nist_sha_SEWS_32 / nist_sha_SEWS_64 "
        "(Zvknha.csv, Zvknhb.csv), but no covergroup in "
        "COVERPOINTS/Zvkg_coverage.svh, Zvkned_coverage.svh, "
        "Zvknha_coverage.svh or Zvknhb_coverage.svh defines a coverpoint or "
        "cross for any of them: the matrices name a custom coverpoint the "
        "coverage side has not generated bins for yet.  Stimulus cannot be "
        "aimed at a bin that does not exist, so the coverage side needs the "
        "definition first."),
    ColumnNote(
        "cp_vs2_edges", GAP,
        "Implemented for the whole-group patterns and for the Zvkned per-byte "
        "variants.  Not implemented for egs4_subbytes_sm_SEWS_32 "
        "(Zvksed.csv, vsm4k.vi): its coverpoints "
        "cp_vs2_edges_egs4_sm_byte_{0..3} sample "
        "shangmi_key_schedule_subbyte(vs2 group, imm, byte), a helper of the "
        "coverage library whose definition is not part of this repository, so "
        "the input that produces a given S-box output byte cannot be derived "
        "here.  Guessing it would emit cases that execute legally and still "
        "miss every bin.",
        variants={"egs4_subbytes_sm_SEWS_32"}),
    ColumnNote(
        "cp_vd_edges", GAP,
        "Implemented for the whole-group patterns and for the Zvkned per-byte "
        "variants.  Not implemented for egs4_subbytes_sm_SEWS_32 "
        "(Zvksed.csv, vsm4r.vv / vsm4r.vs): its coverpoints "
        "cp_vd_edges_egs4_sm_byte_{0..3} sample shangmi_round_subbyte(vd "
        "group, vs2 group, byte), another coverage-library helper that is not "
        "defined in this repository.",
        variants={"egs4_subbytes_sm_SEWS_32"}),
    ColumnNote(
        "cr_vs2_vd_edges", GAP,
        "Implemented for the whole-group cross and for both Zvkned per-byte "
        "crosses (cr_vs2_vd_edges_egs4_subbytes_{0..15} and "
        "..._subbytes_vs2_{0..15}).  Not implemented for "
        "egs4_subbytes_sm_SEWS_32 (Zvksed.csv): "
        "cr_vs2_vd_edges_egs4_subbytes_sm_{0..3} crosses the five group "
        "patterns with the SM4 S-box byte coverpoints described above.",
        variants={"egs4_subbytes_sm_SEWS_32"}),
]

# Matrix "Type" values whose instructions take no vs1 source and no immediate:
# vd and vs2 are their only vector operands (the AES / SM4 round and the .vs
# broadcast forms).  vgmul.vv is one of them too - its bits[19:15] are the fixed
# selector 10001, not a register.
NO_SOURCE_TYPES: Set[str] = {"VV_EGS4", "VS_EGS4"}

FAMILY = Family(
    name="zvk",
    csv_names=["Zvkg.csv", "Zvkned.csv", "Zvknha.csv", "Zvknhb.csv",
               "Zvksed.csv", "Zvksh.csv"],
    tables=TABLES,
    generator_class=ZvkCoverpointGenerators,
    encoder_class=CryptoEncoder,
    builder_class=CryptoBuilder,
    default_sew=SEW_E32,
    column_notes=COLUMN_NOTES,
    no_source_types=NO_SOURCE_TYPES,
)
