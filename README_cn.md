# DAMO-RV-ATS

[English](README_en.md) | **中文**

`DAMO-RV-ATS` 是面向 RISC-V ISA 扩展的自检式（self-checking）兼容性验证测试框架。它向被测实现注入随机指令序列，并与每个用例内置的软件黄金模型逐元素比对结果，因此一次运行验证的是真实的体系结构行为，而不仅仅是"指令没有触发异常"。

当前覆盖 **671 条**指令测试用例，涵盖 RVV 1.0 基础扩展（整数、浮点、访存）、向量浮点扩展（BF16、FP16）以及向量位操作与向量密码扩展。

---

## 特性

- **自检比对** — 每个用例实现黄金模型（`run_self_result`），与目标机执行结果逐元素比对；不一致时输出 CSR 状态、向量配置与寄存器内容。
- **随机激励** — 指令编码、操作数数据（偏向边界值）与向量配置在每轮迭代中重新随机；任意一次运行都可以通过种子复现。
- **非法指令覆盖** — 通过 `SIGILL` 信号处理器校验保留编码与非法寄存器组组合确实被拒绝，并在预期异常未发生时报错。
- **三种执行通路** — QEMU user 模式、RISC-V Linux 原生运行，以及可脱离操作系统运行的裸机镜像（也可在 Sail 模型上执行）。
- **录制与回放** — 模糊测试结果以 JSON 格式的 `.data` 文件保存，可确定性地回放，用于回归验证与 bug 复现。
- **一条指令一个文件** — 新增测试只需一个 `.cpp` 加上纯头文件框架，无需学习额外的运行器机制，扩展目录的 `Makefile` 会自动识别新文件。

---

## 支持的指令扩展集

每个扩展集位于独立的顶层目录，可以单独构建与运行。

### RVV 1.0 基础扩展

| 目录 | 覆盖范围 | 用例数 | `-march` |
|------|----------|--------|----------|
| `vector.int/` | **整数** — 带进位/借位加减、逻辑与移位、最值、比较、乘除与取余、乘加、加宽与缩窄算术、定点（饱和与舍入）运算、掩码逻辑与掩码位操作、归约、排列、数据搬移、符号/零扩展 | 213 | `rv64gcv` |
| `vector.float/` | **浮点** — 加减乘除与开方、最值、符号注入、完整的融合乘加族、加宽浮点算术、浮点比较、浮点↔整数与浮点↔浮点转换（含向零舍入与奇数舍入）、浮点归约、`vfrec7`/`vfrsqrt7`、浮点搬移与 slide | 101 | `rv64gcv` |
| `vector.ldst/` | **访存与配置** — 单位步长、跨步、索引（有序/无序）访存，以及各自的 segment（2–8 字段）变体，掩码访存、fault-only-first 加载、整寄存器搬移，以及 `vsetvli`/`vsetivli`/`vsetvl` | 313 | `rv64gcv` |

### 向量浮点扩展

| 目录 | 扩展 | 覆盖范围 | 用例数 | `-march` |
|------|------|----------|--------|----------|
| `vector.float/` | Zvfh | 半精度（FP16）向量浮点算术 — `vector.float/` 目录中 95 个用例同时覆盖 `SEW=16` 半精度路径 | (含于 vector.float) | `rv64gcv` |
| `vector.float/` | Zvfhmin | 半精度最小转换子集 — `vfwcvt.f.f.v`、`vfncvt.f.f.w`、`vfncvt.rod.f.f.w` | (含于 vector.float) | `rv64gcv` |
| `zvfbfmin/` | Zvfbfmin | BF16↔FP32 加宽/缩窄转换（`vfwcvtbf16.f.f.v`、`vfncvtbf16.f.f.w`） | 2 | `rv64gcv_zvfbfmin` |
| `zvfbfwma/` | Zvfbfwma | BF16 加宽乘累加（`vfwmaccbf16.vv`、`vfwmaccbf16.vf`） | 2 | `rv64gcv_zvfbfmin_zvfbfwma` |

