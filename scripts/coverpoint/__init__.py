"""CSV-driven coverpoint stimulus generation for the RISC-V test sets.

The generated ``<inst>.cpp.data`` files are JSON arrays of records with the
CSR / DATA / INST / DESC keys that the test ELFs replay in ``--data`` mode.

Module layout:

    consts.py       shared constants: encodings, operand-type classes, widths
    edges.py        edge value tables aligned with the coverage bins
    vtype.py        vtype/vl modelling and the legal SEW-LMUL pairs
    encode.py       instruction encoder; the tables are injected per family
    spec.py         coverpoint matrix (COVERPOINTS/*.csv) parsing
    case.py         .data record emission and register selection helpers
    coverpoints.py  family-independent coverpoint generators
    generator.py    coverpoint column -> generator routing
    report.py       matrix / generator / test-set alignment report
    families/       one module per instruction family

The command-line entry point is ``scripts/gen_coverpoint_data.py``; test sets
reach it through their ``make data`` target.
"""
