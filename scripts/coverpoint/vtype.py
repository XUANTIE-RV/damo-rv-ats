"""vtype/vl modelling: VectorConfig (sew/lmul/vl/frm/vxrm/vxsat/vma/vta) and
VtypeGenerator (legal SEW-LMUL pairs and vl edge values)."""

from dataclasses import dataclass
from typing import Dict, List, Optional, Tuple

from .consts import ALL_LMUL, ALL_SEW, LMUL_M1, LMUL_M8, SEW_E16


# ============================================================================
# VType / CSR Configuration
# ============================================================================

@dataclass
class VectorConfig:
    """Represents a vector unit configuration."""
    sew: int = SEW_E16
    lmul: int = LMUL_M1
    vta: int = 0
    vma: int = 0
    vxrm: int = 0
    vxsat: int = 0  # sticky fixed-point saturation flag precondition (vcsr bit0)
    vl: int = 1
    vstart: int = 0
    frm: int = 0  # Floating-point rounding mode (0=RNE, 1=RTZ, 2=RDN, 3=RUP, 4=RMM)
    fflags: int = 0  # fflags precondition (NV/DZ/OF/UF/NX); sticky, so a non-zero
                     # value is what reaches the "already set" coverage bins

    @property
    def sew_bits(self) -> int:
        return 8 << self.sew

    @property
    def lmul_fraction(self) -> float:
        if self.lmul <= 3:
            return float(1 << self.lmul)
        elif self.lmul == 5:
            return 1.0 / 8
        elif self.lmul == 6:
            return 1.0 / 4
        elif self.lmul == 7:
            return 1.0 / 2
        return 1.0

    def vlmax(self, vlenb: int) -> int:
        vlen = vlenb * 8
        return int(vlen * self.lmul_fraction / self.sew_bits)

    def is_legal(self, vlenb: int) -> bool:
        if self.vlmax(vlenb) < 1:
            return False
        elen = 64
        if self.sew_bits > elen * self.lmul_fraction:
            return False
        return True

    @property
    def vtype_encoding(self) -> int:
        return (self.vma << 7) | (self.vta << 6) | (self.sew << 3) | self.lmul

    @property
    def vcsr_encoding(self) -> int:
        # vcsr carries vxrm in [2:1] and the vxsat precondition in bit 0, the
        # same layout the test framework reads back out of the CSR map.
        return (self.vxrm << 1) | (self.vxsat & 1)

    def to_csr_dict(self) -> Dict[str, str]:
        result = {
            "vtype": hex(self.vtype_encoding),
            "vl": hex(self.vl),
            "vstart": hex(self.vstart),
            "vcsr": hex(self.vcsr_encoding),
        }
        if self.frm > 0:
            # The framework reads the rounding mode from CSR["frm"] as a plain
            # mode number (c_vector_cfg::set_value), not from an fcsr image.
            result["frm"] = hex(self.frm)
        if self.fflags > 0:
            result["fflags"] = hex(self.fflags)
        return result


class VtypeGenerator:
    """Enumerate legal vector configurations."""

    @staticmethod
    def legal_sew_lmul_pairs(vlenb: int, max_lmul: int = LMUL_M8,
                             sew_list: Optional[List[int]] = None) -> List[Tuple[int, int]]:
        """Return all legal (sew, lmul) pairs, optionally limiting max LMUL."""
        if sew_list is None:
            sew_list = ALL_SEW

        # Determine which LMULs to include based on max_lmul
        allowed_lmul = set()
        for lmul in ALL_LMUL:
            if lmul <= 3:
                if lmul <= max_lmul:
                    allowed_lmul.add(lmul)
            else:
                # Fractional LMULs are always allowed
                allowed_lmul.add(lmul)

        pairs = []
        for sew in sew_list:
            for lmul in ALL_LMUL:
                if lmul not in allowed_lmul:
                    continue
                cfg = VectorConfig(sew=sew, lmul=lmul)
                if cfg.is_legal(vlenb):
                    pairs.append((sew, lmul))
        return pairs

    @staticmethod
    def vl_edges(vlmax: int) -> List[int]:
        """Generate vl edge values: 1, vlmax, and a legal middle value."""
        if vlmax <= 1:
            return [1]
        mid = max(2, vlmax // 2)
        return sorted(set([1, vlmax, mid]))