### 向量位操作与向量密码扩展

| 目录 | 扩展 | 覆盖范围 | 用例数 | `-march` |
|------|------|----------|--------|----------|
| `zvbb/` | Zvbb | 按位与非、循环左/右移、位反转与字节反转、前导/尾随零计数、位计数、加宽移位 | 15 | `rv64gcv_zvbb` |
| `zvbc/` | Zvbc | 无进位乘法（低位与高位） | 4 | `rv64gcv_zvbc` |
| `zvkg/` | Zvkg | GCM/GMAC 伽罗华域乘累加 | 2 | `rv64gcv_zvkg` |
| `zvkned/` | Zvkned | AES-128 加/解密轮函数、密钥扩展、白化 | 11 | `rv64gcv_zvkned` |
| `zvknh/` | Zvknhb | SHA-2 消息扩展与压缩函数 | 3 | `rv64gcv_zvknhb` |
| `zvksed/` | Zvksed | SM4 轮函数与密钥扩展 | 3 | `rv64gcv_zvksed` |
| `zvksh/` | Zvksh | SM3 消息扩展与压缩函数 | 2 | `rv64gcv_zvksh` |

同样支持 `rv32` 目标 —— 使用 `xlen=32` 构建即可，此时 ABI 切换为 `ilp32d`，并在 `qemu-riscv32` 下运行。

---

## 随机化维度

每轮迭代中，框架随机化以下内容：

- **`vtype`** — SEW（8/16/32/64）、LMUL（1/8 至 8）、`vta`、`vma`
- **`vl` 与 `vstart`** — 包括部分有效与空向量体的场景
- **`vcsr`** — `vxrm` 舍入模式与 `vxsat` 饱和标志
- **指令编码** — 操作数寄存器号、立即数，以及 `vm` 掩码位
- **操作数数据** — 全范围随机并偏向边界值（零、±1、有符号/无符号极值、2 的幂，浮点用例还包含 NaN/Inf 模式）
- **非法编码** — 由随机抽样自然产生（没有比例旋钮），每轮由用例的合法性模型判定，运行结束时打印非法条数与占比

执行前，每个生成的用例都会按照该扩展的合法性约束进行检查 —— 寄存器组对齐、加宽/缩窄的重叠规则、EEW/EMUL 组合、访存对齐等。判定为非法的编码必须触发 `SIGILL`，判定为合法的编码则不得触发。

需要注意的是，并非所有指令在任意 SEW 下都合法（例如 Zvbc 仅在 `SEW=64` 下定义，AES/SM3/SM4/GCM 指令仅在 `SEW=32` 下定义），因此每个用例会约束自身的配置空间。

---

## 项目结构

```
damo-rv-ats/
├── Makefile                  # 顶层构建入口，遍历 EXTENSIONS 列表
├── common/                   # 纯头文件框架与工具库
│   ├── framework.h           # 配置管理、随机数引擎、JIT 执行、SIGILL 处理、命令行解析、录制/回放
│   ├── vector_common.h            # 向量工具：寄存器加载/存储、vsetvl、合法性检查
│   ├── float_common.h            # 软件浮点/整数模型类型、NaN/Inf 判定、带舍入模式的转换
│   ├── v_crypto_common.h     # 向量密码扩展共用的黄金模型原语
│   └── baremetal_gen.h       # 在模糊测试过程中记录语义并生成独立裸机程序
├── thirdparty/               # argparse.hpp、json.hpp（nlohmann/json）
├── NORM/                     # V 扩展 normative rules 参考与规则-覆盖点映射
├── COVERPOINTS/              # 覆盖点矩阵（CSV）：每行一条指令，每列一个覆盖点
├── scripts/                  # 覆盖点数据生成器（gen_coverpoint_data.py + coverpoint/ 包）
├── vector.int/ vector.float/ vector.ldst/              # RVV 1.0 基础扩展测试用例（vector.float/ 同时覆盖 Zvfh/Zvfhmin）
├── zvfbfmin/ zvfbfwma/       # 向量 BF16 浮点扩展测试用例
├── zvbb/ zvbc/               # 向量位操作扩展测试用例
├── zvkg/ zvkned/ zvknh/      # 向量密码扩展测试用例
├── zvksed/ zvksh/
├── LICENSE                   # Apache-2.0
├── .clang-format             # 代码风格
└── .pre-commit-config.yaml   # Pre-commit 钩子
```

