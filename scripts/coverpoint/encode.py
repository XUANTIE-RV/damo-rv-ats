"""Instruction encoding: funct3 resolution and the 32-bit vector encoder.
The per-family encoding tables are injected as a FamilyTables instance, so a
family never sees another family's funct6/fixed-field entries."""

from typing import TYPE_CHECKING, Optional

from .consts import (
    FP_SCALAR_DST_TYPES, FP_SCALAR_SRC_TYPES, FUNCT6_W_OFFSET_BASES,
    IMM_SRC_TYPES, OPCODE_VECTOR, OPFVF, OPFVV, OPIVI, OPIVV, OPIVX, OPMVV,
    OPMVX, SCALAR_DST_TYPES, SCALAR_SRC_TYPES, VFVM_TYPE, WIDE_VS2_SUFFIXES,
)

if TYPE_CHECKING:
    from .families.base import FamilyTables


def _resolve_funct3(base_name: str, suffix: str,
                    tables: "FamilyTables") -> int:
    """Determine funct3 encoding from instruction base name and suffix.

    The funct3 field depends on BOTH the instruction family (base name)
    and the operand format (suffix), not just the suffix alone.
    For example, vadd.vv uses OPIVV(0) but vmul.vv uses OPMVV(2)."""

    # Whole register move: vmv1r.v / vmv2r.v / vmv4r.v / vmv8r.v use OPIVI
    if base_name in ("vmv1r", "vmv2r", "vmv4r", "vmv8r"):
        return OPIVI

    if base_name in tables.opfvv_bases:
        # Floating-point instructions. A scalar-FP source operand uses OPFVF:
        # the ".vf"/".wf" forms plus the bare ".f" tail of vfmv.v.f / vfmv.s.f.
        if suffix in ("vf", "wf", "sf", "f"):
            return OPFVF
        return OPFVV

    if base_name in tables.opmvv_bases:
        # Integer instructions that use the M-type encoding
        if suffix in ("vx", "wx", "sx", "x"):
            return OPMVX
        return OPMVV

    # Default: integer arithmetic / logical / shift / compare instructions
    _DEFAULT_SUFFIX_MAP = {
        "vv": OPIVV, "vx": OPIVX, "vi": OPIVI,
        "vs": OPIVV,
        "mm": OPMVV,
        "m": OPMVV,
        "v": OPIVV,
        "wv": OPIVV, "wx": OPIVX, "wi": OPIVI,
        "x": OPIVX,  # bare suffix from two-dot names like vmv.v.x
        "i": OPIVI,  # bare suffix from two-dot names like vmv.v.i
        "s": OPMVV,  # bare suffix from two-dot names like vmv.x.s
        "f": OPFVF,  # bare suffix from two-dot FP names like vfmv.v.f
        "vf": OPFVF, "wf": OPFVF,
    }
    return _DEFAULT_SUFFIX_MAP.get(suffix, OPIVV)


# ============================================================================
# Instruction Encoder
# ============================================================================

