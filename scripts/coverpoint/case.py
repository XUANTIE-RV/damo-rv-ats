"""Test-case emission: the .data record shape (CSR/DATA/INST/DESC) and the
register selection helpers (variant-aware ranges, LMUL alignment, non-overlap)."""

import random
from dataclasses import dataclass
from typing import Dict, List, Optional, Set

from .consts import (
    FP_SCALAR_DST_TYPES, FP_SCALAR_SRC_TYPES, IMM_SRC_TYPES, LMUL_M1, LMUL_M2,
    LMUL_M4, LMUL_M8, LMUL_MF2, LMUL_MF4, LMUL_MF8, NARROWING_BASES,
    SAFE_GPRS, SCALAR_DST_TYPES, SCALAR_SRC_TYPES, VECTOR_SRC1_TYPES, VFVM_TYPE,
    WIDENING_BASES, WIDE_VS2_SUFFIXES,
)
from .encode import InstructionEncoder
from .vtype import VectorConfig


# ============================================================================
# Test Case Builder
# ============================================================================

@dataclass
class TestCase:
    """A single test case entry in the .data file."""
    csr: Dict[str, str]
    data: Dict[str, List[str]]
    inst: str
    desc: str

    def to_dict(self) -> dict:
        return {
            "CSR": self.csr,
            "DATA": self.data,
            "INST": self.inst,
            "DESC": self.desc,
        }


class TestCaseBuilder:
    """Build individual test cases for any instruction type."""

    def __init__(self, encoder: InstructionEncoder, vlenb: int,
                 inst_type: str, suffix: str = "", base_name: str = "",
                 no_mask: bool = False):
        self.encoder = encoder
        self.vlenb = vlenb
        self.inst_type = inst_type
        self.has_scalar_src = inst_type in SCALAR_SRC_TYPES
        self.has_fp_scalar_src = inst_type in FP_SCALAR_SRC_TYPES or inst_type in VFVM_TYPE
        self.has_vector_src1 = inst_type in VECTOR_SRC1_TYPES
        self.has_imm_src = inst_type in IMM_SRC_TYPES
        self.has_scalar_dst = inst_type in SCALAR_DST_TYPES
        self.has_fp_scalar_dst = inst_type in FP_SCALAR_DST_TYPES
        # no_mask is CSV-driven (InstructionSpec.is_nomask): force vm=1 only for
        # instructions whose unmasked encoding is the sole legal one.
        self.no_mask = no_mask
        # VVIU6 carries a 6-bit unsigned immediate (e.g. vror.vi): imm[4:0] is
        # in the rs1 field and imm[5] is in bit 26 (the LSB of funct6).
        self.imm6 = inst_type == "VVIU6"
        # Use root base name for widening/narrowing detection
        root_base = base_name.split(".")[0] if base_name else ""
        # Widening / narrowing data width flags
        is_widening = root_base in WIDENING_BASES
        is_narrowing = root_base in NARROWING_BASES
        has_wide_vs2_suffix = suffix in WIDE_VS2_SUFFIXES
        # vs2 is 2*SEW for: .w variants of widening, and all narrowing
        self.vs2_is_wide = has_wide_vs2_suffix or is_narrowing
        # vd is 2*SEW for: all widening (both .vv/.vx and .wv/.wx)
        self.vd_is_wide = is_widening

    def build(self, vcfg: VectorConfig, vd: int, vs2: int, rs1: int,
              vm_bit: int,
              vs2_data: Optional[List[int]] = None,
              rs1_data: Optional[int] = None,
              vs1_data: Optional[List[int]] = None,
              vm_data: Optional[List[int]] = None,
              vd_data: Optional[List[int]] = None,
              imm_val: Optional[int] = None) -> TestCase:
        """Build a complete test case."""
        sew_bits = vcfg.sew_bits
        mask = (1 << sew_bits) - 1
        wide_mask = (1 << min(sew_bits * 2, 64)) - 1
        vl = vcfg.vl

        # For no-mask types, force vm=1
        if self.no_mask:
            vm_bit = 1
        # For instructions where vm must be 0 (vadc/vsbc/vmerge),
        # force vm_bit=0 so that vm_data is correctly generated.
        if self.encoder.vm_must_be_zero:
            vm_bit = 0

        # Generate default operand data if not provided
        if vs2_data is None:
            vs2_m = wide_mask if self.vs2_is_wide else mask
            vs2_data = [random.randint(0, vs2_m) for _ in range(max(vl, 1))]
        if vd_data is None:
            if self.has_scalar_dst or self.has_fp_scalar_dst:
                vd_data = [random.randint(0, (1 << 64) - 1)]
            else:
                vd_m = wide_mask if self.vd_is_wide else mask
                vd_data = [random.randint(0, vd_m) for _ in range(max(vl, 1))]

        # Build DATA dict
        data_dict: Dict[str, List[str]] = {}

        if self.has_scalar_src:
            if rs1_data is None:
                rs1_data = random.randint(0, (1 << 64) - 1)
            data_dict["rs1"] = [hex(rs1_data)]
        elif self.has_fp_scalar_src:
            # FP scalar source: rs1 field is an FPR index, data is FP bit pattern
            if rs1_data is None:
                rs1_data = random.randint(0, mask)
            data_dict["rs1"] = [hex(rs1_data)]
        elif self.has_vector_src1:
            if vs1_data is None:
                vs1_data = [random.randint(0, mask) for _ in range(max(vl, 1))]
            data_dict["vs1"] = [hex(v) for v in vs1_data]
        # For IMM types: no rs1/vs1 data field (imm is in instruction encoding)

        dst_key = "rd" if (self.has_scalar_dst or self.has_fp_scalar_dst) else "vd"
        data_dict[dst_key] = [hex(v) for v in vd_data]

        if vm_bit == 0:
            if vm_data is None:
                vm_data = [random.randint(0, 0xFF) for _ in range(self.vlenb)]
            data_dict["vm"] = [hex(v) for v in vm_data]

        data_dict["vs2"] = [hex(v) for v in vs2_data]

        # Encode instruction
        # For IMM types, the immediate is encoded in the rs1 field
        enc_rs1 = rs1
        enc_funct6 = None
        if self.has_imm_src and imm_val is not None:
            enc_rs1 = imm_val & 0x1F  # 5-bit field
            if self.imm6:
                # 6-bit immediate: imm[5] occupies bit 26 (funct6 LSB), while
                # the upper funct5 bits stay fixed (e.g. vror.vi funct5=0b01010).
                enc_funct6 = self.encoder.funct6 | ((imm_val >> 5) & 0x1)

        inst_val = self.encoder.encode(vd, vs2, enc_rs1, vm_bit,
                                       funct6=enc_funct6)
        desc = self.encoder.desc_string(vd, vs2, enc_rs1, vm_bit,
                                        self.inst_type, funct6=enc_funct6)

        return TestCase(
            csr=vcfg.to_csr_dict(),
            data=data_dict,
            inst=hex(inst_val),
            desc=desc,
        )