每个扩展目录下每条指令对应一个 `.cpp`，并带有提供相同 target 集合的 `Makefile`。

---

## 环境依赖

- **工具链** — `$(CROSS_COMPILE)g++`（默认），或 `COMPILER=clang` 时的
  `$(CROSS_COMPILE)clang++`。
  编译使用 C++17，并生成静态链接的产物。
  `CROSS_COMPILE` 默认为 `riscv64-unknown-linux-gnu-`；其他前缀请覆盖，
  例如 `riscv64-linux-gnu-`（Debian/Ubuntu）；在 RISC-V 主机上本机构建则置空。
- **QEMU user 模式** — `qemu-riscv64`（`xlen=32` 时为 `qemu-riscv32`）
- **可选，仅裸机流程需要** — `riscv64-unknown-elf-gcc` 与 `objdump`、`qemu-system-riscv64`、`sail_riscv_sim`

---

## 构建与运行

### 在项目顶层

```bash
make                          # 构建默认 EXTENSIONS 列表中的所有扩展
make EXTENSIONS="vector.int zvbb"     # 构建指定子集
make COMPILER=clang           # 使用 clang 构建
make CROSS_COMPILE=<prefix>   # 工具链前缀（默认：riscv64-unknown-linux-gnu-）
make xlen=32                  # 构建 rv32 目标
make DEBUG=1                  # 以 -O0 -g 构建

make qemu                     # 构建并在 QEMU user 模式下运行全部用例
make test                     # 原生运行（需要 RISC-V 主机）
make clean
make help                     # 列出全部 target 与选项
```

### 单个扩展或单个用例

```bash
cd vector.int && make -j8             # 构建单个扩展
cd vector.int && make qemu            # 构建并在 QEMU 下运行

qemu-riscv64 vector.int/vadd.vv.elf --runtime 5000 --seed 42
```

### 裸机流程

裸机流程先在 QEMU user 模式下进行模糊测试并记录每轮迭代的语义，然后生成一个可以脱离操作系统编译执行的独立程序。

```bash
make baremetal-generate EXTENSIONS=vector.int CASE=vadd.vv RUNTIME=100   # 生成 .baremetal.c / _entry.S / .ld
make baremetal-compile  EXTENSIONS=vector.int CASE=vadd.vv               # 构建 <case>.baremetal.elf（及 .asm）
make baremetal-run      EXTENSIONS=vector.int CASE=vadd.vv               # 在 qemu-system-riscv64 -M virt -cpu max 下运行
make baremetal-sail     EXTENSIONS=vector.int CASE=vadd.vv               # 在 Sail RISC-V 模型中运行
```

省略 `CASE=` 则处理该扩展下的全部用例。生成的代码与数据地址无关（使用 `la`），通过 trap handler 跳过非法指令（`mepc += 4`），并以 `ecall` 标记执行结束。`baremetal-run` 会从 QEMU 中断日志中统计并报告非法指令数与 ecall 数。

---

## 命令行参数

| 参数 | 说明 | 默认值 |
|------|------|--------|
| `--data` | 回放模式 —— 从 `.data` 文件读取用例，而非随机生成 | `false` |
| `--runtime`, `-r` | 迭代次数。回放模式下若未显式指定，则执行文件中的全部用例 | `1000` |
| `--seed`, `-s` | 固定随机种子以便复现 | `0`（自动生成） |
| `--record` | 将执行过的用例写入 `.data` 文件 | `false` |
| `--early-stop`, `-e` | 首个不一致即停止，而非继续执行 | `false` |
| `--log-level`, `-l` | `NONE` / `ERROR` / `WARN` / `INFO` / `DETAIL` / `VERBOSE` / `DEBUG` | `ERROR` |
| `--baremetal` | 在生成数据文件的同时输出裸机源码（隐含 `--record`） | `false` |

