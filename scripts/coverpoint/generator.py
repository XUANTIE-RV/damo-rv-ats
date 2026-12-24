"""CSV-driven router: maps each non-empty coverpoint column of an instruction
row onto the generator method that produces its stimulus."""

import sys
from typing import TYPE_CHECKING, Dict, List, Optional

from .case import TestCase, TestCaseBuilder
from .consts import SEW_E8
from .coverpoints import CoverpointGenerators
from .encode import InstructionEncoder
from .spec import InstructionSpec

if TYPE_CHECKING:
    from .families.base import Family


# ============================================================================
# CSV-Driven Generator (Router)
# ============================================================================

class CsvDrivenGenerator:
    """Route coverpoint generation based on CSV specification."""

    # Map CSV column names to generator method names
    COVERPOINT_METHODS = {
        # Register coverage (shared between Vx and Vf)
        "cp_vd": "gen_cp_vd",
        "cp_vs2": "gen_cp_vs2",
        "cp_vs1": "gen_cp_vs1",
        "cp_rs1": "gen_cp_rs1",
        "cp_rd": "gen_cp_rd",
        "cp_imm_5bit": "gen_cp_imm_5bit",
        "cp_uimm": "gen_cp_uimm",
        # FP register coverage (Vf-specific)
        "cp_fd": "gen_cp_fd",
        "cp_fs1": "gen_cp_fs1",
        # Register comparison coverage
        "cmp_vd_vs2": "gen_cmp_vd_vs2",
        "cmp_vd_vs1": "gen_cmp_vd_vs1",
        "cmp_vs1_vs2": "gen_cmp_vs1_vs2",
        "cmp_vd_vs1_vs2": "gen_cmp_vd_vs1_vs2",
        # Edge value coverage (shared, auto-detects FP via variant prefix)
        "cp_vs2_edges": "gen_cp_vs2_edges",
        "cp_vs1_edges": "gen_cp_vs1_edges",
        "cp_vd_edges": "gen_cp_vd_edges",
        "cp_rs1_edges": "gen_cp_rs1_edges",
        # FP scalar edge coverage (Vf-specific)
        "cp_fs1_edges": "gen_cp_fs1_edges",
        # Cross coverage
        "cr_vs2_vs1_edges": "gen_cr_vs2_vs1_edges",
        "cr_vs2_vd_edges": "gen_cr_vs2_vd_edges",
        "cr_vs1_vd_edges": "gen_cr_vs1_vd_edges",
        "cr_vs2_rs1_edges": "gen_cr_vs2_rs1_edges",
        "cr_vs2_imm_edges": "gen_cr_vs2_imm_edges",
        "cr_vs2_fs1_edges": "gen_cr_vs2_fs1_edges",
        # VXRM cross coverage (Vx-specific)
        "cr_vxrm_vs2_vs1_edges": "gen_cr_vxrm_vs2_vs1_edges",
        "cr_vxrm_vs2_rs1_edges": "gen_cr_vxrm_vs2_rs1_edges",
        "cr_vxrm_vs2_imm_edges": "gen_cr_vxrm_vs2_imm_edges",
        # Configuration coverage
        "cp_masking_edges": "gen_cp_masking_edges",
        "cr_vl_lmul": "gen_cr_vl_lmul",
        "cr_vtype_agnostic": "gen_cr_vtype_agnostic",
        "cp_vl_0": "gen_cp_vl_0",
        # Load/store register coverage (Vls-specific)
        "cp_vs3": "gen_cp_vs3",
        "cp_rs2": "gen_cp_rs2",
        # Custom coverpoints (narrowing shift/clip vd-vs2 overlap, gather and
        # slide index corners)
        "cp_custom": "gen_cp_custom",
        "cp_custom_vindexCorners": "gen_cp_custom_vindexCorners",
        # FP CSR coverage (Vf-specific)
        "cp_csr_fflags": "gen_cp_csr_fflags",
        "cp_csr_frm": "gen_cp_csr_frm",
        # FP custom coverage served by the same flag/NaN machinery
        "cp_custom_vfp_flags": "gen_cp_custom_vfp_flags",
        "cp_custom_vfp_flags_set": "gen_cp_custom_vfp_flags_set",
        "cp_custom_vfp_NaN_input": "gen_cp_custom_vfp_NaN_input",
        # FP custom coverage with their own stimulus shapes
        "cp_custom_FpRecSqrtEst_edges": "gen_cp_custom_FpRecSqrtEst_edges",
        "cp_custom_FpRecSqrtEst_flag_edges":
            "gen_cp_custom_FpRecSqrtEst_flag_edges",
        "cp_custom_FpRecipEst_edges": "gen_cp_custom_FpRecipEst_edges",
        "cp_custom_FpRecipEst_flag_edges":
            "gen_cp_custom_FpRecipEst_flag_edges",
        "cp_custom_vfp_flags_inactive_not_set":
            "gen_cp_custom_vfp_flags_inactive_not_set",
        "cp_custom_vfclass_onehot": "gen_cp_custom_vfclass_onehot",
        "cp_custom_vfredosum_NAN_vl0": "gen_cp_custom_vfredosum_NAN_vl0",
        "cp_custom_vfredosum_ordered_sum":
            "gen_cp_custom_vfredosum_ordered_sum",
        "cp_custom_vfncvt_rup_overflow": "gen_cp_custom_vfncvt_rup_overflow",
        "cp_custom_vfncvt_rod_overflow": "gen_cp_custom_vfncvt_rod_overflow",
        # Integer CSR coverage (Vx-specific)
        "cp_csr_vxsat": "gen_cp_csr_vxsat",
    }

    def __init__(self, vlenb: int = 16, default_sew: int = SEW_E8,
                 family: Optional["Family"] = None):
        self.vlenb = vlenb
        self.default_sew = default_sew
        # The family supplies both the encoding tables and, when it needs
        # coverpoint generators of its own, the class implementing them.
        self.tables = family.tables if family is not None else None
        self.generator_class = CoverpointGenerators
        self.encoder_class = InstructionEncoder
        self.builder_class = TestCaseBuilder
        if family is not None and family.generator_class is not None:
            self.generator_class = family.generator_class
        if family is not None and family.encoder_class is not None:
            self.encoder_class = family.encoder_class
        if family is not None and family.builder_class is not None:
            self.builder_class = family.builder_class

    def generate_for_instruction(self, spec: InstructionSpec,
                                 dry_run: bool = False,
                                 stats_out: Optional[Dict[str, int]] = None,
                                 ) -> List[dict]:
        """Generate all test cases for one instruction based on its CSV spec.

        ``stats_out``, when given, receives the per-column case counts (the
        alignment report attributes them back to the matrix cells)."""
        try:
            encoder = self.encoder_class(spec.name, self.tables)
        except ValueError as exc:
            print(f"Warning: Skipping {spec.name}: {exc}", file=sys.stderr)
            return []

        builder = self.builder_class(encoder, self.vlenb, spec.inst_type,
                                     suffix=encoder.suffix,
                                     base_name=encoder.base_name,
                                     no_mask=spec.is_nomask())
        generators = self.generator_class(spec, encoder, builder, self.vlenb,
                                          default_sew=self.default_sew)

        all_cases: List[TestCase] = []
        stats: Dict[str, int] = {}

        for cp_name, method_name in self.COVERPOINT_METHODS.items():
            if not spec.has_coverpoint(cp_name):
                continue
            method = getattr(generators, method_name, None)
            if method is None:
                continue
            cases = method()
            stats[cp_name] = len(cases)
            all_cases.extend(cases)

        if stats_out is not None:
            stats_out.update(stats)

        if dry_run:
            total = sum(stats.values())
            print(f"\n{'='*60}")
            print(f"Instruction: {spec.name} (Type: {spec.inst_type})")
            print(f"Supported SEW: {[8 << s for s in spec.supported_sew]}")
            print(f"{'='*60}")
            for cp_name, count in stats.items():
                if count > 0:
                    print(f"  {cp_name:35s}: {count:6d} cases")
            print(f"  {'TOTAL':35s}: {total:6d} cases")
            return []

        return [tc.to_dict() for tc in all_cases]
