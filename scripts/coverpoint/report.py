"""Alignment report: coverpoint matrix <-> generators <-> test set.

Four reconciliations, printed in this order:

1. columns - every coverpoint column marked in the matrix is either served by a
   generator (with the number of cases it produced, broken down per cell
   variant), registered by the family as *incidental*, or registered as a known
   *gap*.  Anything else is an unregistered gap and fails the report, so a
   column added to the matrix cannot be silently ignored.
2. operand types - every value of the matrix ``Type`` column must be known to
   the operand-type classes in :mod:`coverpoint.consts`, or be registered by
   the family as a source-less (unary) form.  An unknown Type gets no source
   DATA key at all, which starves the replayed case without any error.
3. rows - matrix rows against the ``*.cpp`` of a test-set directory and the
   ``*.cpp.data`` present on disk, as two-way set differences.
4. totals - instructions, cases and the size of the TODO list.

The case counts are measured, not declared: the report runs the generators and
attributes what they emit back to the column that asked for it.
"""

import os
import sys
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from .consts import (
    FP_SCALAR_DST_TYPES, FP_SCALAR_SRC_TYPES, IMM_SRC_TYPES,
    SCALAR_DST_TYPES, SCALAR_SRC_TYPES, VECTOR_SRC1_TYPES, VFVM_TYPE,
)
from .families.base import GAP, INCIDENTAL, Family
from .generator import CsvDrivenGenerator
from .spec import InstructionSpec

# Column-name shapes that carry coverpoints.  Descriptor columns of some
# matrices (e.g. Class/Enc) are not coverpoints and are skipped.
_STATUS_ORDER = {"generating": 0, INCIDENTAL: 1, GAP: 2, "unregistered": 3}

# Every operand class the DATA emitter knows about.
_CLASSIFIED_TYPES = (SCALAR_SRC_TYPES | FP_SCALAR_SRC_TYPES |
                     VECTOR_SRC1_TYPES | IMM_SRC_TYPES |
                     SCALAR_DST_TYPES | FP_SCALAR_DST_TYPES | VFVM_TYPE)

UNCLASSIFIED = "UNCLASSIFIED"
NO_SOURCE = "no-source"
CLASSIFIED = "classified"


def _is_coverpoint_column(column: str) -> bool:
    return (column.startswith(("cp_", "cmp_", "cr_")) or
            column == "std_vec")


@dataclass
class ColumnStat:
    """Measured coverage of one (column, cell variant) pair."""

    column: str
    variant: str
    rows: int = 0
    cases: int = 0
    instructions: List[str] = field(default_factory=list)
    status: str = ""
    reason: str = ""


def collect_column_stats(family: Family,
                         instructions: Dict[str, InstructionSpec],
                         vlenb: int,
                         default_sew: int) -> List[ColumnStat]:
    """Run the generators over every instruction and attribute case counts."""
    generator = CsvDrivenGenerator(vlenb=vlenb, default_sew=default_sew,
                                   family=family)
    stats: Dict[Tuple[str, str], ColumnStat] = {}
    for name in sorted(instructions):
        spec = instructions[name]
        per_column: Dict[str, int] = {}
        generator.generate_for_instruction(spec, stats_out=per_column)
        for column, variant in spec.coverpoints.items():
            if not variant or not _is_coverpoint_column(column):
                continue
            key = (column, variant)
            stat = stats.setdefault(
                key, ColumnStat(column=column, variant=variant))
            stat.rows += 1
            stat.cases += per_column.get(column, 0)
            stat.instructions.append(name)

    ordered = sorted(stats.values(),
                     key=lambda s: (s.column, s.variant))
    for stat in ordered:
        note = family.note_for(stat.column, stat.variant)
        if stat.cases > 0:
            stat.status = "generating"
            stat.reason = ""
        elif note is not None:
            stat.status = note.kind
            stat.reason = note.reason
        else:
            stat.status = "unregistered"
            stat.reason = ("marked in the matrix but no generator produced a "
                           "case and the family does not register it")
    return ordered


def _print_columns(stats: List[ColumnStat], out) -> int:
    """Print the column table; return the number of unregistered entries."""
    print("-- coverpoint columns " + "-" * 58, file=out)
    print(f"  {'status':13s} {'column':34s} {'variant':22s} "
          f"{'rows':>5s} {'cases':>8s}", file=out)
    unregistered = 0
    for stat in sorted(stats,
                       key=lambda s: (_STATUS_ORDER.get(s.status, 9),
                                      s.column, s.variant)):
        if stat.status == "unregistered":
            unregistered += 1
        print(f"  {stat.status:13s} {stat.column:34s} {stat.variant:22s} "
              f"{stat.rows:5d} {stat.cases:8d}", file=out)
    return unregistered


def _print_reasons(stats: List[ColumnStat], out) -> None:
    """Print one line per registered gap / incidental column (deduplicated)."""
    seen = set()
    for kind in (GAP, INCIDENTAL, "unregistered"):
        rows = [s for s in stats if s.status == kind]
        if not rows:
            continue
        print(f"-- {kind} columns " + "-" * (63 - len(kind)), file=out)
        for stat in rows:
            if stat.column in seen:
                continue
            seen.add(stat.column)
            variants = sorted({s.variant for s in rows
                               if s.column == stat.column})
            rows_n = sum(s.rows for s in rows if s.column == stat.column)
            shown = ", ".join(variants[:6])
            if len(variants) > 6:
                shown += f", ... ({len(variants)} variants)"
            print(f"  {stat.column} [{shown}] - {rows_n} row(s)", file=out)
            print(f"      {stat.reason}", file=out)