```bash
# 固定种子模糊测试 5000 轮并录制用例
qemu-riscv64 vector.int/vadd.vv.elf --runtime 5000 --seed 42 --record

# 回放已录制的文件
qemu-riscv64 vector.int/vadd.vv.elf --data

# 首错即停并输出详细日志
qemu-riscv64 vector.int/vadd.vv.elf --runtime 10000 --early-stop --log-level INFO
```

不一致通过 `ERROR` 通道报告，并附带失败迭代的 CSR 值与向量配置；运行结束时输出汇总行，报告预期非法的用例数与实际执行的迭代数。

---

## 运行模式

### 模糊测试模式（默认）

每轮迭代生成全新的编码、配置与操作数。使用 `--seed` 让运行可复现，使用 `--record` 将其持久化以供后续回放。

### 回放模式（`--data`）

从 `<case>.cpp.data` 读取先前录制的用例并确定性重放 —— 回归测试与 bug 复现所使用的模式。

### 裸机模式（`--baremetal`）

在执行常规 Linux/QEMU 流程的同时记录足以重建每轮迭代的状态，并在退出时写出裸机源码。

---

## 数据文件格式

录制的用例以 JSON 数组保存，每个元素包含复现一轮迭代所需的全部信息：

| 字段 | 说明 |
|------|------|
| `CSR` | CSR 寄存器值 —— `vtype`、`vcsr`、`vl`、`vstart` 等 |
| `DATA` | 操作数数据 —— `vs1`、`vs2`、`vd`、`vm` 等，以十六进制数组表示 |
| `INST` | 指令编码（十六进制） |
| `DESC` | 编码各字段的解析值 |

```json
[
  {
    "CSR": {"vcsr": "0x6", "vl": "0x1", "vstart": "0x0", "vtype": "0x6"},
    "DATA": {"vd": ["0x9d"], "vs1": ["0xcc"], "vs2": ["0xb8"]},
    "INST": "0x3160c57",
    "DESC": "funct6=0, vm=1, vs2=17, vs1=12, funct3=0, vd=24, opcode=87"
  },
  {
    "CSR": {"vcsr": "0x4", "vl": "0x4", "vstart": "0x0", "vtype": "0x6"},
    "DATA": {
      "vd": ["0xd7", "0xe5", "0x3b", "0x50"],
      "vm": ["0x2f", "0xd8", "0x6c", "0x82"],
      "vs1": ["0x1a", "0x56", "0xce", "0xd9"],
      "vs2": ["0xa4", "0xdc", "0x10", "0x23"]
    },
    "INST": "0x68fd7",
    "DESC": "funct6=0, vm=0, vs2=0, vs1=13, funct3=0, vd=31, opcode=87"
  }
]
```

---

## 覆盖点数据生成（`make data`）

`--record` 录制的 `.data` 是随机激励的一次快照：它复现的是"跑过什么"，并不保证覆盖到边界。
`make data` 走的是另一条路——由 `COVERPOINTS/` 下的覆盖点矩阵驱动，为每条指令**系统性构造**确定性激励，让矩阵中标记的每一个覆盖点都被打到，尤其是随机模式极难命中的特殊值与配置组合。

### 目的

**一、确定激励。** 同一份 `.data` 在任意机器上重放完全相同的指令编码、CSR、寄存器编号与操作数值，因此回归结果可比、失败可复现；生成时加 `--seed`，连随机填充部分也可复现。

**二、覆盖所有特殊值。** 边值不靠"多跑几轮碰运气"，而是按矩阵逐列枚举：

