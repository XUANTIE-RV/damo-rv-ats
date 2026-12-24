"""Instruction-family registry.

A family is selected by the coverpoint matrix it serves, so the lookup key is
the CSV file name: several matrices can share one family (the integer vector
matrix and the basic bit-manipulation matrix share one encoding space), and one
matrix can be consumed by several test-set directories.
"""

import os
from typing import Dict, List, Optional

from . import vf, vls, vx, zvbc, zvk
from .base import (
    ASM_COUNT_NOTE, STD_VEC_NOTE, ColumnNote, Family, FamilyTables, GAP,
    INCIDENTAL,
)

FAMILIES: List[Family] = [vx.FAMILY, vf.FAMILY, vls.FAMILY,
                          zvbc.FAMILY, zvk.FAMILY]

BY_NAME: Dict[str, Family] = {fam.name: fam for fam in FAMILIES}

BY_CSV: Dict[str, Family] = {}
for _fam in FAMILIES:
    for _csv in _fam.csv_names:
        if _csv in BY_CSV:
            raise ValueError(f"{_csv} is claimed by two families: "
                             f"{BY_CSV[_csv].name} and {_fam.name}")
        BY_CSV[_csv] = _fam


def family_for_csv(csv_path: str) -> Optional[Family]:
    """Return the family serving ``csv_path``, or None when unregistered."""
    return BY_CSV.get(os.path.basename(csv_path))


def family_by_name(name: str) -> Optional[Family]:
    """Return the family registered under ``name``, or None."""
    return BY_NAME.get(name)


def known_csv_names() -> List[str]:
    """Every matrix file name that has a family registered for it."""
    return sorted(BY_CSV)


__all__ = [
    "ASM_COUNT_NOTE", "STD_VEC_NOTE", "ColumnNote", "Family", "FamilyTables",
    "GAP", "INCIDENTAL", "FAMILIES", "BY_NAME", "BY_CSV", "family_for_csv",
    "family_by_name", "known_csv_names",
]