def _emitted_keys(inst_type: str) -> str:
    """The DATA keys the emitter produces for a matrix Type value."""
    if inst_type in SCALAR_SRC_TYPES or inst_type in FP_SCALAR_SRC_TYPES:
        src = "rs1"
    elif inst_type in VECTOR_SRC1_TYPES:
        src = "vs1"
    elif inst_type in IMM_SRC_TYPES:
        src = "imm(encoded)"
    else:
        src = "-"
    dst = "rd" if (inst_type in SCALAR_DST_TYPES or
                   inst_type in FP_SCALAR_DST_TYPES) else "vd"
    return f"{src} vs2 -> {dst}"


def audit_operand_types(family: Family,
                        instructions: Dict[str, InstructionSpec]
                        ) -> List[Tuple[str, str, List[str]]]:
    """Group the matrix rows by Type value and classify each group.

    Returns (status, type, instructions) triples ordered with the problems
    first.
    """
    groups: Dict[str, List[str]] = {}
    for spec in instructions.values():
        groups.setdefault(spec.inst_type, []).append(spec.name)

    rows = []
    for inst_type in sorted(groups):
        names = sorted(groups[inst_type])
        if inst_type in _CLASSIFIED_TYPES:
            status = CLASSIFIED
        elif inst_type in family.no_source_types:
            status = NO_SOURCE
        else:
            status = UNCLASSIFIED
        rows.append((status, inst_type, names))
    order = {UNCLASSIFIED: 0, NO_SOURCE: 1, CLASSIFIED: 2}
    return sorted(rows, key=lambda r: (order[r[0]], r[1]))


def _print_operand_types(family: Family,
                         instructions: Dict[str, InstructionSpec],
                         out) -> int:
    """Print the operand-type audit; return the unclassified Type count."""
    print("-- operand types " + "-" * 62, file=out)
    print(f"  {'status':13s} {'Type':16s} {'rows':>5s}  "
          f"{'DATA keys':18s} instructions", file=out)
    unclassified = 0
    for status, inst_type, names in audit_operand_types(family, instructions):
        if status == UNCLASSIFIED:
            unclassified += 1
        shown = ", ".join(names[:3])
        if len(names) > 3:
            shown += f", ... ({len(names)})"
        print(f"  {status:13s} {inst_type:16s} {len(names):5d}  "
              f"{_emitted_keys(inst_type):18s} {shown}", file=out)
    return unclassified


def _set_dir_facts(set_dir: str) -> Tuple[set, set]:
    cpp, data = set(), set()
    for entry in sorted(os.listdir(set_dir)):
        if entry.endswith(".cpp"):
            cpp.add(entry[:-4])
        elif entry.endswith(".cpp.data"):
            data.add(entry[:-9])
    return cpp, data


def _print_rows(instructions: Dict[str, InstructionSpec], set_dir: Optional[str],
                out) -> int:
    """Print the row reconciliation; return the number of problems found."""
    print("-- rows " + "-" * 71, file=out)
    names = set(instructions)
    print(f"  matrix rows                 : {len(names)}", file=out)
    if not set_dir:
        print("  (no --set-dir given: skipping the test-set reconciliation)",
              file=out)
        return 0
    cpp, data = _set_dir_facts(set_dir)
    problems = 0
    print(f"  {set_dir}/*.cpp".ljust(30) + f": {len(cpp)}", file=out)
    print(f"  {set_dir}/*.cpp.data".ljust(30) + f": {len(data)}", file=out)
    for label, items in [
            ("matrix rows without .cpp", sorted(names - cpp)),
            (".cpp without matrix row", sorted(cpp - names)),
            (".cpp without .data", sorted(cpp - data)),
            (".data without .cpp", sorted(data - cpp))]:
        print(f"  {label:28s}: {len(items)}", file=out)
        if label != ".cpp without .data":
            # a missing .data is what `make data` fixes, not a matrix mismatch
            problems += len(items)
        for item in items[:12]:
            print(f"      {item}", file=out)
        if len(items) > 12:
            print(f"      ... ({len(items) - 12} more)", file=out)
    return problems


def report(family: Family, csv_path: str,
           instructions: Dict[str, InstructionSpec], vlenb: int,
           default_sew: int, set_dir: Optional[str] = None,
           out=sys.stdout) -> int:
    """Print the alignment report.  Returns a process exit code."""
    print(f"== coverpoint alignment: {csv_path} "
          f"(family {family.name}, vlenb={vlenb}) ==", file=out)
    stats = collect_column_stats(family, instructions, vlenb, default_sew)
    unregistered = _print_columns(stats, out)
    print("", file=out)
    _print_reasons(stats, out)
    print("", file=out)
    unclassified = _print_operand_types(family, instructions, out)
    print("", file=out)
    problems = _print_rows(instructions, set_dir, out)
    generating = sum(s.cases for s in stats)
    gaps = len({s.column for s in stats if s.status == GAP})
    print("-- totals " + "-" * 69, file=out)
    print(f"  instructions              : {len(instructions)}", file=out)
    print(f"  cases generated             : {generating}", file=out)
    print(f"  registered gap columns      : {gaps}", file=out)
    print(f"  unregistered columns        : {unregistered}", file=out)
    print(f"  unclassified operand types  : {unclassified}", file=out)
    rc = 0
    if unregistered:
        print("FAIL: unregistered coverpoint columns (see above)", file=out)
        rc = 2
    if unclassified:
        print("FAIL: matrix Type values unknown to the operand classes - no "
              "source DATA key is emitted for them (see above)", file=out)
        rc = 2
    if problems:
        print("FAIL: matrix rows and test-set cases do not match", file=out)
        rc = 2
    if rc == 0:
        print("OK: every marked column is generated, incidental or a "
              "registered gap", file=out)
    return rc
