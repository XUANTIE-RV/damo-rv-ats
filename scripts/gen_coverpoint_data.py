#!/usr/bin/env python3
"""
CSV-driven coverpoint test data generator for RISC-V vector instructions.

Generates the .data files (JSON) that the test ELFs replay in --data mode, one
file per instruction, systematically covering the coverpoint columns marked in
the COVERPOINTS/*.csv matrices.

The implementation lives in the coverpoint package next to this entry point;
instruction families (encoding tables, family-specific coverpoint generators,
and the register of columns that intentionally produce no stimulus) are plug-in
modules under coverpoint/families/.

Usage (from a test-set directory, as its `make data` target does):
    python3 ../scripts/gen_coverpoint_data.py --inst vadd.vx
    python3 ../scripts/gen_coverpoint_data.py --all --output-dir .
    python3 ../scripts/gen_coverpoint_data.py --inst vadd.vx --dry-run
    python3 ../scripts/gen_coverpoint_data.py --inst vandn.vv   # auto-finds Zvbb.csv
    python3 ../scripts/gen_coverpoint_data.py --all --csv ../COVERPOINTS/Zvbb.csv
    python3 ../scripts/gen_coverpoint_data.py --csv ../COVERPOINTS/Vx.csv --report

Test sets reach this entry point through their `make data` target.
"""

import argparse
import csv
import json
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from coverpoint import families, report                      # noqa: E402
from coverpoint.consts import SEW_NAMES                       # noqa: E402
from coverpoint.generator import CsvDrivenGenerator           # noqa: E402
from coverpoint.spec import parse_csv                         # noqa: E402


def coverpoints_dir() -> str:
    """Absolute path of the COVERPOINTS directory of this repository."""
    script_dir = os.path.dirname(os.path.abspath(__file__))
    return os.path.join(script_dir, "..", "COVERPOINTS")


def csv_instruction_names(csv_path: str):
    """Return the set of instruction names defined in a coverpoint CSV."""
    names = set()
    try:
        with open(csv_path, "r") as f:
            for row in csv.DictReader(f):
                name = (row.get("Instruction") or "").strip()
                if name:
                    names.add(name)
    except (OSError, csv.Error):
        pass
    return names


def auto_detect_csv(inst_name):
    """Pick the coverpoint CSV for a single instruction.

    Scans the COVERPOINTS directory and returns the CSV whose Instruction
    column contains ``inst_name`` exactly. This lets extension CSVs (e.g.
    Zvbb.csv) be selected automatically without --csv, and disambiguates
    look-alikes such as vcpop.m (Vx.csv) vs vcpop.v (Zvbb.csv). When no CSV
    matches (or in --all mode) it falls back to Vf.csv for FP-looking names,
    else Vx.csv."""
    cov_dir = coverpoints_dir()
    fp_first = bool(inst_name) and not inst_name.startswith("vfirst.m") and \
        (inst_name.startswith("vf") or inst_name.startswith("vmf"))
    default_name = "Vf.csv" if fp_first else "Vx.csv"

    if inst_name:
        # Prefer the default-family CSV, then any other CSV in the directory.
        try:
            others = sorted(f for f in os.listdir(cov_dir)
                            if f.lower().endswith(".csv") and f != default_name)
        except OSError:
            others = []
        for name in [default_name] + others:
            path = os.path.join(cov_dir, name)
            if os.path.exists(path) and inst_name in csv_instruction_names(path):
                return path

    return os.path.join(cov_dir, default_name)


def resolve_family(args, csv_path):
    """Return the instruction family for this run, or exit with a message."""
    family = None
    if args.set:
        family = families.family_by_name(args.set)
        if family is None:
            print(f"Error: unknown family '{args.set}' "
                  f"(known: {', '.join(sorted(families.BY_NAME))})",
                  file=sys.stderr)
            sys.exit(1)
    else:
        family = families.family_for_csv(csv_path)
    if family is None:
        print(f"Error: no instruction family is registered for "
              f"{os.path.basename(csv_path)}\n"
              f"       registered matrices: "
              f"{', '.join(families.known_csv_names())}", file=sys.stderr)
        sys.exit(1)
    if not family.implemented:
        print(f"Error: family '{family.name}' "
              f"({', '.join(family.csv_names)}) is not implemented: "
              f"{family.not_implemented_reason}", file=sys.stderr)
        sys.exit(2)
    return family


def write_cases(path, cases):
    with open(path, "w") as f:
        json.dump(cases, f, indent=2)