| 维度 | 生成的激励 |
|------|-----------|
| 寄存器编号 | `vd`/`vs2`/`vs1`/`rs1`/`rd`/`vs3`/`rs2` 逐个扫描全部合法编号，并按 EMUL（不是 LMUL）对齐 |
| 寄存器关系 | `vd==vs2`、`vd==vs1`、`vs1==vs2`、三者同编号 |
| 整数边值 | 每个 SEW 12 项：0、1、2、最小负数及其 +1、最大正数及其 -1、全 1 及其 -1、奇位走行、偶位走行、随机 |
| 标量 GPR 边值 | XLEN=64 的 18 项，含字边界（`Wmax`/`Wmaxp1`/`W80`/`W7F`）与符号边界 |
| 浮点边值 | fp16/fp32/fp64 各 13 项（±0、±1、±Inf、±max、最小正规、最小次正规、qNaN、sNaN、随机）；BF16 另用 22 项专用表 |
| 立即数 | 5 位有符号全 32 值、5 位无符号全 32 值、6 位无符号全 64 值，以及各自的边值子集 |
| 掩码 pattern | 全 0、全 1、VLMAX-1 个 1、VLMAX/2+1 个 1、随机，并同时发 `vma=0/1` 两种策略 |
| 元素组位型（向量密码） | 组级别的 全 0 / 全 1 / 奇位走行 / 偶位走行 / 随机，以及逐字节的 16 个采样值 |
| 配置交叉 | SEW × LMUL × vl（一个元素、中间值、VLMAX）、`vta` × `vma`、`vl=0` |
| CSR 前置值 | `vxsat` 的 sticky 前置 {0,1} × 本轮是否触发饱和、`frm` 五种舍入模式、`fflags` 预置标志 |

交叉列按笛卡尔积展开，例如 `cr_vs2_vs1_edges` = vs2 边值 × vs1 边值 × 每个合法 SEW。

**三、缺口可核对。** `--report` 把矩阵、生成器与测试集目录三方对账：任何被标记却没有产生激励的列、任何未被识别的操作数类型、任何矩阵行与 `.cpp`/`.cpp.data` 的差集，都会让报告以非零码退出，缺口无法被静默忽略。

### 输入

| 输入 | 作用 |
|------|------|
| `COVERPOINTS/<矩阵>.csv` | 唯一的非 Python 输入。每行一条指令，每列一个覆盖点，单元格是该列的变体记号（空 = 不采集） |
| `scripts/gen_coverpoint_data.py` | 薄 CLI 入口 |
| `scripts/coverpoint/` | 实现包：`consts.py`（编码与操作数类型集）、`edges.py`（边值表）、`vtype.py`（SEW/LMUL/vl 模型）、`encode.py`（编码器）、`spec.py`（矩阵解析）、`case.py`（用例构造与寄存器挑选）、`coverpoints.py`（族无关生成器）、`generator.py`（列 → 方法路由）、`report.py`（对账）、`families/`（按扩展族注入编码表与族专属生成器） |

访存族另有一处例外：索引形态的内存镜像尺寸逐用例不同，生成时会读取对应的 `vector.ldst/<inst>.cpp` 取权威常量与长度表达式。

### 命令

每个测试集在自己的目录内生成：

```bash
cd vector.int
make data                         # 生成该集全部 <inst>.cpp.data
make data -j8                     # 并行
make data CASE=vadd.vv            # 只生成一条
make data VLEN=256                # 目标环境的 VLEN（单位：位），默认 128
make cleandata                    # 删除已生成的 .data

make qemu TEST_ARGS="--data"      # 用生成的数据回放
```

顶层 `Makefile` 提供 `cleandata`，但生成要在子目录内执行（顶层 `TARGETS` 不含 `data`）。

跨目录生成或做对账时直接调用入口：

```bash
# 三方对账：矩阵 vs 生成器 vs 测试集目录
python3 scripts/gen_coverpoint_data.py --csv COVERPOINTS/Vx.csv --report --set-dir vector.int

python3 scripts/gen_coverpoint_data.py --inst vandn.vv                  # 自动定位所属矩阵
python3 scripts/gen_coverpoint_data.py --csv COVERPOINTS/Zvkg.csv --all --output-dir zvkg
python3 scripts/gen_coverpoint_data.py --inst vadd.vv --seed 42 --dry-run   # 只打印每列 case 数
```