class InstructionEncoder:
    """Encode RISC-V vector instructions."""

    def __init__(self, inst_name: str, tables: "FamilyTables"):
        self.full_name = inst_name
        # Parse base_name and suffix.
        # For two-part names like "vadd.vv": base_name="vadd", suffix="vv"
        # For multi-dot FP names like "vfcvt.xu.f.v": base_name="vfcvt.xu.f", suffix="v"
        # For multi-dot FP move like "vfmv.v.f": base_name="vfmv.v", suffix="f"
        parts = inst_name.rsplit(".", 1)
        self.base_name = parts[0]
        self.suffix = parts[1] if len(parts) > 1 else "v"
        self.tables = tables
        self.funct6 = self._lookup_funct6()
        # .w variants of certain widening/narrowing instructions use funct6 + 4
        if self.suffix in WIDE_VS2_SUFFIXES and self._get_root_base() in FUNCT6_W_OFFSET_BASES:
            self.funct6 += 4
        self.funct3 = self._lookup_funct3()
        self.fixed_rs1 = self.tables.fixed_rs1.get(inst_name)
        self.fixed_vs2 = self.tables.fixed_vs2.get(inst_name)
        self.vm_must_be_zero = inst_name in self.tables.vm_fixed_zero

    def _get_root_base(self) -> str:
        """Extract the root instruction family name (first dot-separated part).
        e.g. 'vfcvt.xu.f' -> 'vfcvt', 'vfmv.v' -> 'vfmv', 'vadd' -> 'vadd'."""
        return self.base_name.split(".")[0]

    def _lookup_funct6(self) -> int:
        # Full-name override takes precedence over the base name. This lets a
        # dotted instruction reuse a base entry with a different funct6
        # (e.g. vcpop.v=0x12 while the vcpop.m base entry "vcpop"=0x10).
        if self.full_name in self.tables.funct6:
            return self.tables.funct6[self.full_name]
        # Try direct lookup of full base_name first (handles multi-dot names
        # like "vfmv.v", "vfmv.f", "vfmv.s")
        if self.base_name in self.tables.funct6:
            return self.tables.funct6[self.base_name]
        # Try the root base name (first part before any dots)
        root = self._get_root_base()
        if root in self.tables.funct6:
            return self.tables.funct6[root]
        # Handle compound names like vmv1r, vmv2r etc.
        for prefix in sorted(self.tables.funct6.keys(), key=len, reverse=True):
            if self.base_name.startswith(prefix):
                return self.tables.funct6[prefix]
        raise ValueError(f"Unknown instruction base: {self.base_name} (full: {self.full_name})")

    def _lookup_funct3(self) -> int:
        suffix = self.suffix
        # Handle compound suffixes like "vvm", "vxm", "vim", "vfm" -> strip trailing 'm'
        if suffix in ("vvm", "vxm", "vim", "vfm"):
            suffix = suffix[:2]
        # vmv.v.* instructions (vmv.v.v / vmv.v.x / vmv.v.i) use default
        # OPIVV/OPIVX/OPIVI encoding, NOT OPMVV/OPMVX.
        # Must intercept before root_base "vmv" matches _OPMVV_BASES.
        if self.base_name == "vmv.v":
            _VMV_V_SUFFIX_MAP = {"v": OPIVV, "x": OPIVX, "i": OPIVI}
            return _VMV_V_SUFFIX_MAP.get(suffix, OPIVV)
        # Use root base name for funct3 resolution so that multi-dot FP names
        # like "vfcvt.xu.f" correctly match _OPFVV_BASES via root "vfcvt"
        root_base = self._get_root_base()
        return _resolve_funct3(root_base, suffix, self.tables)

    def encode(self, vd: int, vs2: int, rs1: int, vm: int,
               funct6: Optional[int] = None) -> int:
        if funct6 is None:
            funct6 = self.funct6
        if self.fixed_rs1 is not None:
            rs1 = self.fixed_rs1
        if self.fixed_vs2 is not None:
            vs2 = self.fixed_vs2
        if self.vm_must_be_zero:
            vm = 0
        inst = (funct6 << 26) | (vm << 25) | (vs2 << 20) | \
               (rs1 << 15) | (self.funct3 << 12) | (vd << 7) | OPCODE_VECTOR
        return inst

    def desc_string(self, vd: int, vs2: int, rs1: int, vm: int,
                    inst_type: str, funct6: Optional[int] = None) -> str:
        """Generate DESC string matching framework format.

        The framework builds DESC by walking the test case's own
        vop_inst_fields and printing "<field name>=<those bits of the
        instruction word>", so the string is taken apart out of the encoded
        word here as well and the two can never disagree.  Instructions whose
        field list differs from the canonical one register it explicitly in
        FamilyTables.desc_fields.
        """
        inst = self.encode(vd, vs2, rs1, vm, funct6=funct6)
        fields = self.tables.desc_fields.get(self.full_name)
        if fields is None:
            fields = self._canonical_fields(inst_type)
        return "".join(
            f"{name}={(inst >> lsb) & ((1 << (msb - lsb + 1)) - 1)},"
            for name, msb, lsb in fields)

    @staticmethod
    def _canonical_fields(inst_type: str):
        """The funct6/vm/vs2/<src>/funct3/<dst>/opcode layout most vector
        instructions declare, with <src>/<dst> named after the operand class."""
        if inst_type in IMM_SRC_TYPES:
            src_field = "imm"
        elif (inst_type in SCALAR_SRC_TYPES or
                inst_type in FP_SCALAR_SRC_TYPES or inst_type in VFVM_TYPE):
            src_field = "rs1"
        elif inst_type in SCALAR_DST_TYPES and inst_type == "XV":
            src_field = "vs1"
        else:
            src_field = "vs1"

        # For scalar destination types, use rd instead of vd
        dst_field = ("rd" if (inst_type in SCALAR_DST_TYPES or
                              inst_type in FP_SCALAR_DST_TYPES) else "vd")

        return [("funct6", 31, 26), ("vm", 25, 25), ("vs2", 24, 20),
                (src_field, 19, 15), ("funct3", 14, 12), (dst_field, 11, 7),
                ("opcode", 6, 0)]
