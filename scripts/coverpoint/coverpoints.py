"""Family-independent coverpoint generators, one method per CSV column
(cp_vd ... cp_custom).  Family-specific generators subclass this class."""

import random
from typing import Dict, List, Optional, Set, Tuple

from .case import (
    TestCase, TestCaseBuilder, LMUL_DOUBLED, aligned_regs_for_lmul,
    pick_nonoverlap_regs, reg_range_for_variant,
)
from .consts import (
    LMUL_M1, LMUL_M2, LMUL_M4, LMUL_M8, SAFE_GPRS, SCALAR_DST_TYPES, SEW_E8,
)
from .edges import EdgeValues, fp_edge_table
from .encode import InstructionEncoder
from .spec import InstructionSpec
from .vtype import VectorConfig, VtypeGenerator


# ============================================================================
# Coverpoint Generators
# ============================================================================

class CoverpointGenerators:
    """Collection of coverpoint generation methods."""

    def __init__(self, spec: InstructionSpec, encoder: InstructionEncoder,
                 builder: TestCaseBuilder, vlenb: int,
                 default_sew: int = SEW_E8):
        self.spec = spec
        self.encoder = encoder
        self.builder = builder
        self.vlenb = vlenb
        self.inst_type = spec.inst_type
        self.default_sew = default_sew

    def default_config(self, sew: Optional[int] = None) -> VectorConfig:
        if sew is None:
            sew = self.default_sew
        return VectorConfig(sew=sew, lmul=LMUL_M1, vl=1)

    def safe_rd(self) -> int:
        """Return a safe default rd for scalar-dst types, or vd=2 for vector-dst."""
        if self.builder.has_scalar_dst:
            return SAFE_GPRS[0]
        return 2

    def default_regs(self) -> Tuple[int, int, int]:
        """Return safe default (vd, vs2, rs1/vs1) registers."""
        if self.inst_type in SCALAR_DST_TYPES:
            return SAFE_GPRS[0], 4, 10
        return 2, 4, 10

    # ----- Operand group alignment -----
    #
    # A register group is aligned to its own EMUL, and a widening destination /
    # narrowing source has EMUL = 2*LMUL.  At LMUL=1 such a group spans two
    # registers and must start on an even one, so scanning it with step 1 emits
    # reserved encodings: the case traps (which the harness expects, so it does
    # not fail) and the register bin it was meant to cover is never sampled.

    def dst_align(self) -> int:
        """LMUL the destination group must be aligned to."""
        return LMUL_M2 if self.builder.vd_is_wide else LMUL_M1

    def src_align(self) -> int:
        """LMUL the vs2 group must be aligned to."""
        return LMUL_M2 if self.builder.vs2_is_wide else LMUL_M1

    def operand_lmuls(self, lmul: int) -> Optional[List[int]]:
        """Per-operand register-group LMULs for [vd, vs2, vs1], or None when
        every operand group is exactly LMUL wide.

        A widening destination and a double-width (.w or narrowing) source
        group 2*LMUL registers, so they need their own alignment; handing the
        plain LMUL to the register picker emits a misaligned group, which is a
        reserved encoding: the case traps and the vtype bin it was meant to
        cover is never sampled.
        """
        if not (self.builder.vd_is_wide or self.builder.vs2_is_wide):
            return None
        wide = LMUL_DOUBLED.get(lmul, lmul)
        return [wide if self.builder.vd_is_wide else lmul,
                wide if self.builder.vs2_is_wide else lmul,
                lmul]

    def max_lmul(self) -> int:
        """Largest LMUL this instruction has a legal encoding at.

        EMUL tops out at 8, so an instruction with a widening destination or a
        double-width source (EMUL = 2*LMUL) has no LMUL=8 form at all; asking
        the vtype generator for it only produces reserved encodings that trap
        and are never sampled.
        """
        if self.builder.vd_is_wide or self.builder.vs2_is_wide:
            return LMUL_M4
        return LMUL_M8

    # ----- Register Coverage (cp_vd, cp_vs2, cp_vs1, cp_rs1, cp_imm_5bit) -----

    def gen_cp_vd(self) -> List[TestCase]:
        """Cover cp_vd: all destination register assignments."""
        variant = self.spec.get_cp_variant("cp_vd")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        for vd in regs:
            vs2 = pick_nonoverlap_regs({vd, 0}, self.src_align(), variant)
            # Keep the default source off the register being scanned: a source
            # equal to the destination is a reserved encoding for some forms
            # (a widening multiply-accumulate), which would turn this case into
            # a trap and lose the very bin it is here to cover.
            rs1 = 10 if vd != 10 else 12
            cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=rs1, vm_bit=1))
        return cases

    def gen_cp_vs2(self) -> List[TestCase]:
        """Cover cp_vs2: all vs2 register assignments."""
        variant = self.spec.get_cp_variant("cp_vs2")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        for vs2 in regs:
            if self.builder.has_scalar_dst:
                vd = SAFE_GPRS[0]
            else:
                vd = pick_nonoverlap_regs({vs2, 0}, self.dst_align(), variant)
            rs1 = 10
            cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=rs1, vm_bit=1))
        return cases

    def gen_cp_vs1(self) -> List[TestCase]:
        """Cover cp_vs1: all vs1 register assignments (VV types)."""
        variant = self.spec.get_cp_variant("cp_vs1")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        for vs1 in regs:
            vd = pick_nonoverlap_regs({vs1, 0}, self.dst_align())
            vs2 = pick_nonoverlap_regs({vs1, vd, 0}, self.src_align())
            cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=vs1, vm_bit=1))
        return cases

    def gen_cp_rs1(self) -> List[TestCase]:
        """Cover cp_rs1: safe GPR register assignments (VX types).
        Only uses x8-x27 to match framework get_inst() constraint for
        RegClass::Int, avoiding ABI-reserved regs (x0-x4, x8/fp) and
        load_reg temporaries (x28-x31)."""
        variant = self.spec.get_cp_variant("cp_rs1")
        if not variant:
            return []
        cases = []
        cfg = self.default_config()
        for rs1_reg in SAFE_GPRS:
            vd, vs2 = 2, 4
            rs1_data = random.randint(0, (1 << 64) - 1)
            cases.append(self.builder.build(cfg, vd=vd, vs2=vs2, rs1=rs1_reg,
                                            vm_bit=1, rs1_data=rs1_data))
        return cases

    def gen_cp_rd(self) -> List[TestCase]:
        """Cover cp_rd: scalar destination register (XVM/XV types)."""
        variant = self.spec.get_cp_variant("cp_rd")
        if not variant:
            return []
        cases = []
        cfg = self.default_config()
        for rd in SAFE_GPRS:
            vs2 = 4 if rd != 4 else 6
            cases.append(self.builder.build(cfg, vd=rd, vs2=vs2, rs1=0, vm_bit=1))
        return cases

    def gen_cp_imm_5bit(self) -> List[TestCase]:
        """Cover cp_imm_5bit: all immediate values (VI types)."""
        variant = self.spec.get_cp_variant("cp_imm_5bit")
        if not variant:
            return []
        cases = []
        cfg = self.default_config()
        if variant == "u":
            imm_values = EdgeValues.imm_all_unsigned()
        else:
            imm_values = EdgeValues.imm_all_signed()
        for imm in imm_values:
            cases.append(self.builder.build(cfg, vd=self.safe_rd(), vs2=4, rs1=0,
                                            vm_bit=1, imm_val=imm))
        return cases

    def gen_cp_uimm(self) -> List[TestCase]:
        """Cover cp_uimm: all 6-bit unsigned immediate values (VVIU6 types,
        e.g. vror.vi). The '6bit_v' variant enumerates every 6-bit value."""
        variant = self.spec.get_cp_variant("cp_uimm")
        if not variant:
            return []
        cases = []
        cfg = self.default_config()
        if variant.startswith("6bit"):
            imm_values = EdgeValues.imm_all_unsigned_6bit()
        else:
            imm_values = EdgeValues.imm_all_unsigned()
        for imm in imm_values:
            cases.append(self.builder.build(cfg, vd=self.safe_rd(), vs2=4,
                                            rs1=0, vm_bit=1, imm_val=imm))
        return cases

    # ----- Register Comparison Coverage -----

    def gen_cmp_vd_vs2(self) -> List[TestCase]:
        """Cover cmp_vd_vs2: vd == vs2."""
        variant = self.spec.get_cp_variant("cmp_vd_vs2")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        for reg in regs:
            rs1 = 10 if reg != 10 else 12
            cases.append(self.builder.build(cfg, vd=reg, vs2=reg, rs1=rs1, vm_bit=1))
        return cases

    def gen_cmp_vd_vs1(self) -> List[TestCase]:
        """Cover cmp_vd_vs1: vd == vs1."""
        variant = self.spec.get_cp_variant("cmp_vd_vs1")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        for reg in regs:
            vs2 = pick_nonoverlap_regs({reg, 0}, self.src_align())
            cases.append(self.builder.build(cfg, vd=reg, vs2=vs2, rs1=reg, vm_bit=1))
        return cases

    def gen_cmp_vs1_vs2(self) -> List[TestCase]:
        """Cover cmp_vs1_vs2: vs1 == vs2."""
        variant = self.spec.get_cp_variant("cmp_vs1_vs2")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        # A 'sewNN' variant pins the SEW this cross must be exercised at:
        # vrgatherei16 marks sew16 because its index operand is EEW=16 and the
        # cross is sampled in the SEW=16 covergroup.
        if variant.startswith("sew") and variant[3:].isdigit():
            width = int(variant[3:])
            if width in (8, 16, 32, 64):
                cfg = VectorConfig(sew={8: 0, 16: 1, 32: 2, 64: 3}[width],
                                   lmul=LMUL_M1, vl=1)
        for reg in regs:
            vd = pick_nonoverlap_regs({reg, 0}, self.dst_align())
            cases.append(self.builder.build(cfg, vd=vd, vs2=reg, rs1=reg, vm_bit=1))
        return cases

    def gen_cmp_vd_vs1_vs2(self) -> List[TestCase]:
        """Cover cmp_vd_vs1_vs2: vd == vs1 == vs2."""
        variant = self.spec.get_cp_variant("cmp_vd_vs1_vs2")
        if not variant:
            return []
        regs = reg_range_for_variant(variant)
        cases = []
        cfg = self.default_config()
        for reg in regs:
            cases.append(self.builder.build(cfg, vd=reg, vs2=reg, rs1=reg, vm_bit=1))
        return cases

    # ----- Edge Value Coverage -----

    def _get_vs2_edge_sew(self, sew_bits: int) -> int:
        """Determine the actual SEW for vs2 edges based on variant."""
        variant = self.spec.get_cp_variant("cp_vs2_edges")
        # Strip leading 'f' or 'f_' prefix for FP variants
        clean = variant.lstrip("f").lstrip("_") if variant.startswith("f") else variant
        if clean in ("emul2", "wv", "wx", "wiu", "wi"):
            return sew_bits * 2  # double-width for widening source
        # Extension instructions (vzext/vsext.vfN) read a source narrower than
        # SEW, so their edge values belong to that source width.
        if clean in ("emulf2", "emulf4", "emulf8"):
            return sew_bits // {"emulf2": 2, "emulf4": 4, "emulf8": 8}[clean]
        return sew_bits

    def _get_vs1_edge_sew(self, sew_bits: int) -> int:
        """Determine the actual SEW for vs1 edges based on variant."""
        variant = self.spec.get_cp_variant("cp_vs1_edges")
        clean = variant.lstrip("f").lstrip("_") if variant.startswith("f") else variant
        if clean in ("emul2",):
            return sew_bits * 2
        # vrgatherei16 indexes with EEW=16 whatever SEW is, so its vs1 edge
        # values are 16-bit ones.
        if clean == "eew16":
            return 16
        return sew_bits

    def _is_fp_edge_variant(self, cp_name: str) -> bool:
        """Check if the edge variant indicates floating-point values.
        In Vf.csv, edge variants start with 'f' (e.g., 'f', 'f_emul2', 'fwv')."""
        variant = self.spec.get_cp_variant(cp_name)
        return variant.startswith("f")

    def _get_edge_values(self, cp_name: str, sew_bits: int) -> Dict[str, int]:
        """Return edge values: FP edges for FP variants, integer edges otherwise."""
        if self._is_fp_edge_variant(cp_name) and sew_bits >= 16:
            return fp_edge_table(self.spec.get_cp_variant(cp_name), sew_bits)
        return EdgeValues.vs_edges(sew_bits)

    def gen_cp_vs2_edges(self) -> List[TestCase]:
        """Cover cp_vs2_edges: edge values of vs2 for each supported SEW.
        Uses FP edge values when variant starts with 'f' (Vf.csv)."""
        variant = self.spec.get_cp_variant("cp_vs2_edges")
        if not variant:
            return []
        cases = []
        use_fp = self._is_fp_edge_variant("cp_vs2_edges")
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            edge_sew = self._get_vs2_edge_sew(sew_bits)
            if edge_sew < 8 or edge_sew > 64:
                continue  # Skip if edge SEW is outside the element range
            if use_fp and edge_sew < 16:
                continue  # No FP format below fp16
            edges = self._get_edge_values("cp_vs2_edges", edge_sew)
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            mask = (1 << sew_bits) - 1
            safe_vd = self.safe_rd()
            for edge_name, edge_val in edges.items():
                if self.builder.has_scalar_src:
                    cases.append(self.builder.build(
                        cfg, vd=safe_vd, vs2=4, rs1=10, vm_bit=1,
                        vs2_data=[edge_val],
                        rs1_data=random.randint(0, (1 << 64) - 1),
                    ))
                elif self.builder.has_fp_scalar_src:
                    cases.append(self.builder.build(
                        cfg, vd=safe_vd, vs2=4, rs1=10, vm_bit=1,
                        vs2_data=[edge_val],
                        rs1_data=random.randint(0, mask),
                    ))
                elif self.builder.has_imm_src:
                    cases.append(self.builder.build(
                        cfg, vd=safe_vd, vs2=4, rs1=0, vm_bit=1,
                        vs2_data=[edge_val], imm_val=0,
                    ))
                else:
                    cases.append(self.builder.build(
                        cfg, vd=safe_vd, vs2=4, rs1=6, vm_bit=1,
                        vs2_data=[edge_val],
                        vs1_data=[random.randint(0, mask)],
                    ))
        return cases

    def gen_cp_vs1_edges(self) -> List[TestCase]:
        """Cover cp_vs1_edges: edge values of vs1 for each supported SEW.
        Uses FP edge values when variant starts with 'f' (Vf.csv)."""
        variant = self.spec.get_cp_variant("cp_vs1_edges")
        if not variant:
            return []
        cases = []
        use_fp = self._is_fp_edge_variant("cp_vs1_edges")
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            edge_sew = self._get_vs1_edge_sew(sew_bits)
            if edge_sew < 8 or edge_sew > 64:
                continue
            if use_fp and edge_sew < 16:
                continue
            edges = self._get_edge_values("cp_vs1_edges", edge_sew)
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            mask = (1 << sew_bits) - 1
            for edge_name, edge_val in edges.items():
                cases.append(self.builder.build(
                    cfg, vd=self.safe_rd(), vs2=4, rs1=6, vm_bit=1,
                    vs2_data=[random.randint(0, mask)],
                    vs1_data=[edge_val],
                ))
        return cases

    def gen_cp_rs1_edges(self) -> List[TestCase]:
        """Cover cp_rs1_edges: edge values of rs1 (XLEN=64) for each supported SEW."""
        variant = self.spec.get_cp_variant("cp_rs1_edges")
        if not variant:
            return []
        cases = []
        rs1_edges = EdgeValues.rs1_edges_64()
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            mask = (1 << sew_bits) - 1
            for edge_name, edge_val in rs1_edges.items():
                cases.append(self.builder.build(
                    cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                    vs2_data=[random.randint(0, mask)],
                    rs1_data=edge_val,
                ))
        return cases

    # ----- Cross Coverage (full Cartesian product) -----

    def gen_cr_vs2_vs1_edges(self) -> List[TestCase]:
        """Cover cr_vs2_vs1_edges: full cross of vs2_edges × vs1_edges × SEW.
        Uses FP edge values when the variant starts with 'f' (Vf.csv)."""
        variant = self.spec.get_cp_variant("cr_vs2_vs1_edges")
        if not variant:
            return []
        use_fp = variant.startswith("f")
        cases = []
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            vs2_edge_sew = self._get_vs2_edge_sew(sew_bits)
            vs1_edge_sew = self._get_vs1_edge_sew(sew_bits)
            if not (8 <= vs2_edge_sew <= 64) or not (8 <= vs1_edge_sew <= 64):
                continue
            if use_fp and (vs2_edge_sew < 16 or vs1_edge_sew < 16):
                continue
            vs2_edges = (fp_edge_table(variant, vs2_edge_sew) if use_fp
                         else EdgeValues.vs_edges(vs2_edge_sew))
            vs1_edges = (fp_edge_table(variant, vs1_edge_sew) if use_fp
                         else EdgeValues.vs_edges(vs1_edge_sew))
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            for vs2_val in vs2_edges.values():
                for vs1_val in vs1_edges.values():
                    cases.append(self.builder.build(
                        cfg, vd=self.safe_rd(), vs2=4, rs1=6, vm_bit=1,
                        vs2_data=[vs2_val], vs1_data=[vs1_val],
                    ))
        return cases

    def gen_cr_vs2_rs1_edges(self) -> List[TestCase]:
        """Cover cr_vs2_rs1_edges: full cross of vs2_edges × rs1_edges × SEW."""
        variant = self.spec.get_cp_variant("cr_vs2_rs1_edges")
        if not variant:
            return []
        cases = []
        rs1_edges = EdgeValues.rs1_edges_64()
        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            vs2_edge_sew = self._get_vs2_edge_sew(sew_bits)
            if vs2_edge_sew > 64:
                continue
            vs2_edges = EdgeValues.vs_edges(vs2_edge_sew)
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            for vs2_val in vs2_edges.values():
                for rs1_val in rs1_edges.values():
                    cases.append(self.builder.build(
                        cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
                        vs2_data=[vs2_val], rs1_data=rs1_val,
                    ))
        return cases

    def gen_cr_vs2_imm_edges(self) -> List[TestCase]:
        """Cover cr_vs2_imm_edges: full cross of vs2_edges × imm_edges × SEW."""
        variant = self.spec.get_cp_variant("cr_vs2_imm_edges")
        if not variant:
            return []
        cases = []
        # Determine which imm edges to use
        imm_variant = self.spec.get_cp_variant("cp_imm_5bit")
        if variant.startswith("6bit"):
            imm_edges = EdgeValues.imm_edges_unsigned_6bit()
        elif imm_variant == "u" or variant == "wiu":
            imm_edges = EdgeValues.imm_edges_unsigned()
        else:
            imm_edges = EdgeValues.imm_edges_signed()

        for sew_idx in self.spec.supported_sew:
            sew_bits = 8 << sew_idx
            vs2_edge_sew = self._get_vs2_edge_sew(sew_bits)
            if vs2_edge_sew > 64:
                continue
            vs2_edges = EdgeValues.vs_edges(vs2_edge_sew)
            cfg = VectorConfig(sew=sew_idx, lmul=LMUL_M1, vl=1)
            for vs2_val in vs2_edges.values():
                for imm_val in imm_edges.values():
                    cases.append(self.builder.build(
                        cfg, vd=self.safe_rd(), vs2=4, rs1=0, vm_bit=1,
                        vs2_data=[vs2_val], imm_val=imm_val,
                    ))
        return cases

    # ----- VXRM Cross Coverage (3-way cross) -----

    def _gen_vxrm_cross(self, edge_gen_fn, cp_name: str) -> List[TestCase]:
        """Generic 3-way cross with vxrm={0,1,2,3}."""
        variant = self.spec.get_cp_variant(cp_name)
        if not variant:
            return []
        all_cases = []
        for vxrm in range(4):
            # Generate base cross cases, then override vxrm
            base_cases = edge_gen_fn()
            for tc in base_cases:
                # Modify the CSR to set vxrm
                new_csr = dict(tc.csr)
                new_csr["vcsr"] = hex(vxrm << 1)
                all_cases.append(TestCase(
                    csr=new_csr, data=tc.data,
                    inst=tc.inst, desc=tc.desc,
                ))
        return all_cases

    def gen_cr_vxrm_vs2_vs1_edges(self) -> List[TestCase]:
        """Cover cr_vxrm_vs2_vs1_edges: vs2 × vs1 × vxrm × SEW."""
        return self._gen_vxrm_cross(self.gen_cr_vs2_vs1_edges,
                                    "cr_vxrm_vs2_vs1_edges")

    def gen_cr_vxrm_vs2_rs1_edges(self) -> List[TestCase]:
        """Cover cr_vxrm_vs2_rs1_edges: vs2 × rs1 × vxrm × SEW."""
        return self._gen_vxrm_cross(self.gen_cr_vs2_rs1_edges,
                                    "cr_vxrm_vs2_rs1_edges")

    def gen_cr_vxrm_vs2_imm_edges(self) -> List[TestCase]:
        """Cover cr_vxrm_vs2_imm_edges: vs2 × imm × vxrm × SEW."""
        return self._gen_vxrm_cross(self.gen_cr_vs2_imm_edges,
                                    "cr_vxrm_vs2_imm_edges")

    # ----- CSR / Configuration Coverage -----

    def gen_cr_vl_lmul(self) -> List[TestCase]:
        """Cover cr_vl_lmul: SEW × LMUL × vl_edges cross.

        The coverpoint definition crosses LMUL with vl={1, random, VLMAX}
        *while randomizing* the v0 mask value, vm, vta and vma.  Those four are
        therefore drawn per case instead of being crossed, which keeps the bin
        count at 7*3 per SEW.
        """
        variant = self.spec.get_cp_variant("cr_vl_lmul")
        if not variant:
            return []

        # Determine max LMUL from variant
        max_lmul = LMUL_M8
        if variant == "lmul4max":
            max_lmul = LMUL_M4
        elif variant == "lmul2max":
            max_lmul = LMUL_M2
        elif variant == "lmul1max":
            max_lmul = LMUL_M1
        # The LMUL encodings are ordered m1 < m2 < m4 < m8, and fractional
        # LMULs are always allowed, so the tighter of the two caps wins.
        max_lmul = min(max_lmul, self.max_lmul())

        pairs = VtypeGenerator.legal_sew_lmul_pairs(
            self.vlenb, max_lmul=max_lmul,
            sew_list=self.spec.supported_sew,
        )
        cases = []
        for sew, lmul in pairs:
            cfg = VectorConfig(sew=sew, lmul=lmul)
            vlmax = cfg.vlmax(self.vlenb)
            vl_list = VtypeGenerator.vl_edges(vlmax)
            regs = aligned_regs_for_lmul(lmul, need_gpr=self.builder.has_scalar_src,
                                         op_lmuls=self.operand_lmuls(lmul))
            vd, vs2 = regs[0], regs[1]
            if self.builder.has_scalar_dst:
                vd = SAFE_GPRS[0]
            rs1 = regs[2] if len(regs) > 2 else SAFE_GPRS[0]
            for vl in vl_list:
                # vm=0 makes build() draw a random v0 mask; vma has no effect
                # on an instruction that is never masked, so it stays 0 there.
                # vd/vs2 come from aligned_regs_for_lmul(), which keeps v0 out
                # of the operand groups, so the mask register never overlaps.
                vm_bit = random.randint(0, 1)
                vma = 0 if self.builder.no_mask else random.randint(0, 1)
                cfg_copy = VectorConfig(sew=sew, lmul=lmul, vl=vl,
                                        vta=random.randint(0, 1), vma=vma)
                cases.append(self.builder.build(
                    cfg_copy, vd=vd, vs2=vs2, rs1=rs1, vm_bit=vm_bit,
                ))
        return cases

    def gen_cr_vtype_agnostic(self) -> List[TestCase]:
        """Cover cr_vtype_agnostic: vta × vma with the mask enabled (vm=0).

        The definition asks for a random legal LMUL and a random legal vl.  vl
        is drawn below VLMAX so that a tail actually exists: at vl == VLMAX the
        vta=1 half of the cross has nothing to act on.  Registers are picked per
        LMUL, since a random LMUL up to 8 needs aligned groups.
        """
        variant = self.spec.get_cp_variant("cr_vtype_agnostic")
        if not variant:
            return []
        cases = []
        # vma cannot act on an instruction that is never masked.
        vma_values = [0] if self.builder.no_mask else [0, 1]
        for sew in self.spec.supported_sew:
            pairs = VtypeGenerator.legal_sew_lmul_pairs(
                self.vlenb, max_lmul=self.max_lmul(), sew_list=[sew])
            if not pairs:
                continue
            for vta in [0, 1]:
                for vma in vma_values:
                    lmul = random.choice(pairs)[1]
                    vlmax = VectorConfig(sew=sew, lmul=lmul).vlmax(self.vlenb)
                    vl = random.randint(1, vlmax - 1) if vlmax > 1 else 1
                    cfg = VectorConfig(sew=sew, lmul=lmul, vl=vl,
                                       vta=vta, vma=vma)
                    regs = aligned_regs_for_lmul(
                        lmul, need_gpr=self.builder.has_scalar_src,
                        op_lmuls=self.operand_lmuls(lmul))
                    vd, vs2 = regs[0], regs[1]
                    if self.builder.has_scalar_dst:
                        vd = SAFE_GPRS[0]
                    rs1 = regs[2] if len(regs) > 2 else SAFE_GPRS[0]
                    cases.append(self.builder.build(
                        cfg, vd=vd, vs2=vs2, rs1=rs1, vm_bit=0,
                    ))
        return cases

    def gen_cp_masking_edges(self) -> List[TestCase]:
        """Cover cp_masking_edges: 5 mask patterns with vm=0 for each SEW/LMUL.
        Iterates over all supported SEW and legal LMUL combinations so that
        the mask patterns match the VLMAX-dependent bins in SVH."""
        variant = self.spec.get_cp_variant("cp_masking_edges")
        if not variant:
            return []
        cases = []
        seen_vlmax: Set[int] = set()
        pairs = VtypeGenerator.legal_sew_lmul_pairs(
            self.vlenb, max_lmul=self.max_lmul(),
            sew_list=self.spec.supported_sew,
        )
        for sew, lmul in pairs:
            cfg = VectorConfig(sew=sew, lmul=lmul)
            vlmax = cfg.vlmax(self.vlenb)
            if vlmax < 1 or vlmax in seen_vlmax:
                continue
            seen_vlmax.add(vlmax)
            mask_patterns = EdgeValues.mask_edges(self.vlenb, vlmax)
            regs = aligned_regs_for_lmul(lmul,
                                         need_gpr=self.builder.has_scalar_src,
                                         op_lmuls=self.operand_lmuls(lmul))
            safe_vd = regs[0]
            if self.builder.has_scalar_dst:
                safe_vd = SAFE_GPRS[0]
            vs2 = regs[1]
            rs1 = regs[2] if len(regs) > 2 else SAFE_GPRS[0]
            # The definition asks for vma randomized and vta kept at 0; both
            # policies are emitted so every mask pattern is exercised with the
            # masked-off elements undisturbed and agnostic alike.
            vma_values = (0,) if self.builder.no_mask else (0, 1)
            for mask_name, mask_data in mask_patterns.items():
                for vma in vma_values:
                    cfg_with_vl = VectorConfig(sew=sew, lmul=lmul, vl=vlmax,
                                               vma=vma)
                    cases.append(self.builder.build(
                        cfg_with_vl, vd=safe_vd, vs2=vs2, rs1=rs1,
                        vm_bit=0, vm_data=mask_data,
                    ))
        return cases

    def gen_cp_vl_0(self) -> List[TestCase]:
        """Cover cp_vl_0: vl=0 boundary case.

        Per RISC-V V spec, vl=0 is a legal configuration:
        - For most vector instructions: no elements are updated.
        - For scalar-destination instructions (vcpop.m, vfirst.m, vmv.x.s):
          the scalar write still happens (e.g. vcpop.m writes rd=0).

        The framework must handle vl=0 correctly; vs2/vd data arrays
        should contain at least 1 placeholder element so that
        process_from_common() returns a valid buffer for load_vector /
        load_reg even though vl=0 means no vector elements are accessed."""
        variant = self.spec.get_cp_variant("cp_vl_0")
        if not variant:
            return []
        cfg = VectorConfig(sew=self.default_sew, lmul=LMUL_M1, vl=0)
        sew_bits = cfg.sew_bits
        mask = (1 << sew_bits) - 1
        # Provide at least 1 placeholder element for each operand so
        # that the framework can allocate valid (non-null) buffers.
        placeholder_vd = ([random.randint(0, (1 << 64) - 1)]
                          if self.builder.has_scalar_dst
                          else [random.randint(0, mask)])
        return [self.builder.build(
            cfg, vd=self.safe_rd(), vs2=4, rs1=10, vm_bit=1,
            vs2_data=[random.randint(0, mask)],
            vd_data=placeholder_vd,
        )]

    # ----- Custom Coverpoints (narrowing shift/clip vd-vs2 overlap) -----

    def gen_cp_custom(self) -> List[TestCase]:
        """Cover cp_custom: vdOverlapBtmVs2 for narrowing shift/clip instructions.

        Generates test cases where vd == vs2 with proper alignment for each
        LMUL, satisfying the cp_custom_vdOverlapBtmVs2 and
        cp_custom_allVdOverlapBtmVs2 cross coverpoints in SVH."""
        variant = self.spec.get_cp_variant("cp_custom")
        if not variant or not variant.startswith("shift_w"):
            return []

        cases = []
        # LMUL 1/2/4 with corresponding vs2 alignment requirement (2*LMUL)
        lmul_align_pairs = [
            (LMUL_M1, 2),
            (LMUL_M2, 4),
            (LMUL_M4, 8),
        ]

        for sew_idx in self.spec.supported_sew:
            for lmul, align in lmul_align_pairs:
                cfg = VectorConfig(sew=sew_idx, lmul=lmul, vl=1)
                if not cfg.is_legal(self.vlenb):
                    continue
                # Generate vd=vs2=reg for each aligned register, skip v0
                for reg in range(align, 32, align):
                    rs1 = SAFE_GPRS[0] if reg != SAFE_GPRS[0] else SAFE_GPRS[1]
                    cases.append(self.builder.build(
                        cfg, vd=reg, vs2=reg, rs1=rs1, vm_bit=1,
                    ))
        return cases