`--inst` / `--all` / `--report` 三选一；`--vlen`（位）与 `--vlenb`（字节）互斥，取值必须是 ≥8 的 2 的幂。

### 已接入的测试集

| 测试集 | 矩阵 | 指令数 | case 数 |
|--------|------|-------:|--------:|
| `vector.int` | `Vx.csv` | 213 | 247,858 |
| `vector.float` | `Vf.csv` | 101 | 68,045 |
| `vector.ldst` | `Vls.csv` | 310 | 48,015 |
| `zvbb` | `Zvbb.csv` | 16 | 11,476 |
| `zvkned` | `Zvkned.csv` | 11 | 2,065 |
| `zvbc` | `Zvbc.csv` | 4 | 1,736 |
| `zvfbfwma` | `Zvfbfwma.csv` | 2 | 1,412 |
| `zvknh` | `Zvknhb.csv` | 3 | 1,185 |
| `zvkg` | `Zvkg.csv` | 2 | 471 |
| `zvksed` | `Zvksed.csv` | 3 | 338 |
| `zvfbfmin` | `Zvfbfmin.csv` | 2 | 285 |
| `zvksh` | `Zvksh.csv` | 2 | 236 |

case 数为 `VLEN=128` 下的实测值，会随生成器演进而变化，仅供参考量级。`zvknh` 目录由 `Zvknhb.csv` 驱动（它同时含 SEW=32 与 SEW=64 行，`Zvknha.csv` 是其 SEW=32 子集），一份 `.data` 即可覆盖两套采集范围。

### 注意事项

- **数据与 VLEN 强耦合**：vl 取值、掩码 pattern、VLMAX 全部按生成时的 VLEN 推导。换环境必须重新生成（`make data VLEN=256`）；把 128 位数据拿到更宽的机器上回放不会报错，但 `vl==VLMAX` 一类的性质会静默失效。
- **`--seed` 只影响随机填充**：结构（每条指令发哪些 case、编码与 CSR 取值）是确定的。回放模式下 `.data` 就是全部激励，ELF 侧的 `--seed` 不再改变操作数——要拿独立样本必须重新生成数据。
- **增量与陈旧**：`%.cpp.data` 的先决条件是生成器脚本与该集矩阵，改动任一个都会触发整集重生成；但**不包含用例 `.cpp`**，所以改了用例的编码字段或 DATA 键集之后，需要手工 `make cleandata && make data`。
- **怎么判断激励真的有效**：看回放收尾行的 `expect illegal` 计数。ELF 全绿与 0 ERROR 都不能证明覆盖点被采样——预期非法通道会吞掉对齐、EMUL、SEW 一类的配置错误，用例"通过"了但那一格覆盖永远是空的。

---

## 核心架构

### `common/framework.h`

- **配置管理** — `c_cfg` 保存单轮迭代的 CSR 值、操作数数据与指令编码，支持与 JSON 相互序列化。
- **随机数引擎** — 基于 `std::mt19937_64`，种子来自 `--seed` 或 `std::random_device`；`get_rand<T>()` 提供全范围随机，`get_rand_bound<T>()` 提供边界值偏向随机。
- **JIT 执行** — `run_instruction()` 将生成的指令序列拷贝到 `mmap` 分配的可执行内存，执行 `fence.i` 后在目标机上原地执行。
- **信号处理** — `SIGILL` 处理器记录预期异常是否被触发。
- **编码生成** — `InstField` 表描述指令的位域布局，`get_inst()` 按字段随机填充并遵守 `is_fix` 固定位；一轮编码是否非法完全由用例的 `check_illegal()` 判定，框架不会为了凑比例而重摇。

### `common/vector_common.h`

- **寄存器访问** — `load_vector` / `store_vector` 及其多寄存器变体，在被测指令前后生成 `vle`/`vse` 序列。
- **CSR 配置** — `vsetvli_lmul_sew()` 配置向量长度与元素宽度；`csrrw()` 写入 `vstart`、`vxrm` 等。
- **合法性检查** — 实现 V 规范中的约束集合：单宽度、加宽与缩窄的寄存器组对齐，扩展与归约检查，访存检查，以及寄存器组重叠规则。
- **上下文保存/恢复** — 在 JIT 序列前后保存与恢复通用寄存器状态。

