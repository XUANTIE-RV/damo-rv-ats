"""Load/store family (Vls.csv).

A load/store case does not describe arithmetic operands: it describes a memory
image plus the register group that receives it (load) or supplies it (store).
So the DATA keys, their element widths and their lengths all follow from the
addressing form - unit-stride, strided, indexed, segment, whole-register or mask
- and from the EMUL of the register group, not from an operand-type table.

The lengths here mirror what each test case registers before recording, so a
generated case replays with exactly the buffer sizes the golden model expects.
"""

import os
import random
import re
from dataclasses import dataclass
from functools import lru_cache
from typing import Dict, List, Optional, Set

from ..case import TestCase
from ..consts import (
    LMUL_M1, LMUL_M2, LMUL_M4, LMUL_M8, LMUL_MF2, LMUL_MF4, LMUL_MF8,
    SEW_E8, SEW_E16, SEW_E32, SEW_E64,
)
from ..edges import EdgeValues
from ..spec import InstructionSpec
from ..vtype import VectorConfig
from .base import (
    ASM_COUNT_NOTE, STD_VEC_NOTE, ColumnNote, Family, FamilyTables, GAP,
    INCIDENTAL,
)

# width field encoding (bits[14:12])
_WIDTH_CODE = {8: 0, 16: 5, 32: 6, 64: 7}
# signed LMUL exponent per vtype encoding
_LMUL_SIGNED = {LMUL_M1: 0, LMUL_M2: 1, LMUL_M4: 2, LMUL_M8: 3,
                LMUL_MF8: -3, LMUL_MF4: -2, LMUL_MF2: -1}
_SEW_BITS = {SEW_E8: 8, SEW_E16: 16, SEW_E32: 32, SEW_E64: 64}

# GPRs the framework's CSR helpers and context save clobber; rs1/rs2 must avoid
# them, and x0 cannot hold a base address.
_SAFE_GPRS = [8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23,
              24, 25, 26, 27]

_MEM_BUF_BYTES = 65536

# The indexed forms do not share one memory-image size: each case picks its own
# (256, 4096, 65536 or a local MEM_BUF_BYTES) and its own index-array length.
# Read those constants from the case source so the generated image always covers
# exactly the range the golden model compares.
_REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__),
                                         "..", "..", ".."))
_LS_DIR = os.path.join(_REPO_ROOT, "vector.ldst")


def _eval_expr(expr: str, env: Dict[str, int]) -> int:
    """Evaluate a sizing expression taken from a case source."""
    e = expr
    for ty, n in (("uint8_t", 1), ("uint16_t", 2), ("uint32_t", 4),
                  ("uint64_t", 8)):
        e = e.replace(f"sizeof({ty})", str(n))
    e = e.replace("sizeof(Td)", "sew_bytes").replace("sizeof(Tidx)",
                                                      "idx_sew_bytes")
    e = re.sub(r"\s+", " ", e).strip()
    if not re.fullmatch(r"[A-Za-z0-9_ +\-*/()]+", e):
        raise ValueError(f"unsupported sizing expression: {expr!r}")
    return int(eval(e, {"__builtins__": {}}, env))  # noqa: S307 - repo source


@lru_cache(maxsize=None)
def _index_model(name: str) -> Dict[str, object]:
    """Per-case memory-image and index-array sizing for an indexed access."""
    path = os.path.join(_LS_DIR, name + ".cpp")
    src = open(path).read()

    def const(pat, default=None):
        m = re.search(pat, src)
        return m.group(1) if m else default

    mem_expr = const(r"mem_size\s*=\s*([^;]+);")
    if mem_expr is None:
        raise ValueError(f"{name}: no mem_size definition")
    return {
        "mem_expr": re.sub(r"\s+", " ", mem_expr).strip(),
        "buf": int(const(r"MEM_BUF_BYTES\s*=\s*(\d+)", "0")),
        "max_index": int(const(r"max_index_val\s*=\s*(\d+)", "0")),
        "nf": int(const(r"NFIELDS\s*=\s*(\d+)", "1")),
        "vs2_expr": const(
            r'map_reg_value\["vs2"\]\s*=\s*\n?\s*std::vector<uint64_t>\(([^)]*)\)',
            "idx_bytes"),
    }


