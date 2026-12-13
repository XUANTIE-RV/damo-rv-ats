#!/usr/bin/env python3
"""
Analyze .data files for register coverage (vs1, vs2, vd)
and DATA edge value coverage across different SEW widths.

Usage:
    python3 analyze_data.py <path_to_data_file>

Example:
    python3 analyze_data.py data_dev/vadd.vv.cpp.data
"""

import json
import re
import sys
import os


# ============================================================
# vtype -> SEW mapping
# vtype[4:2] encodes vsew: 000=8, 001=16, 010=32, 011=64
# ============================================================
def vtype_to_sew(vtype_str):
    vtype_val = int(vtype_str, 16)
    vsew_bits = (vtype_val >> 3) & 0x7
    sew_map = {0: 8, 1: 16, 2: 32, 3: 64}
    return sew_map.get(vsew_bits, None)


def parse_register_fields(desc):
    """Extract vs1, vs2, vd, rs1, rd register indices from DESC field."""
    vs1_match = re.search(r'vs1=(\d+)', desc)
    vs2_match = re.search(r'vs2=(\d+)', desc)
    vd_match = re.search(r'vd=(\d+)', desc)
    rs1_match = re.search(r'rs1=(\d+)', desc)
    rd_match = re.search(r'rd=(\d+)', desc)
    vs1 = int(vs1_match.group(1)) if vs1_match else None
    vs2 = int(vs2_match.group(1)) if vs2_match else None
    vd = int(vd_match.group(1)) if vd_match else None
    rs1 = int(rs1_match.group(1)) if rs1_match else None
    rd = int(rd_match.group(1)) if rd_match else None
    return vs1, vs2, vd, rs1, rd


def parse_elements(hex_list):
    """Convert a list of hex strings to integer values.

    Each entry in hex_list is already a complete element value
    (e.g. '0x9284' for SEW=16), not a single byte.
    """
    return [int(h, 16) for h in hex_list]


def get_edge_values(sew):
    """Return the 6 edge values for a given SEW width."""
    max_val = (1 << sew) - 1
    half_val = 1 << (sew - 1)
    return {
        "0x0": 0,
        "0x1": 1,
        hex(half_val - 1): half_val - 1,
        hex(half_val): half_val,
        hex(max_val - 1): max_val - 1,
        hex(max_val): max_val,
    }


def analyze_register_coverage(data):
    """Analyze vs1, vs2, vd, rs1, rd register index coverage."""
    vs1_regs = set()
    vs2_regs = set()
    vd_regs = set()
    rs1_regs = set()
    rd_regs = set()

    for entry in data:
        desc = entry.get("DESC", "")
        vs1, vs2, vd, rs1, rd = parse_register_fields(desc)
        if vs1 is not None:
            vs1_regs.add(vs1)
        if vs2 is not None:
            vs2_regs.add(vs2)
        if vd is not None:
            vd_regs.add(vd)
        if rs1 is not None:
            rs1_regs.add(rs1)
        if rd is not None:
            rd_regs.add(rd)

    all_regs = set(range(32))

    print("=" * 60)
    print("Register Coverage Analysis")
    print("=" * 60)

    reg_list = [("rs1", rs1_regs), ("rd", rd_regs),
                ("vs1", vs1_regs), ("vs2", vs2_regs), ("vd", vd_regs)]

    for name, regs in reg_list:
        if not regs:
            continue
        missing = sorted(all_regs - regs)
        print(f"\n  {name}: {len(regs)}/32 covered")
        if missing:
            print(f"    MISSING: {missing}")
        else:
            print(f"    All 32 registers covered!")


def analyze_edge_coverage(data):
    """Analyze edge value coverage in DATA fields, grouped by SEW."""
    # Group entries by SEW
    sew_groups = {}
    for entry in data:
        vtype_str = entry["CSR"]["vtype"]
        sew = vtype_to_sew(vtype_str)
        if sew is None:
            continue
        sew_groups.setdefault(sew, []).append(entry)

    print("\n" + "=" * 60)
    print("DATA Edge Value Coverage (per SEW)")
    print("=" * 60)

    for sew in sorted(sew_groups.keys()):
        entries = sew_groups[sew]
        edge_values = get_edge_values(sew)

        print(f"\n--- SEW={sew} ({len(entries)} test cases) ---")

        for field_name in ["rs1", "vs1", "vs2", "rd", "vd"]:
            values_seen = set()
            for entry in entries:
                field_data = entry["DATA"].get(field_name, [])
                for val in parse_elements(field_data):
                    values_seen.add(val)

            if not values_seen:
                continue

            print(f"\n  {field_name}:")
            for edge_name, edge_val in edge_values.items():
                status = "YES" if edge_val in values_seen else "NO "
                print(f"    [{status}] {edge_name} ({edge_val})")


