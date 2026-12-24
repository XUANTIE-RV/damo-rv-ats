"""Shared constants for every instruction family: opcode/funct3 encodings,
SEW/LMUL tables, CSV operand-type classification and register width rules."""


# ============================================================================
# Constants
# ============================================================================

OPIVV = 0x0
OPIVX = 0x4
OPIVI = 0x3
OPMVV = 0x2
OPMVX = 0x6
OPFVV = 0x1
OPFVF = 0x5
OPCODE_VECTOR = 0x57

LMUL_M1 = 0
LMUL_M2 = 1
LMUL_M4 = 2
LMUL_M8 = 3
LMUL_MF8 = 5
LMUL_MF4 = 6
LMUL_MF2 = 7

SEW_E8 = 0
SEW_E16 = 1
SEW_E32 = 2
SEW_E64 = 3

ALL_SEW = [SEW_E8, SEW_E16, SEW_E32, SEW_E64]
ALL_LMUL = [LMUL_M1, LMUL_M2, LMUL_M4, LMUL_M8, LMUL_MF8, LMUL_MF4, LMUL_MF2]

LMUL_NAMES = {
    LMUL_M1: "m1", LMUL_M2: "m2", LMUL_M4: "m4", LMUL_M8: "m8",
    LMUL_MF8: "mf8", LMUL_MF4: "mf4", LMUL_MF2: "mf2",
}

SEW_NAMES = {
    "e8": SEW_E8, "e16": SEW_E16, "e32": SEW_E32, "e64": SEW_E64,
}


# ---------------------------------------------------------------------------
# Operand classification keyed by the CSV "Type" column.
#
# Derived from what each instruction's test .cpp actually pulls out of the DATA
# block: a scalar source is emitted under key "rs1" (GPR = full 64-bit value,
# FPR = SEW-width float bit pattern), a vector source under "vs1", an immediate
# carries no DATA key (it lives in the instruction encoding), and a scalar
# destination is emitted under key "rd". Types whose instructions take no
# vs1/rs1/imm source (unary ops such as vfsqrt.v / vzext.vf2 / vbrev.v /
# vmv1r.v / vid.v) are intentionally absent from every source set; their fixed
# vs1/vs2 selectors come from FIXED_RS1_MAP / FIXED_VS2_MAP.
# ---------------------------------------------------------------------------
# Types with a scalar GPR source (rs1 field holds an integer register)
SCALAR_SRC_TYPES = {
    "MVX", "MVXC", "MVXM",
    "VVX", "VVXM", "VVXP", "VVXP_DOWN", "VVX_ACC", "VVX_SAT",
    "VWX", "WVX", "WVX_ACC", "WWX",
    "VMVSX", "VMVVX",
}
# Types with a scalar FPR source (rs1 field holds a float register, SEW-width)
# The matrix carries two spellings for the same operand shape: the newer names
# are paired with the older ones below, and both are accepted because rows of
# COVERPOINTS/Vf.csv still use either.  Each pairing was taken from what the
# test case consumes (vop_inst_fields RegClass::Float on rs1 plus
# register_type_with_random<..>("rs1")):
#   FVF     -> FVMVSF (vfmv.s.f), FVMVVF (vfmv.v.f)
#   FVVF    -> FVVFP (vfslide1up.vf), FVVFP_DOWN (vfslide1down.vf)
#   FWWFM   -> FWWF (vfwadd.wf / vfwsub.wf)
FP_SCALAR_SRC_TYPES = {
    "FMVF", "FVF", "FVVF", "FVVFM", "FVVF_ACC",
    "FWVF", "FWVF_ACC", "FWWFM",
    "FVMVSF", "FVMVVF", "FVVFP", "FVVFP_DOWN", "FWWF",
}
# Types where the FPR source sits in the vs1 position (FMA-like). Unused by the
# current CSVs (FP fused-multiply-add .vf forms are FVVF_ACC / rs1); retained
# so build()/desc_string() keep handling the category.
VFVM_TYPE = {"VFVM"}
# Types with a vector vs1 source
# Newer spellings of the same shape (vs1 is RegClass::Vector and the test case
# registers/consumes "vs1"):
#   FVVSR   -> FVVSRU (vfredusum.vs)
#   FWVWSR  -> FWVWSRU (vfwredusum.vs)
#   FWWVM   -> FWWV (vfwadd.wv / vfwsub.wv)
# The two-operand cryptography Types (VV_EGS4 for the AES / SM4 round and the
# GF(2^128) multiply forms, VS_EGS4 for the scalar-element-group broadcast
# forms) are deliberately absent: their bits[19:15] are a fixed operation
# selector rather than a register, so they are registered as source-less by the
# cryptography family instead.
VECTOR_SRC1_TYPES = {
    "MMM", "MVV", "MVVC", "MVVM",
    "VVV", "VVVM", "VVVP", "VVVP_EI16", "VVV_ACC", "VVV_SAT", "VVSR",
    "VWV", "WVV", "WVV_ACC", "WVWSR", "WWV",
    "VCOMPRESS", "VMVVV",
    "FMVV", "FVVV", "FVVV_ACC", "FVVSR", "FVVSRU",
    "FWVV", "FWVV_ACC", "FWVWSR", "FWVWSRU", "FWWVM", "FWWV",
    # Vector cryptography three-operand forms (Zvkg / Zvknh[ab] / Zvksh): vs1
    # is a vector operand holding whole element groups, registered under the
    # "vs1" DATA key with the same element count as vd and vs2
    # (common/v_crypto_common.h crypto_per_run_vd_vs2_vs1).
    #   VVV_EGS4      vghsh.vv
    #   VVV_SHA_EGS4  vsha2ms.vv / vsha2ch.vv / vsha2cl.vv
    #   VVV_SM_EGS8   vsm3me.vv
    "VVV_EGS4", "VVV_SHA_EGS4", "VVV_SM_EGS8",
}
# VVVP_EI16 is the vrgatherei16.vv form: the index operand is a vector in vs1
# with EEW=16 regardless of SEW, so it needs the "vs1" DATA key exactly like
# VVVP does (the test case reads it as a 16-bit element type).
# Types with an immediate source (encoded in the instruction, no DATA key).
# VVIU6: 6-bit unsigned immediate (vror.vi); VVIU/VWI/WVI: 5-bit unsigned;
# the remaining .vi/.wi forms take a signed 5-bit immediate.
IMM_SRC_TYPES = {
    "MVI", "MVIC", "MVIM",
    "VVI", "VVIM", "VVIP", "VVIP_DOWN", "VVIU", "VVIU6", "VVI_SAT",
    "VWI", "WVI", "VMVVI",
    # Vector cryptography round-number forms: bits[19:15] hold a 5-bit
    # unsigned immediate the test source names "uimm", and no DATA key is
    # registered for it (the value lives in the instruction word).
    #   VVI_EGS4     vaeskf1.vi / vaeskf2.vi / vsm4k.vi
    #   VVI_SM_EGS8  vsm3c.vi
    "VVI_EGS4", "VVI_SM_EGS8",
}
# Types with a scalar GPR destination (rd)
SCALAR_DST_TYPES = {"VMVXS", "XV"}
# Types with a scalar FPR destination (fd; emitted under the "rd" DATA key)
# FVMVFS is the newer spelling of FFV (vfmv.f.s: rd is RegClass::Float).
FP_SCALAR_DST_TYPES = {"FFV", "FVMVFS"}
# NOTE: Masking capability is CSV-driven, not type-driven. An instruction that
# cannot be masked (vm must be 1, e.g. vmv.v.v / vmv1r.v / vfmv.v.f / vmv.x.s)
# is marked with a 'nomask' variant in the CSV (see InstructionSpec.is_nomask);
# every other instruction derives its masking coverage from the cp_masking_edges
# and cr_vtype_agnostic columns. (The former type-based NO_MASK_TYPES set wrongly
# forced vm=1 for maskable types such as VVV/VVX/VVI/VV/XV.)