@dataclass
class LsForm:
    """Addressing form parsed from the instruction name."""
    name: str
    load: bool
    kind: str          # unit / strided / indexed / whole / mask
    seg: bool
    ff: bool
    ordered: bool
    nf: int            # number of fields (register groups for whole-reg)
    eew: int           # encoded data element width; 0 = follow vtype SEW
    idx_eew: int       # encoded index element width (indexed only)
    vm_fixed: bool     # whole-register and mask forms are always unmasked

    @property
    def data_eew(self) -> int:
        """Element width of the data register group at a given SEW."""
        return self.eew

    def reg_key(self, field: int = 0) -> str:
        base = "vd" if self.load else "vs3"
        return f"{base}_f{field}" if self.seg else base

    @property
    def mem_key(self) -> str:
        return "mem_data" if self.load else "mem_result"


def parse_form(name: str) -> LsForm:
    """Parse the addressing form out of a load/store mnemonic."""
    seg = "seg" in name
    ff = name.endswith("ff.v")
    nf = 1
    m = re.search(r"seg(\d+)", name)
    if m:
        nf = int(m.group(1))

    # whole register: vl1re8.v .. vl8re64.v / vs1r.v .. vs8r.v
    m = re.match(r"^vl(\d+)re(\d+)\.v$", name)
    if m:
        return LsForm(name, True, "whole", False, False, False,
                      int(m.group(1)), int(m.group(2)), 0, True)
    m = re.match(r"^vs(\d+)r\.v$", name)
    if m:
        return LsForm(name, False, "whole", False, False, False,
                      int(m.group(1)), 8, 0, True)
    if name in ("vlm.v", "vsm.v"):
        return LsForm(name, name == "vlm.v", "mask", False, False, False,
                      1, 8, 0, True)

    load = name.startswith("vl")
    if seg:
        if re.match(r"^v[ls][ou]xseg", name):
            kind, ordered = "indexed", "o" in name[2:4]
        elif re.match(r"^v[ls]sseg", name):
            kind, ordered = "strided", False
        else:
            kind, ordered = "unit", False
    elif re.match(r"^v[ls][ou]xei", name):
        kind, ordered = "indexed", "o" in name[2:4]
    elif re.match(r"^v[ls]se", name):
        kind, ordered = "strided", False
    else:
        kind, ordered = "unit", False

    eew, idx_eew = 0, 0
    m = re.search(r"ei(\d+)\.v$", name)
    if m:
        idx_eew = int(m.group(1))
    m = re.search(r"e(\d+)(ff)?\.v$", name)
    if m and kind != "indexed":
        eew = int(m.group(1))
    if kind == "whole":
        eew = eew or 8
    return LsForm(name, load, kind, seg, ff, ordered, nf, eew, idx_eew, False)


def emul_signed(eew_bits: int, cfg: VectorConfig) -> int:
    """EMUL exponent of a register group holding elements of eew_bits."""
    eew_sew = {8: 0, 16: 1, 32: 2, 64: 3}[eew_bits]
    return eew_sew - cfg.sew + _LMUL_SIGNED[cfg.lmul]


def group_bytes(vlenb: int, eew_bits: int, cfg: VectorConfig) -> Optional[int]:
    """Bytes in one register group, or None when EMUL is out of range."""
    e = emul_signed(eew_bits, cfg)
    if e < -3 or e > 3:
        return None
    return vlenb << e if e >= 0 else vlenb >> -e


def _is_align(vd: int, emul_enc: int) -> bool:
    return emul_enc > 4 or vd % (1 << emul_enc) == 0


def legal_vd(vd: int, cfg: VectorConfig, form: LsForm,
             data_eew: int) -> bool:
    """Mirror vext_check_load/vext_check_store for the data register group."""
    e = emul_signed(data_eew, cfg)
    if e < -3 or e > 3:
        return False
    enc = e if e >= 0 else e + 8
    size = (form.nf << enc) if enc < 4 else form.nf
    if size > 8 or vd + size > 32:
        return False
    if not _is_align(vd, enc):
        return False
    # A masked access may not write v0 (the mask register).
    return True