# ============================================================================
# Register Utilities
# ============================================================================

def reg_range_for_variant(variant: str, include_v0: bool = True) -> List[int]:
    """Return register list based on variant string."""
    if variant == "emul2":
        regs = list(range(0, 32, 2))
    elif variant == "emul4":
        regs = list(range(0, 32, 4))
    elif variant == "emul8":
        regs = list(range(0, 32, 8))
    elif variant == "nv0":
        return list(range(1, 32))
    elif variant == "eew1":
        return list(range(0, 32))
    else:
        regs = list(range(0, 32))

    if not include_v0 and 0 in regs:
        regs.remove(0)
    return regs


def _group_step(lmul: int) -> int:
    """Number of registers one operand group occupies at this LMUL."""
    if lmul == LMUL_M8:
        return 8
    if lmul == LMUL_M4:
        return 4
    if lmul == LMUL_M2:
        return 2
    return 1


# LMUL encoding of a group twice as wide.  A widening destination and a
# double-width (.w or narrowing) source group 2*LMUL registers, so they have
# to be aligned to that and stay disjoint from the other operands.  LMUL=8 has
# no doubled encoding (EMUL=16 is reserved); such an instruction is a reserved
# encoding whatever the registers are, so the caller's plain LMUL is returned.
LMUL_DOUBLED = {
    LMUL_MF8: LMUL_MF4, LMUL_MF4: LMUL_MF2, LMUL_MF2: LMUL_M1,
    LMUL_M1: LMUL_M2, LMUL_M2: LMUL_M4, LMUL_M4: LMUL_M8,
    LMUL_M8: LMUL_M8,
}


def aligned_regs_for_lmul(lmul: int, count: int = 3,
                          need_gpr: bool = False,
                          op_lmuls: Optional[List[int]] = None) -> List[int]:
    """Return non-overlapping aligned register indices for given LMUL.
    Returns list of [vd, vs2, vs1_or_rs1_idx] that satisfy alignment
    and avoid overlap.

    When need_gpr is True, the third element is a safe GPR index (x8-x27)
    instead of a vector register index, matching the framework's get_inst
    constraint for RegClass::Int fields.

    ``op_lmuls`` overrides the grouping per returned operand, for instructions
    whose operands are not all LMUL wide (a widening destination or a
    double-width source groups 2*LMUL registers and must be aligned to that).
    Without it every operand group is exactly LMUL wide, which is what the
    equal-width arithmetic instructions use.
    """
    if op_lmuls is not None:
        used: Set[int] = set()
        result: List[int] = []
        for op_lmul in list(op_lmuls)[:2 if need_gpr else count]:
            step = _group_step(op_lmul)
            pick = 0
            for r in range(step, 32, step):
                group = set(range(r, min(r + step, 32)))
                if not group & used:
                    pick = r
                    used |= group
                    break
            result.append(pick)
        if need_gpr:
            result.append(SAFE_GPRS[0])
        return result

    step = _group_step(lmul)

    # Pick non-overlapping groups for vector registers
    candidates = list(range(0, 32, step))
    # Avoid v0 for vd/vs2 to prevent mask register conflicts
    safe_candidates = [r for r in candidates if r > 0]
    if len(safe_candidates) >= 2:
        result = safe_candidates[:2]
    else:
        result = candidates[:2]

    if need_gpr:
        # Pick a safe GPR (x8-x27) for scalar rs1, consistent with
        # framework get_inst() which uses get_rand_bound(8, 27).
        result.append(SAFE_GPRS[0])  # x5 at minimum; typically x10
    else:
        # Pick a vector register for vs1
        if len(safe_candidates) >= count:
            result = safe_candidates[:count]
        else:
            result = candidates[:count]

    return result


def pick_nonoverlap_regs(exclude: Set[int], lmul: int,
                         variant: str = "x") -> int:
    """Pick a register that doesn't overlap with exclude set, respecting alignment."""
    step = 1
    if variant == "emul2" or lmul == LMUL_M2:
        step = 2
    elif variant == "emul4" or lmul == LMUL_M4:
        step = 4
    elif variant == "emul8" or lmul == LMUL_M8:
        step = 8

    for r in range(step, 32, step):
        # Check no overlap with any excluded register group
        my_group = set(range(r, min(r + step, 32)))
        overlap = False
        for ex in exclude:
            ex_group = set(range(ex, min(ex + step, 32)))
            if my_group & ex_group:
                overlap = True
                break
        if not overlap:
            return r
    return step  # fallback