def main():
    parser = argparse.ArgumentParser(
        description="CSV-driven coverpoint data generator for RISC-V vector "
                    "instructions"
    )
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--inst", help="Single instruction name (e.g., vadd.vx)")
    group.add_argument("--all", action="store_true",
                       help="Generate data for all instructions in CSV")
    group.add_argument("--report", action="store_true",
                       help="Report matrix/generator/test-set alignment and "
                            "exit non-zero on unregistered coverpoint columns")

    parser.add_argument("--output", default=None,
                        help="Output file path (default: <inst>.cpp.data)")
    parser.add_argument("--output-dir", default=".",
                        help="Output directory for --all mode (default: .)")
    vlen_group = parser.add_mutually_exclusive_group()
    vlen_group.add_argument("--vlen", type=int, default=None,
                            help="VLEN in bits (default: 128); must match the "
                                 "environment the data is replayed in")
    vlen_group.add_argument("--vlenb", type=int, default=None,
                            help="VLEN in bytes (alternative to --vlen)")
    parser.add_argument("--csv", default=None,
                        help="Path to the coverpoint CSV "
                             "(default: auto-detect from --inst)")
    parser.add_argument("--set", default=None,
                        help="Instruction family name (default: derived from "
                             "the coverpoint CSV)")
    parser.add_argument("--set-dir", default=None,
                        help="Test-set directory to reconcile --report against "
                             "(its *.cpp and *.cpp.data)")
    parser.add_argument("--sew", default=None,
                        choices=list(SEW_NAMES.keys()),
                        help="Default SEW for non-SEW-specific coverpoints "
                             "(default: e8 for integer, e16 for FP matrices)")
    parser.add_argument("--seed", type=int, default=None,
                        help="Seed the random fill values; without it the "
                             "generated payload differs on every run")
    parser.add_argument("--dry-run", action="store_true",
                        help="Print coverage statistics without generating files")

    args = parser.parse_args()

    # VLEN is taken in bits; the generator models the register file in bytes.
    # norm:vlen requires VLEN to be a power of two.
    if args.vlen is not None:
        vlen = args.vlen
    elif args.vlenb is not None:
        vlen = args.vlenb * 8
    else:
        vlen = 128
    if vlen < 8 or vlen & (vlen - 1):
        print(f"Error: VLEN must be a power of two >= 8 (got {vlen})",
              file=sys.stderr)
        sys.exit(1)
    vlenb = vlen // 8

    # Determine CSV path
    csv_path = args.csv
    if csv_path is None:
        # Auto-detect the CSV that actually defines the instruction, so that
        # extension tables (Vf.csv, Zvbb.csv, ...) work without --csv.
        csv_path = auto_detect_csv(args.inst)

    if not os.path.exists(csv_path):
        print(f"Error: CSV not found at {csv_path}", file=sys.stderr)
        sys.exit(1)

    family = resolve_family(args, csv_path)

    # Parse CSV
    instructions = parse_csv(csv_path)
    print(f"Loaded {len(instructions)} instructions from {csv_path}")

    if args.seed is not None:
        random.seed(args.seed)

    default_sew = SEW_NAMES[args.sew] if args.sew else family.default_sew
    generator = CsvDrivenGenerator(vlenb=vlenb, default_sew=default_sew,
                                   family=family)

    if args.report:
        rc = report.report(family, csv_path, instructions, vlenb,
                           default_sew, set_dir=args.set_dir)
        sys.exit(rc)

    if args.inst:
        # Single instruction mode
        if args.inst not in instructions:
            print(f"Error: Instruction '{args.inst}' not found in CSV",
                  file=sys.stderr)
            sys.exit(1)

        spec = instructions[args.inst]
        test_cases = generator.generate_for_instruction(spec,
                                                        dry_run=args.dry_run)
        if args.dry_run:
            return

        output_path = args.output or f"{args.inst}.cpp.data"
        write_cases(output_path, test_cases)
        print(f"Generated {len(test_cases)} test cases -> {output_path}")

    elif args.all:
        # Batch mode
        total_generated = 0
        os.makedirs(args.output_dir, exist_ok=True)
        for inst_name, spec in sorted(instructions.items()):
            test_cases = generator.generate_for_instruction(
                spec, dry_run=args.dry_run,
            )
            if args.dry_run:
                continue
            output_path = os.path.join(args.output_dir,
                                       f"{inst_name}.cpp.data")
            write_cases(output_path, test_cases)
            total_generated += len(test_cases)
            print(f"  {inst_name}: {len(test_cases)} cases -> {output_path}")
        if not args.dry_run:
            print(f"\nTotal: {total_generated} test cases for "
                  f"{len(instructions)} instructions")


if __name__ == "__main__":
    main()
