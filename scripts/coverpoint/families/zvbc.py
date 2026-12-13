"""Carry-less multiply family: COVERPOINTS/Zvbc.csv.

vclmul.[vv,vx] / vclmulh.[vv,vx] sit in the integer encoding space (OPMVV for
.vv, OPMVX for .vx), so this family reuses the integer tables and generators
verbatim - including the funct6 entries, which live in families/vx.py next to
the other OPMVV/OPMVX instructions.

What it cannot reuse is the family default element width.  Zvbc is defined only
for SEW=64 (SPEC/vector-crypto.adoc norm:Zvbc_sew64only) and the test set
treats every other SEW as a Reserved Encoding that must trap, so with the
integer default of SEW=8 the register-scan columns (cp_vd, cp_vs2, cp_vs1,
cp_rs1, cmp_*) would all emit a vtype the instruction rejects: the cases would
trap and COVERPOINTS/Zvbc64_coverage.svh, which samples only at vsew == 3,
would see nothing.

Zvbc32e shares the same encodings but the opposite legal SEW set
(SPEC/zvbc32e.adoc states the Reserved Encodings as a joint rule over both),
so a matrix for it needs its own family default rather than this one.
"""

from ..consts import SEW_E64
from .base import ASM_COUNT_NOTE, Family
from .vx import TABLES, VxCoverpointGenerators

# Zvbc.csv marks no std_vec column and no cp_custom variant, so the execution
# counter is the only column that produces no stimulus.
COLUMN_NOTES = [
    ASM_COUNT_NOTE,
]

FAMILY = Family(
    name="zvbc",
    csv_names=["Zvbc.csv"],
    tables=TABLES,
    generator_class=VxCoverpointGenerators,
    default_sew=SEW_E64,
    column_notes=COLUMN_NOTES,
    # Both matrix Types (VVV, VVX) carry a vs1/rs1 source, so they are
    # classified by coverpoint.consts and nothing is source-less here.
    no_source_types=set(),
)