# Suffixes where vs2 operand is double-width (2*SEW). "wf" is the FP widening
# .w form (vfwadd.wf / vfwsub.wf); it also triggers the funct6 +4 offset that
# .w variants use relative to their .vv/.vf base encoding.
WIDE_VS2_SUFFIXES = {"wv", "wx", "wi", "wf"}
# Instruction base names that are widening (vd is 2*SEW)
WIDENING_BASES = {
    "vwadd", "vwaddu", "vwsub", "vwsubu",
    "vwmul", "vwmulu", "vwmulsu",
    "vwmacc", "vwmaccu", "vwmaccsu", "vwmaccus",
    "vwredsum", "vwredsumu",
    # FP widening
    "vfwadd", "vfwsub", "vfwmul",
    "vfwmacc", "vfwnmacc", "vfwmsac", "vfwnmsac",
    "vfwredusum", "vfwredosum",
    "vfwcvt",
    # Zvfbfmin / Zvfbfwma (BF16 widening: vd is FP32, i.e. 2*SEW)
    "vfwcvtbf16", "vfwmaccbf16",
    # Zvbb widening shift (vd is 2*SEW)
    "vwsll",
}
# Instruction base names that are narrowing (vs2 is 2*SEW, vd is SEW)
NARROWING_BASES = {
    "vnsrl", "vnsra", "vnclipu", "vnclip",
    # FP narrowing
    "vfncvt",
    # Zvfbfmin (BF16 narrowing: vs2 is FP32, i.e. 2*SEW)
    "vfncvtbf16",
}
# Base names whose .w suffix variants (wv/wx/wi) use funct6 + 4
# relative to the non-.w variant (vv/vx).
# Per RISC-V V spec, these .w variants have distinct funct6 encodings.
FUNCT6_W_OFFSET_BASES = {
    "vwadd", "vwaddu", "vwsub", "vwsubu",
    "vnsrl", "vnsra",
    # FP widening .w variants
    "vfwadd", "vfwsub",
}

# Safe GPRs for rs1 (avoid x0/ra/sp/gp/tp/s0/t3-t6)
UNSAFE_GPRS = {0, 1, 2, 3, 4, 8, 28, 29, 30, 31}
SAFE_GPRS = sorted([r for r in range(32) if r not in UNSAFE_GPRS])