### `common/float_common.h`

浮点测试使用的软件模型类型：`fp16`/`bf16` 与窄整数类型及其确定的运算语义、NaN/Inf 判定，以及以舍入模式（`frm`）为参数并上报标志位的转换辅助函数。

### `common/v_crypto_common.h`

密码扩展共用的黄金模型原语 —— 位循环移位、字节反转、有效 LMUL 位宽计算，以及 AES/SHA/SM3/SM4/GCM 的轮函数。

### `common/baremetal_gen.h`

挂接 Linux 模糊测试路径，记录每轮迭代消费的向量/标量/内存状态，并输出 `<case>.cpp.baremetal.c`、`<case>.cpp.baremetal_entry.S`、`<case>.cpp.baremetal.ld` 与 `<case>.cpp.baremetal.mk`；`baremetal-compile` 会将这些文件编译为 `<case>.baremetal.elf`。

---

## Normative Rules 参考（`NORM/`）

- `NORM/v_norm.md` — 从 RISC-V "V" 扩展 v1.0 规范中提取的 435 条 normative rules，按章节分组，附中文解释以及每条规则关联的指令/CSR。
- `NORM/vector.int.yaml` — normative rule 名称到覆盖点的机器可读映射。

---

## 新增测试用例

1. 从最接近的扩展目录复制一个现有 `.cpp`。
2. 用 `InstField` 表描述指令编码。
3. 实现 `check_illegal()` —— 该指令的操作数与配置约束。
4. 实现 `run_self_result<Ts1, Ts2, Td>()` —— 黄金模型，需正确处理 `vstart` 与掩码。
5. 实现 `per_run()` —— 构建指令序列（`save_context` → 加载操作数 → `vsetvli_lmul_sew` → 被测指令 → 存储结果 → `restore_context`），调用 `run_instruction()`，然后进行比对。
6. 将文件放入扩展目录即可；`Makefile` 的通配符会自动识别，顶层 `EXTENSIONS` 列表也已包含该目录。

---

## 特殊编译选项：`VREG_SOURCE_EEW_RSV`

**默认不开启。** 用 `make VREG_SOURCE_EEW_RSV=1` 开启本次编译；顶层 `make` 会把它传递给每个 suite。

该开关只控制一条黄金模型规则 `norm:vreg_source_EEW_rsv`：masked 指令以 EEW=1 读取 `v0`，因此若同一编码又以 EEW=SEW 把 `v0` 当作源操作数（`vs1`/`vs2`）读取，该编码属于 *reserved*，必须抛出非法指令异常。

这是 **post-RVV1.0 的改动**。已批准的 RVV 1.0 文本只把*目的*寄存器与 `v0` 的重叠列为 reserved，也就是宏关闭时框架检查的范围；源操作数这条是之后才补充的，自 2023-06-26 "V" 章节并入官方 RISC-V ISA manual 起（commit `9cd24d51`）就一直存在，即 `20240411` 之后的每个正式发布版本都包含它。

如果需要对齐最新的 SPEC 与上游 QEMU，请打开此宏。上游 QEMU 无条件执行该规则（`target/riscv/tcg/insn_trans/trans_rvv.c.inc` 中的 `vext_check_input_eew`），且没有提供任何放宽手段：既没有对应的 CPU 属性或 `-cpu` 型号，`vext_spec` 也只接受 `v1.0`，而 `env.vext_ver` 根本不会被译码路径读取。GitHub CI 编译时开启此宏。

如果被测实现只实现了 RVV 1.0 的目的寄存器规则，请保持关闭。宏开启后，这类实现会对每个把 `v0` 用作源操作数的 masked 用例报 `Expected SIGILL signal was not raised`。

---

## 许可证

Apache License 2.0 —— 详见 [LICENSE](LICENSE)。