class LsEncoder:
    """Encoding for one load/store instruction.

    The field layout is the one every vector.ldst case declares:
    nf[31:29] mew[28] mop[27:26] vm[25] lumop/sumop/rs2/vs2[24:20]
    rs1[19:15] width[14:12] vd/vs3[11:7] opcode[6:0].
    """

    def __init__(self, inst_name: str, tables: FamilyTables):
        self.full_name = inst_name
        parts = inst_name.rsplit(".", 1)
        self.base_name = parts[0]
        self.suffix = parts[1] if len(parts) > 1 else "v"
        self.tables = tables
        self.form = parse_form(inst_name)
        self.funct = 0
        self.vm_must_be_zero = False

    def encode(self, cfg: VectorConfig, vd: int, rs1: int, vm: int,
               rs2: int = 0, vs2: int = 0) -> int:
        f = self.form
        opcode = 0x07 if f.load else 0x27
        if f.kind == "indexed":
            mop = 3 if f.ordered else 1
        elif f.kind == "strided":
            mop = 2
        else:
            mop = 0
        if f.kind == "whole":
            mid = 8
        elif f.kind == "mask":
            mid = 11
        elif f.ff:
            mid = 16
        elif f.kind == "strided":
            mid = rs2
        elif f.kind == "indexed":
            mid = vs2
        else:
            mid = 0
        if f.kind == "indexed":
            width = _WIDTH_CODE[f.idx_eew]
        elif f.kind == "mask":
            width = 0
        else:
            width = _WIDTH_CODE[f.eew]
        return ((f.nf - 1) << 29) | (mop << 26) | (vm << 25) | (mid << 20) | \
               (rs1 << 15) | (width << 12) | (vd << 7) | opcode

    def desc_string(self, inst: int) -> str:
        f = self.form
        mid_name = ("rs2" if f.kind == "strided" else
                    "vs2" if f.kind == "indexed" else
                    "lumop" if f.load else "sumop")
        dst_name = "vd" if f.load else "vs3"
        vals = [("nf", (inst >> 29) & 7), ("mew", (inst >> 28) & 1),
                ("mop", (inst >> 26) & 3), ("vm", (inst >> 25) & 1),
                (mid_name, (inst >> 20) & 31), ("rs1", (inst >> 15) & 31),
                ("width", (inst >> 12) & 7), (dst_name, (inst >> 7) & 31),
                ("opcode", inst & 0x7F)]
        return "".join(f"{n}={v}," for n, v in vals)


def _rand_elems(count: int, bits: int) -> List[str]:
    mask = (1 << bits) - 1
    return [hex(random.randint(0, mask)) for _ in range(max(count, 0))]


