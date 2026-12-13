"""Coverpoint matrix (COVERPOINTS/*.csv) parsing: one InstructionSpec per
instruction row, with the coverpoint columns and their variant markers."""

import csv
import re
from dataclasses import dataclass
from typing import Dict, Iterable, List

from .consts import ALL_SEW


# ============================================================================
# CSV Parser
# ============================================================================

# Descriptor columns that carry no coverpoint.  VECTOR and ExtraExtensions
# belong to the matrices that state the legal element widths inside the
# coverpoint variant markers instead of dedicating an EFFEW* column to each of
# them (the vector cryptography matrices).
BASE_COLUMNS = {"Instruction", "Type", "RV32", "RV64",
                "EFFEW8", "EFFEW16", "EFFEW32", "EFFEW64",
                "VECTOR", "ExtraExtensions"}

# Element-width marker carried by every variant string of those matrices
# ("SEWS_32", "egs4_SEWS_32", "egs8_SEWS_32", ...).
_SEWS_RE = re.compile(r"SEWS_(8|16|32|64)")
_SEW_INDEX = {"8": 0, "16": 1, "32": 2, "64": 3}


def _strip_sews(variant: str) -> str:
    """Drop the element-width marker, leaving the operand-shape marker."""
    return _SEWS_RE.sub("", variant)


def _sew_from_markers(values: Iterable[str]) -> List[int]:
    """Collect the SEW indices a row's variant markers ask for."""
    found = set()
    for value in values:
        for match in _SEWS_RE.finditer(value or ""):
            found.add(_SEW_INDEX[match.group(1)])
    return sorted(found)


# ============================================================================
# Instruction Specification
# ============================================================================

@dataclass
class InstructionSpec:
    """Parsed specification for one instruction from CSV."""
    name: str
    inst_type: str
    supported_sew: List[int]  # list of SEW indices (0-3)
    coverpoints: Dict[str, str]  # column_name -> value (x, emul2, nv0, etc.)

    def has_coverpoint(self, cp_name: str) -> bool:
        val = self.coverpoints.get(cp_name, "").strip()
        return val != ""

    def get_cp_variant(self, cp_name: str) -> str:
        """Return the variant string for a coverpoint (x, emul2, nv0, etc.)."""
        return self.coverpoints.get(cp_name, "").strip()

    def is_nomask(self) -> bool:
        """True if the instruction cannot be masked (vm must be 1).

        Signaled in the CSV by a 'nomask' variant on any coverpoint column
        (e.g. cr_vtype_agnostic=nomask / cr_vl_lmul=nomask for vmv.v.v,
        vmv1r.v, vfmv.v.f, vmv.x.s). For such instructions every generated
        case is forced to vm=1 so the encoding stays legal (vm=0 would decode
        as a different instruction, e.g. vmv.v.v -> vmerge.vvm)."""
        return any(v.strip().lower() == "nomask"
                   for v in self.coverpoints.values())


def _merge_rows(existing: "InstructionSpec",
                extra: "InstructionSpec") -> "InstructionSpec":
    """Fold a second row of the same instruction into the first one.

    A matrix lists one row per legal element width when the instruction is
    defined for several of them (COVERPOINTS/Zvknhb.csv carries a SEW=32 and a
    SEW=64 row for each vsha2 instruction).  One .data file is replayed by one
    ELF, so the rows are merged into a single spec whose ``supported_sew`` is
    the union; the generators already iterate over every supported SEW.

    Only the element width may differ between the rows: two markers whose shape
    differs once the SEWS_* suffix is dropped are a matrix error, not something
    to paper over by keeping whichever row came first.
    """
    if existing.inst_type != extra.inst_type:
        raise ValueError(
            f"{extra.name}: two rows of the same instruction declare Type "
            f"'{existing.inst_type}' and '{extra.inst_type}'")
    supported_sew = sorted(set(existing.supported_sew) |
                           set(extra.supported_sew))
    coverpoints = dict(existing.coverpoints)
    for column, value in extra.coverpoints.items():
        current = coverpoints.get(column, "")
        if not current:
            coverpoints[column] = value
        elif current != value and _strip_sews(current) != _strip_sews(value):
            raise ValueError(
                f"{extra.name}: column {column} is marked '{current}' on one "
                f"row and '{value}' on another; rows of the same instruction "
                f"may only differ in their SEWS_* element-width marker")
    return InstructionSpec(name=existing.name, inst_type=existing.inst_type,
                           supported_sew=supported_sew,
                           coverpoints=coverpoints)


def parse_csv(csv_path: str) -> Dict[str, InstructionSpec]:
    """Parse a coverpoint matrix and return dict of instruction specs.

    Dynamically reads column headers from the CSV file, so it works with every
    column layout: the integer / floating-point / load-store matrices and the
    vector cryptography ones."""
    instructions = {}
    with open(csv_path, "r") as f:
        reader = csv.DictReader(f)
        # Determine coverpoint columns dynamically from CSV header
        all_columns = reader.fieldnames or []
        cp_columns = [col for col in all_columns if col not in BASE_COLUMNS]

        for row in reader:
            name = row["Instruction"].strip()
            if not name:
                continue
            inst_type = row["Type"].strip()

            # Determine supported SEW from EFFEW columns
            supported_sew = []
            for sew_idx, col in enumerate(["EFFEW8", "EFFEW16", "EFFEW32", "EFFEW64"]):
                if row.get(col, "").strip():
                    supported_sew.append(sew_idx)

            # Collect all coverpoint columns dynamically
            coverpoints = {}
            for col in cp_columns:
                coverpoints[col] = row.get(col, "").strip()

            if not supported_sew:
                # Matrices with no EFFEW* column carry the legal widths in the
                # variant markers themselves ("egs4_SEWS_32").
                supported_sew = _sew_from_markers(coverpoints.values())
            if not supported_sew:
                supported_sew = ALL_SEW[:]

            spec = InstructionSpec(
                name=name, inst_type=inst_type,
                supported_sew=supported_sew, coverpoints=coverpoints,
            )
            if name in instructions:
                spec = _merge_rows(instructions[name], spec)
            instructions[name] = spec
    return instructions
