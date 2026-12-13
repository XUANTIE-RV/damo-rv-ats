"""Edge/boundary value tables aligned with the coverpoint bin definitions in
COVERPOINTS/*_coverage.svh (integer, floating-point, immediate and mask edges)."""

import random
from typing import Dict, List


# ============================================================================
# Edge Value Generators (strictly aligned with SVH definitions)
# ============================================================================

class EdgeValues:
    """Generate edge/boundary values matching SVH coverpoint bins."""

    @staticmethod
    def vs_edges(sew_bits: int) -> Dict[str, int]:
        """Generate 12 vector element edge values for a given SEW in bits.
        Matches cp_vs2_edges / cp_vs1_edges bins in Vx*_coverage.svh."""
        mask = (1 << sew_bits) - 1
        return {
            "zero": 0,
            "one": 1,
            "two": 2,
            "min": 1 << (sew_bits - 1),
            "minp1": (1 << (sew_bits - 1)) + 1,
            "max": (1 << (sew_bits - 1)) - 1,
            "maxm1": (1 << (sew_bits - 1)) - 2,
            "ones": mask,
            "onesm1": mask - 1,
            "walkodd": EdgeValues._walk_odd(sew_bits),
            "walkeven": EdgeValues._walk_even(sew_bits),
            "random": random.randint(0, mask),
        }

    @staticmethod
    def rs1_edges_64() -> Dict[str, int]:
        """Generate 18 GPR edge values for XLEN=64.
        Matches cp_rs1_edges bins in Vx*_coverage.svh (XLEN64 branch)."""
        return {
            "zero": 0,
            "one": 1,
            "two": 2,
            "min": 1 << 63,
            "minp1": (1 << 63) + 1,
            "Wmax": 0x00000000FFFFFFFF,
            "Wmaxm1": 0x00000000FFFFFFFE,
            "Wmaxp1": 0x0000000100000000,
            "Wmaxp2": 0x0000000100000001,
            "W80": 0x0000000080000000,
            "W7F": 0x000000007FFFFFFF,
            "max": (1 << 63) - 1,
            "maxm1": (1 << 63) - 2,
            "ones": (1 << 64) - 1,
            "onesm1": (1 << 64) - 2,
            "walkodd": 0xAAAAAAAAAAAAAAAA,
            "walkeven": 0x5555555555555555,
            "random": random.randint(0, (1 << 64) - 1),
        }

    @staticmethod
    def rs1_edges_32() -> Dict[str, int]:
        """Generate 12 GPR edge values for XLEN=32.
        Matches cp_rs1_edges bins in Vx*_coverage.svh (XLEN32 branch)."""
        return {
            "zero": 0,
            "one": 1,
            "two": 2,
            "min": 1 << 31,
            "minp1": (1 << 31) + 1,
            "max": (1 << 31) - 1,
            "maxm1": (1 << 31) - 2,
            "ones": (1 << 32) - 1,
            "onesm1": (1 << 32) - 2,
            "walkodd": 0xAAAAAAAA,
            "walkeven": 0x55555555,
            "random": random.randint(0, (1 << 32) - 1),
        }

    @staticmethod
    def imm_edges_signed() -> Dict[str, int]:
        """Generate 9 signed immediate edge values.
        Matches cp_imm_edges_5bit bins: 0,1,2,14,15,-16,-15,-2,-1."""
        return {
            "b_0": 0, "b_1": 1, "b_2": 2,
            "b_14": 14, "b_15": 15,
            "b_n16": -16, "b_n15": -15, "b_n2": -2, "b_n1": -1,
        }

    @staticmethod
    def imm_edges_unsigned() -> Dict[str, int]:
        """Generate 7 unsigned immediate edge values (u variant).
        Matches bins: 0,1,2,15,16,30,31."""
        return {
            "b_0": 0, "b_1": 1, "b_2": 2,
            "b_15": 15, "b_16": 16, "b_30": 30, "b_31": 31,
        }

    @staticmethod
    def imm_all_signed() -> List[int]:
        """All 32 signed 5-bit immediate values: -16 to +15.
        For cp_imm_5bit coverage."""
        return list(range(-16, 16))

    @staticmethod
    def imm_all_unsigned() -> List[int]:
        """All 32 unsigned 5-bit immediate values: 0 to 31.
        For cp_imm_5bit (u variant) coverage."""
        return list(range(0, 32))

    @staticmethod
    def imm_all_unsigned_6bit() -> List[int]:
        """All 64 unsigned 6-bit immediate values: 0 to 63.
        For cp_uimm (6bit_v variant) coverage, e.g. vror.vi."""
        return list(range(0, 64))

    @staticmethod
    def imm_edges_unsigned_6bit() -> Dict[str, int]:
        """6-bit unsigned immediate edge values (6bit_u variant).
        Covers the zero/small values, the 5-bit boundary (31/32) and the
        6-bit extremes (62/63)."""
        return {
            "b_0": 0, "b_1": 1, "b_2": 2,
            "b_31": 31, "b_32": 32,
            "b_62": 62, "b_63": 63,
        }

    @staticmethod
    def mask_edges(vlenb: int, vlmax: int) -> Dict[str, List[int]]:
        """Generate 5 mask edge patterns (byte arrays of length vlenb).
        Patterns are constructed based on VLMAX (not VLEN), matching
        cp_masking_edges bins in Vx*_coverage.svh."""
        return {
            "zero": [0x00] * vlenb,
            "ones": EdgeValues._mask_n_ones(vlenb, vlmax),
            "vlmaxm1ones": EdgeValues._mask_n_ones(vlenb, vlmax - 1),
            "vlmaxd2p1ones": EdgeValues._mask_n_ones(vlenb, vlmax // 2 + 1),
            "random": [random.randint(0, 0xFF) for _ in range(vlenb)],
        }

    @staticmethod
    def _walk_odd(sew: int) -> int:
        pattern = 0
        for i in range(sew):
            if i % 2 == 1:
                pattern |= (1 << i)
        return pattern

    @staticmethod
    def _walk_even(sew: int) -> int:
        pattern = 0
        for i in range(sew):
            if i % 2 == 0:
                pattern |= (1 << i)
        return pattern

    @staticmethod
    def _mask_n_ones(vlenb: int, num_ones: int) -> List[int]:
        """Create a vlenb-byte mask with the first num_ones bits set to 1."""
        result = [0x00] * vlenb
        for i in range(min(num_ones, vlenb * 8)):
            byte_idx = i // 8
            bit_idx = i % 8
            result[byte_idx] |= (1 << bit_idx)
        return result

    @staticmethod
    def fp_edges(sew_bits: int) -> Dict[str, int]:
        """Generate IEEE 754 floating-point edge values as bit patterns.
        Covers key special values for fp16/fp32/fp64.
        Values are returned as unsigned integer bit patterns."""
        if sew_bits == 16:
            return EdgeValues._fp16_edges()
        elif sew_bits == 32:
            return EdgeValues._fp32_edges()
        elif sew_bits == 64:
            return EdgeValues._fp64_edges()
        return EdgeValues.vs_edges(sew_bits)

    @staticmethod
    def fs1_edges(sew_bits: int) -> Dict[str, int]:
        """Generate FPR scalar edge values (same IEEE 754 special values).
        Used for cp_fs1_edges coverpoint."""
        return EdgeValues.fp_edges(sew_bits)

    @staticmethod
    def bf16_edges() -> Dict[str, int]:
        """BF16 (bfloat16) edge values, one per bin of the *_bf16_sew16
        coverpoints in COVERPOINTS/Zvfbfmin_coverage.svh and
        COVERPOINTS/Zvfbfwma_coverage.svh.

        BF16 keeps the FP32 exponent field (8 bits) and narrows the significand
        to 8 bits, so its patterns are *not* the binary16 ones: 0x3F80 is +1.0
        here while the same pattern is a subnormal in binary16.  Keys shared
        with fp_edges() carry the same meaning, so the flag-operand tables can
        index either format without a special case."""
        return {
            "pos_zero": 0x0000,
            "neg_zero": 0x8000,
            "pos_one": 0x3F80,
            "neg_one": 0xBF80,
            "pos_min_normal": 0x0080,
            "pos_max": 0x7F7F,
            "neg_max": 0xFF7F,
            "pos_inf": 0x7F80,
            "neg_inf": 0xFF80,
            "pos_half": 0x3F00,
            "pos_1p5": 0x3FC0,
            "neg_two": 0xC000,
            "pi": 0x4049,
            "two_to_emax": 0x7F00,
            "one_pulp": 0x3F81,
            "pos_max_subnormal": 0x007F,
            "neg_subnorm_leading_one": 0x8040,
            "pos_min_subnormal": 0x0001,
            "qnan": 0x7FC0,
            "neg_noncanonical_qnan": 0xFFFF,
            "snan": 0x7F81,
            "random": random.randint(0, 0xFFFF),
        }

    @staticmethod
    def _fp16_edges() -> Dict[str, int]:
        """IEEE 754 half-precision (binary16) edge values."""
        return {
            "pos_zero": 0x0000,
            "neg_zero": 0x8000,
            "pos_one": 0x3C00,
            "neg_one": 0xBC00,
            "pos_inf": 0x7C00,
            "neg_inf": 0xFC00,
            "pos_max": 0x7BFF,
            "neg_max": 0xFBFF,
            "pos_min_normal": 0x0400,
            "pos_min_subnormal": 0x0001,
            "qnan": 0x7E00,
            "snan": 0x7C01,
            "random": random.randint(0, 0xFFFF),
        }

    @staticmethod
    def _fp32_edges() -> Dict[str, int]:
        """IEEE 754 single-precision (binary32) edge values."""
        return {
            "pos_zero": 0x00000000,
            "neg_zero": 0x80000000,
            "pos_one": 0x3F800000,
            "neg_one": 0xBF800000,
            "pos_inf": 0x7F800000,
            "neg_inf": 0xFF800000,
            "pos_max": 0x7F7FFFFF,
            "neg_max": 0xFF7FFFFF,
            "pos_min_normal": 0x00800000,
            "pos_min_subnormal": 0x00000001,
            "qnan": 0x7FC00000,
            "snan": 0x7F800001,
            "random": random.randint(0, 0xFFFFFFFF),
        }

    @staticmethod
    def _fp64_edges() -> Dict[str, int]:
        """IEEE 754 double-precision (binary64) edge values."""
        return {
            "pos_zero": 0x0000000000000000,
            "neg_zero": 0x8000000000000000,
            "pos_one": 0x3FF0000000000000,
            "neg_one": 0xBFF0000000000000,
            "pos_inf": 0x7FF0000000000000,
            "neg_inf": 0xFFF0000000000000,
            "pos_max": 0x7FEFFFFFFFFFFFFF,
            "neg_max": 0xFFEFFFFFFFFFFFFF,
            "pos_min_normal": 0x0010000000000000,
            "pos_min_subnormal": 0x0000000000000001,
            "qnan": 0x7FF8000000000000,
            "snan": 0x7FF0000000000001,
            "random": random.randint(0, (1 << 64) - 1),
        }


def fp_edge_table(variant: str, bits: int) -> Dict[str, int]:
    """Floating-point edge values selected by a matrix cell marker.

    ``variant`` is the marker the COVERPOINTS/*.csv cell carries.  A marker
    naming bf16 selects the BF16 patterns (Zvfbfmin / Zvfbfwma), whose 16-bit
    values differ from binary16; every other marker takes the IEEE format of
    the operand width.
    """
    if "bf16" in variant and bits == 16:
        return EdgeValues.bf16_edges()
    return EdgeValues.fp_edges(bits)