def detect_source_fields(data):
    """Detect which source operand fields are present in DATA.

    Returns (src1_field, src2_field) where src1_field is 'vs1' or 'rs1',
    and src2_field is 'vs2' (always present for vector instructions).
    """
    has_vs1 = any("vs1" in entry.get("DATA", {}) for entry in data)
    has_rs1 = any("rs1" in entry.get("DATA", {}) for entry in data)
    src1_field = "rs1" if has_rs1 and not has_vs1 else "vs1"
    return src1_field, "vs2"

def analyze_edge_pair_coverage(data):
    """Analyze src1 x vs2 edge pair combination coverage.

    Automatically detects whether the instruction uses vs1 or rs1
    as the first source operand.
    """
    src1_field, src2_field = detect_source_fields(data)

    sew_groups = {}
    for entry in data:
        vtype_str = entry["CSR"]["vtype"]
        sew = vtype_to_sew(vtype_str)
        if sew is None:
            continue
        sew_groups.setdefault(sew, []).append(entry)

    print("\n" + "=" * 60)
    print(f"Edge PAIR Coverage ({src1_field} x {src2_field} combinations)")
    print("=" * 60)

    for sew in sorted(sew_groups.keys()):
        entries = sew_groups[sew]
        max_val = (1 << sew) - 1
        half_val = 1 << (sew - 1)
        edge_list = [0, 1, half_val - 1, half_val, max_val - 1, max_val]
        edge_names = ["0", "1", hex(half_val - 1), hex(half_val),
                      hex(max_val - 1), hex(max_val)]
        edge_set = set(edge_list)

        print(f"\n--- SEW={sew} ---")

        pair_coverage = set()
        for entry in entries:
            src1_elems = parse_elements(
                entry["DATA"].get(src1_field, []))
            src2_elems = parse_elements(
                entry["DATA"].get(src2_field, []))
            for v1 in src1_elems:
                if v1 in edge_set:
                    for v2 in src2_elems:
                        if v2 in edge_set:
                            pair_coverage.add((v1, v2))

        total_pairs = len(edge_list) ** 2
        print(f"  Covered: {len(pair_coverage)}/{total_pairs}")

        # Print matrix
        col_width = max(len(n) for n in edge_names) + 2
        header_label = f"{src1_field}\\{src2_field}"
        header = header_label.ljust(col_width) + "| " + " | ".join(
            n.rjust(col_width) for n in edge_names)
        print(f"  {header}")
        print(f"  {'-' * len(header)}")
        for i, e1 in enumerate(edge_list):
            row = f"  {edge_names[i].rjust(col_width)}| "
            for j, e2 in enumerate(edge_list):
                mark = "YES" if (e1, e2) in pair_coverage else "---"
                row += f"{mark.rjust(col_width)} | "
            print(row)

        # List missing
        missing = [(hex(e1), hex(e2))
                   for e1 in edge_list for e2 in edge_list
                   if (e1, e2) not in pair_coverage]
        if missing:
            print(f"\n  Missing {len(missing)} pairs:")
            for p in missing:
                print(f"    {src1_field}={p[0]}, {src2_field}={p[1]}")
        else:
            print(f"\n  All edge pairs covered!")


def main():
    if len(sys.argv) < 2:
        print(f"Usage: {sys.argv[0]} <data_file>")
        print(f"Example: {sys.argv[0]} data_dev/vadd.vv.cpp.data")
        sys.exit(1)

    data_file = sys.argv[1]
    if not os.path.isfile(data_file):
        print(f"Error: file not found: {data_file}")
        sys.exit(1)

    with open(data_file, "r") as f:
        data = json.load(f)

    print(f"File: {data_file}")
    print(f"Total test cases: {len(data)}")

    analyze_register_coverage(data)
    analyze_edge_coverage(data)
    analyze_edge_pair_coverage(data)


if __name__ == "__main__":
    main()