class LsBuilder:
    """Assemble the DATA/CSR/INST/DESC of one load/store case."""

    def __init__(self, encoder: LsEncoder, vlenb: int, inst_type: str,
                 suffix: str = "", base_name: str = "", no_mask: bool = False):
        self.enc = encoder
        self.form = encoder.form
        self.vlenb = vlenb
        self.inst_type = inst_type
        self.no_mask = no_mask or self.form.vm_fixed

    def data_eew(self, cfg: VectorConfig) -> int:
        f = self.form
        if f.kind == "indexed":
            return _SEW_BITS[cfg.sew]
        if f.kind == "mask":
            return 8
        return f.eew or _SEW_BITS[cfg.sew]

    def _index_env(self, cfg: VectorConfig, model: Dict[str, object],
                   idx_gb: int) -> Dict[str, int]:
        idx_sew_bytes = self.form.idx_eew // 8
        return {
            "sew_bytes": self.data_eew(cfg) // 8,
            "idx_sew_bytes": idx_sew_bytes,
            "idx_bytes": idx_gb,
            "idx_vl": idx_gb // idx_sew_bytes,
            "NFIELDS": model["nf"],
            "MEM_BUF_BYTES": model["buf"],
            "max_index_val": model["max_index"],
            "vlenb": self.vlenb,
        }

    def image_bytes(self, cfg: VectorConfig) -> int:
        """Bytes of memory image one case of this instruction carries."""
        f = self.form
        if f.kind == "indexed":
            idx_gb = group_bytes(self.vlenb, f.idx_eew, cfg)
            if idx_gb is None:
                return 0
            model = _index_model(f.name)
            return _eval_expr(model["mem_expr"],
                              self._index_env(cfg, model, idx_gb))
        if f.seg and f.kind == "strided":
            return _MEM_BUF_BYTES
        return 0

    def build(self, cfg: VectorConfig, vd: int, rs1: int, vm_bit: int = 1,
              rs2: int = 0, vs2: int = 0,
              mem_values: Optional[List[int]] = None,
              reg_values: Optional[List[int]] = None,
              idx_values: Optional[List[int]] = None,
              stride: Optional[int] = None) -> Optional[TestCase]:
        f = self.form
        deew = self.data_eew(cfg)
        gb = group_bytes(self.vlenb, deew, cfg)
        if gb is None:
            return None
        if not legal_vd(vd, cfg, f, deew):
            return None
        if vm_bit == 0 and vd == 0 and f.kind not in ("whole", "mask"):
            return None
        if f.kind == "strided" and rs1 == rs2:
            return None

        data: Dict[str, List[str]] = {}
        eew_bytes = deew // 8
        vl = cfg.vl

        if f.kind == "whole":
            nregs = f.nf
            total = nregs * self.vlenb
            evl = nregs * (self.vlenb * 8 // deew)
            if f.load:
                data["mem_data"] = _rand_elems(evl, deew) if mem_values is None \
                    else [hex(v) for v in mem_values]
                data["vd"] = _rand_elems(total, 8)
            else:
                data["mem_result"] = _rand_elems(evl, 8)
                data["vs3"] = _rand_elems(total, 8) if reg_values is None \
                    else [hex(v) for v in reg_values]
        elif f.kind == "mask":
            evl = (vl + 7) // 8
            data[f.mem_key] = _rand_elems(evl, 8)
            data["vd" if f.load else "vs3"] = _rand_elems(self.vlenb, 8)
        elif f.kind == "indexed":
            model = _index_model(f.name)
            sew_bytes = eew_bytes
            idx_gb = group_bytes(self.vlenb, f.idx_eew, cfg)
            if idx_gb is None:
                return None
            env = self._index_env(cfg, model, idx_gb)
            mem_size = _eval_expr(model["mem_expr"], env)
            nidx = _eval_expr(model["vs2_expr"], env)
            data[f.mem_key] = _rand_elems(mem_size, 8)
            if idx_values is None:
                max_off = mem_size - f.nf * sew_bytes
                aligned = (max_off // sew_bytes) * sew_bytes
                idx_values = [random.randint(0, aligned // sew_bytes) * sew_bytes
                              for _ in range(nidx)]
            data["vs2"] = [hex(v) for v in idx_values]
            nreg = gb // sew_bytes
            for i in range(f.nf):
                vals = reg_values if reg_values is not None else None
                data[f.reg_key(i)] = (_rand_elems(nreg, deew) if vals is None
                                      else [hex(v) for v in vals])
        elif f.kind == "strided":
            if f.seg:
                data[f.mem_key] = _rand_elems(_MEM_BUF_BYTES, 8)
                sv = stride if stride is not None else eew_bytes
                data["stride_value"] = [hex(sv & 0xFFFFFFFFFFFFFFFF)]
            else:
                # The stride reaches the DUT through rs2; the recorded
                # rs1_data field is not serialised, so replay runs stride 0.
                # Size the image for a plausible stride so both work.
                sv = stride if stride is not None else eew_bytes
                mem_size = 1 if vl == 0 else sv * (vl - 1) + eew_bytes
                data[f.mem_key] = _rand_elems(mem_size, 8)
            nreg = gb // eew_bytes
            for i in range(f.nf):
                data[f.reg_key(i)] = (_rand_elems(nreg, deew)
                                      if reg_values is None
                                      else [hex(v) for v in reg_values])
        else:  # unit stride, with or without segments, with or without ff
            count = vl * f.nf
            if mem_values is None:
                data[f.mem_key] = _rand_elems(count, deew)
            else:
                data[f.mem_key] = [hex(v) for v in mem_values]
            nreg = gb // eew_bytes
            for i in range(f.nf):
                data[f.reg_key(i)] = (_rand_elems(nreg, deew)
                                      if reg_values is None
                                      else [hex(v) for v in reg_values])

        if vm_bit == 0 and not self.no_mask:
            data["vm"] = _rand_elems(self.vlenb, 8)

        vm_enc = 1 if self.form.vm_fixed else vm_bit
        inst = self.enc.encode(cfg, vd, rs1, vm_enc, rs2=rs2, vs2=vs2)
        return TestCase(csr=cfg.to_csr_dict(), data=data, inst=hex(inst),
                        desc=self.enc.desc_string(inst))


class VlsCoverpointGenerators:
    """Coverpoint generators for the load/store matrix.

    Only the columns whose stimulus is a well-formed access are generated here;
    the fault-injection and overlap columns need scenarios the replay harness
    cannot express and stay registered as gaps.
    """

    def __init__(self, spec: InstructionSpec, encoder: LsEncoder,
                 builder: LsBuilder, vlenb: int, default_sew: int = SEW_E8):
        self.spec = spec
        self.encoder = encoder
        self.builder = builder
        self.form = encoder.form
        self.vlenb = vlenb
        self.default_sew = default_sew

    # ----- helpers -----

    @property
    def _big_image(self) -> bool:
        """Forms whose case carries a large memory image: the strided segments
        address a 64 KiB buffer from its midpoint, and most indexed segments use
        an 8 KiB one.  Sweeping them at the density of the other forms would
        produce gigabytes of data, so their case count is budgeted."""
        probe = VectorConfig(sew=SEW_E8, lmul=LMUL_M1, vl=1)
        return self.builder.image_bytes(probe) >= 8192

    def _budget(self, items, n):
        items = list(items)
        if not self._big_image:
            return items
        probe = VectorConfig(sew=SEW_E8, lmul=LMUL_M1, vl=1)
        if self.builder.image_bytes(probe) >= 65536:
            n = max(1, n // 2)
        return items[:n]

    def _sews(self) -> List[int]:
        sews = list(self.spec.supported_sew) or [self.default_sew]
        if not self._big_image:
            return sews
        # A wide segment at a narrow SEW can need more than 8 registers, so
        # pick the first SEW where the form is legal at all.
        for s in sews:
            if self._vd_candidates(self._cfg(s)):
                return [s]
        return sews[:1]

    def _cfg(self, sew: int, lmul: int = LMUL_M1,
             vl: Optional[int] = None) -> VectorConfig:
        c = VectorConfig(sew=sew, lmul=lmul, vl=1)
        if vl is None:
            vl = c.vlmax(self.vlenb)
        c.vl = vl
        return c

    def _vd_candidates(self, cfg: VectorConfig) -> List[int]:
        deew = self.builder.data_eew(cfg)
        e = emul_signed(deew, cfg)
        if e < -3 or e > 3:
            return []
        enc = e if e >= 0 else e + 8
        step = (1 << enc) if enc < 4 else 1
        size = (self.form.nf << enc) if enc < 4 else self.form.nf
        if size > 8:
            return []
        return [v for v in range(0, 32 - size + 1, step)
                if legal_vd(v, cfg, self.form, deew)]

    def _emit(self, cfg, vd, rs1, vm=1, rs2=0, vs2=0, **kw):
        return self.builder.build(cfg, vd, rs1, vm_bit=vm, rs2=rs2, vs2=vs2,
                                  **kw)

    # ----- register coverage -----

    def gen_cp_vd(self) -> List[TestCase]:
        if not self.form.load:
            return []
        return self._reg_sweep("vd")

    def gen_cp_vs3(self) -> List[TestCase]:
        if self.form.load:
            return []
        return self._reg_sweep("vs3")

    def _reg_sweep(self, which: str) -> List[TestCase]:
        cases = []
        for sew in self._sews():
            cfg = self._cfg(sew)
            for vd in self._budget(self._vd_candidates(cfg), 2):
                if self.form.kind == "indexed":
                    vs2 = 8 if vd != 8 else 12
                    c = self._emit(cfg, vd, 10, vs2=vs2)
                elif self.form.kind == "strided":
                    c = self._emit(cfg, vd, 10, rs2=11)
                else:
                    c = self._emit(cfg, vd, 10)
                if c is not None:
                    cases.append(c)
        return cases

    def gen_cp_rs1(self) -> List[TestCase]:
        cases = []
        for sew in self._sews():
            cfg = self._cfg(sew)
            vds = self._vd_candidates(cfg)
            if not vds:
                continue
            for gpr in self._budget(_SAFE_GPRS, 2):
                rs2 = 11 if self.form.kind == "strided" else 0
                vs2 = 8 if self.form.kind == "indexed" else 0
                c = self._emit(cfg, vds[0], gpr, rs2=rs2, vs2=vs2)
                if c is not None:
                    cases.append(c)
        return cases

    def gen_cp_rs2(self) -> List[TestCase]:
        if self.form.kind != "strided":
            return []
        cases = []
        for sew in self._sews():
            cfg = self._cfg(sew)
            vds = self._vd_candidates(cfg)
            if not vds:
                continue
            for gpr in self._budget(_SAFE_GPRS, 2):
                if gpr == 10:
                    continue
                c = self._emit(cfg, vds[0], 10, rs2=gpr)
                if c is not None:
                    cases.append(c)
        return cases

    def gen_cp_vs2(self) -> List[TestCase]:
        if self.form.kind != "indexed":
            return []
        cases = []
        for sew in self._sews():
            cfg = self._cfg(sew)
            vds = self._vd_candidates(cfg)
            if not vds:
                continue
            idx_gb = group_bytes(self.vlenb, self.form.idx_eew, cfg)
            if idx_gb is None:
                continue
            e = emul_signed(self.form.idx_eew, cfg)
            enc = e if e >= 0 else e + 8
            step = (1 << enc) if enc < 4 else 1
            for vs2 in range(0, 32, step):
                if vs2 in vds[:1]:
                    continue
                c = self._emit(cfg, vds[0], 10, vs2=vs2)
                if c is not None:
                    cases.append(c)
        return cases

    # ----- configuration coverage -----

    def gen_cr_vl_lmul(self) -> List[TestCase]:
        cases = []
        for sew in self._sews():
            for lmul in self._budget((LMUL_MF8, LMUL_MF4, LMUL_MF2, LMUL_M1,
                                      LMUL_M2, LMUL_M4, LMUL_M8), 2):
                cfg = VectorConfig(sew=sew, lmul=lmul, vl=1)
                if not cfg.is_legal(self.vlenb):
                    continue
                vlmax = cfg.vlmax(self.vlenb)
                if vlmax < 1:
                    continue
                for vl in self._budget(sorted({1, vlmax, max(1, vlmax // 2)}), 1):
                    c = VectorConfig(sew=sew, lmul=lmul, vl=vl,
                                     vta=random.randint(0, 1),
                                     vma=random.randint(0, 1))
                    vds = self._vd_candidates(c)
                    if not vds:
                        continue
                    vm = random.randint(0, 1)
                    if self.form.vm_fixed:
                        vm = 1
                    got = self._emit(c, vds[0], 10, vm=vm,
                                     rs2=11 if self.form.kind == "strided" else 0,
                                     vs2=8 if self.form.kind == "indexed" else 0)
                    if got is not None:
                        cases.append(got)
        return cases

    def gen_cr_vtype_agnostic(self) -> List[TestCase]:
        cases = []
        for sew in self._sews():
            for lmul in self._budget((LMUL_M1, LMUL_M2, LMUL_M4), 1):
                for vta in self._budget((0, 1), 1):
                    for vma in self._budget((0, 1), 1):
                        cfg = VectorConfig(sew=sew, lmul=lmul, vl=1,
                                           vta=vta, vma=vma)
                        if not cfg.is_legal(self.vlenb):
                            continue
                        vlmax = cfg.vlmax(self.vlenb)
                        cfg.vl = max(1, vlmax - 1)
                        vds = self._vd_candidates(cfg)
                        if not vds:
                            continue
                        got = self._emit(cfg, vds[0], 10,
                                         rs2=11 if self.form.kind == "strided" else 0,
                                         vs2=8 if self.form.kind == "indexed" else 0)
                        if got is not None:
                            cases.append(got)
        return cases

    def gen_cp_vl_0(self) -> List[TestCase]:
        cases = []
        for sew in self._sews():
            cfg = VectorConfig(sew=sew, lmul=LMUL_M1, vl=0)
            vds = self._vd_candidates(cfg)
            if not vds:
                continue
            got = self._emit(cfg, vds[0], 10,
                             rs2=11 if self.form.kind == "strided" else 0,
                             vs2=8 if self.form.kind == "indexed" else 0)
            if got is not None:
                cases.append(got)
        return cases

    def gen_cp_masking_edges(self) -> List[TestCase]:
        if self.form.vm_fixed:
            return []
        cases = []
        patterns = [0x00, 0xFF, 0x55, 0xAA, 0x01]
        for sew in self._sews():
            cfg = self._cfg(sew)
            vds = [v for v in self._vd_candidates(cfg) if v != 0]
            if not vds:
                continue
            for vma in self._budget((0, 1), 1):
                for pat in self._budget(patterns, 2):
                    c = VectorConfig(sew=sew, lmul=cfg.lmul, vl=cfg.vl,
                                     vma=vma, vta=cfg.vta)
                    vm_bytes = [hex(pat)] * self.vlenb
                    got = self.builder.build(
                        c, vds[0], 10, vm_bit=0,
                        rs2=11 if self.form.kind == "strided" else 0,
                        vs2=8 if self.form.kind == "indexed" else 0)
                    if got is None:
                        continue
                    got.data["vm"] = vm_bytes
                    cases.append(got)
        return cases


# Columns that need a scenario the replay harness cannot express: a faulting
# page for fault-only-first, an illegal vtype for the vill cross, or a
# deliberately overlapping index/destination group.
_LS_GAPS = [
    ("cp_custom_vwholeRegLS_vill",
     "needs an illegal vtype, which the replay path never programs"),
    ("cp_custom_vwholeRegLS_lmul",
     "whole-register accesses ignore vtype LMUL; needs the nf traversal"),
    ("cp_custom_maskLS", "needs the mask-load/store specific vl traversal"),
    ("cp_custom_ls_indexed_truncated",
     "needs an index value truncated to the memory image"),
    ("cp_custom_ffLS_update_vl",
     "needs a faulting element so the DUT writes back a truncated vl"),
    ("cp_custom_indexed_emul_data_only",
     "needs the index EMUL versus data EMUL cross"),
    ("cp_custom_ffLS", "needs a faulting page for fault-only-first"),
    ("cp_custom_indexed_overlap",
     "needs a legal index/destination overlap scenario"),
    ("cp_custom_ordered_index_overlap",
     "needs an ordered-index overlap scenario"),
    ("cmp_vd_vs2", "index/destination overlap is constrained; see the custom "
                   "overlap columns"),
    ("cmp_vs3_vs2", "index/source overlap is constrained; see the custom "
                    "overlap columns"),
    ("cp_vs2_edges", "index edge values must stay inside the memory image"),
    ("cp_rs2_edges", "the stride is carried in rs1_data, which the framework "
                     "does not serialise across record/replay"),
]

COLUMN_NOTES: List[ColumnNote] = [
    ASM_COUNT_NOTE,
    STD_VEC_NOTE,
] + [ColumnNote(column=c, kind=GAP, reason=r) for c, r in _LS_GAPS]

FAMILY = Family(
    name="vls",
    csv_names=["Vls.csv"],
    tables=FamilyTables(),
    generator_class=VlsCoverpointGenerators,
    encoder_class=LsEncoder,
    builder_class=LsBuilder,
    default_sew=SEW_E8,
    implemented=True,
    column_notes=COLUMN_NOTES,
    no_source_types={
        "VLUS", "VSUS", "VLSFF", "VLS", "VSS", "VLOX", "VLUX", "VSOX", "VSUX",
        "VLR", "VSR", "VLM", "VSM", "VLSEG", "VSSEG", "VLSEGFF", "VLSSEG",
        "VSSSEG", "VLOXSEG", "VLUXSEG", "VSOXSEG", "VSUXSEG",
    },
)
