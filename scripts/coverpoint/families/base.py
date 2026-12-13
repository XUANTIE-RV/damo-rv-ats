"""Instruction-family plugin interface.

A family owns everything that is specific to one group of instructions:

* the encoding tables consumed by :class:`coverpoint.encode.InstructionEncoder`
* the generator class implementing its custom coverpoints (a subclass of
  :class:`coverpoint.coverpoints.CoverpointGenerators`, or ``None`` for the
  family-independent core)
* the register of CSV coverpoint columns that intentionally produce no
  stimulus, so the alignment report can tell a deliberate non-goal from an
  unnoticed hole

Families are keyed by the coverpoint matrix they serve, not by test-set
directory: several directories share one matrix (integer vector arithmetic and
the basic bit-manipulation extensions both live in the ``vx`` encoding space),
and one matrix can be spread over several directories.
"""

from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Set, Tuple

from ..consts import SEW_E8

# CSV coverpoint column kinds used by ColumnNote.
INCIDENTAL = "incidental"
GAP = "gap"


@dataclass
class FamilyTables:
    """Encoding tables for one instruction family.

    funct6
        Instruction full name or base name -> funct6 (bits[31:26]).  A
        full-name entry takes precedence over a base-name entry, which lets a
        dotted instruction reuse a base entry with a different funct6.
    fixed_rs1
        Instructions with a fixed vs1/rs1 field (bits[19:15]).  These share
        funct6 with siblings and are distinguished solely by the fixed value
        in the vs1/rs1 field.
    fixed_vs2
        Instructions whose vs2 field must be a fixed value (typically 0)
        because they have no vs2 source operand; the field is reserved.
    vm_fixed_zero
        Instructions whose vm bit must be 0 (masked encoding only).  Per the V
        spec the unmasked encodings of these instructions are reserved.
    opmvv_bases
        Bases whose .vv/.vs/.v/.wv suffix uses OPMVV (not the default OPIVV)
        and whose .vx/.wx suffix uses OPMVX (not the default OPIVX).
    opfvv_bases
        Bases whose .vv/.v/.vs suffix uses OPFVV (not the default OPIVV) and
        whose .vf suffix uses OPFVF (not the default OPIVX).
    desc_fields
        Instruction full name -> the DESC field list the test source declares,
        as ``(name, msb, lsb)`` triples in emission order.  Only needed where
        that list differs from the canonical
        funct6/vm/vs2/<src>/funct3/<dst>/opcode layout - a split immediate, or
        a fixed [19:15] selector the source names ``rs1`` instead of ``vs1``.
    """

    funct6: Dict[str, int] = field(default_factory=dict)
    fixed_rs1: Dict[str, int] = field(default_factory=dict)
    fixed_vs2: Dict[str, int] = field(default_factory=dict)
    vm_fixed_zero: Set[str] = field(default_factory=set)
    opmvv_bases: Set[str] = field(default_factory=set)
    opfvv_bases: Set[str] = field(default_factory=set)
    desc_fields: Dict[str, List[Tuple[str, int, int]]] = field(
        default_factory=dict)

    def extended_by(self, other: "FamilyTables") -> "FamilyTables":
        """Return a copy of self with ``other`` overlaid (other wins)."""
        merged = FamilyTables(
            funct6=dict(self.funct6),
            fixed_rs1=dict(self.fixed_rs1),
            fixed_vs2=dict(self.fixed_vs2),
            vm_fixed_zero=set(self.vm_fixed_zero),
            opmvv_bases=set(self.opmvv_bases),
            opfvv_bases=set(self.opfvv_bases),
            desc_fields=dict(self.desc_fields),
        )
        merged.funct6.update(other.funct6)
        merged.fixed_rs1.update(other.fixed_rs1)
        merged.fixed_vs2.update(other.fixed_vs2)
        merged.vm_fixed_zero |= other.vm_fixed_zero
        merged.opmvv_bases |= other.opmvv_bases
        merged.opfvv_bases |= other.opfvv_bases
        merged.desc_fields.update(other.desc_fields)
        return merged


@dataclass
class ColumnNote:
    """A CSV coverpoint column that produces no stimulus, with the reason.

    kind
        ``incidental`` - the column is satisfied by any well-formed case, or
        is a qualifier gate for other crosses, so it is not a stimulus target.
        ``gap`` - the column needs stimulus that is not implemented yet; it is
        reported as a TODO instead of failing the alignment check.
    variants
        Restrict the note to these cell values (e.g. only some ``cp_custom``
        variants are implemented).  ``None`` covers every variant of the
        column that produces no cases.
    """

    column: str
    kind: str
    reason: str
    variants: Optional[Set[str]] = None


@dataclass
class Family:
    """One instruction family: its matrices, tables, generators and notes."""

    name: str
    csv_names: List[str]
    tables: FamilyTables = field(default_factory=FamilyTables)
    generator_class: Optional[Any] = None
    # Families whose encoding or DATA layout is not the arithmetic one (the
    # load/store family) supply their own encoder and builder; None means use
    # the shared InstructionEncoder / TestCaseBuilder.
    encoder_class: Optional[Any] = None
    builder_class: Optional[Any] = None
    default_sew: int = SEW_E8
    implemented: bool = True
    not_implemented_reason: str = ""
    column_notes: List[ColumnNote] = field(default_factory=list)
    # Values of the matrix "Type" column whose instructions take no vs1/rs1/
    # immediate source (their only source operand is vs2, which every case
    # carries).  A Type that is neither classified by the operand-type sets in
    # coverpoint.consts nor listed here gets no source DATA key at all, which
    # silently starves the replayed test case - so the alignment report fails
    # on it instead of guessing.
    no_source_types: Set[str] = field(default_factory=set)

    def note_for(self, column: str, variant: str) -> Optional[ColumnNote]:
        """Return the note covering ``column``/``variant``, if any."""
        for note in self.column_notes:
            if note.column != column:
                continue
            if note.variants is None or variant in note.variants:
                return note
        return None


# Columns shared by every vector coverpoint matrix that no generator needs to
# target: the per-instruction execution counter, and the qualifier gate that
# other crosses are conditioned on.
ASM_COUNT_NOTE = ColumnNote(
    "cp_asm_count", INCIDENTAL,
    "Execution counter (the coverage file samples ins.ins_str == the "
    "instruction under test, iff no trap); any replayed case satisfies it.")

STD_VEC_NOTE = ColumnNote(
    "std_vec", INCIDENTAL,
    "Qualifier gate used by other crosses (vill == 0, vstart == 0, vl != 0, "
    "no trap).  Cases targeting cp_vl_0 or the agnostic crosses deliberately "
    "leave this gate; every other generated case satisfies it.")
