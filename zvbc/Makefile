# Zvbc-only test set.
#
# vclmul.[vv,vx] / vclmulh.[vv,vx] share one encoding between Zvbc and Zvbc32e;
# only the legal SEW set differs (SPEC/zvbc32e.adoc:107-110 states the Reserved
# Encodings as a joint rule over both). This set models a DUT that implements
# **Zvbc but not Zvbc32e**, so SEW=64 is the only legal element width and
# SEW=8/16/32 are Reserved Encodings that must trap. The three sibling sets are:
#
#   ./ (this set)     only Zvbc       -> SEW=64 legal, 8/16/32 reserved
#   ../zvbc32e/       only Zvbc32e    -> SEW=8/16/32 legal, 64 reserved
#   ../zvbc_zvbc32e/  Zvbc+Zvbc32e    -> SEW=8/16/32/64 all legal
#
# The QEMU default CPU enables *both* extensions, which silently makes the
# SEW=8/16/32 reserved path pass, so zvbc32e must be turned off explicitly
# (measured on qemu-riscv64 8.2.94 cskysim V5.4.5-dev B-20260901: with
# zvbc32e=false this set is 0 errors, with the default CPU every SEW<64
# iteration reports "Expected SIGILL signal was not raised").
xlen ?= 64
abi := lp64d
ifeq ($(xlen),32)
	abi := ilp32d
endif
UNAME_M := $(shell uname -m)

COMPILER ?= gcc

# Toolchain prefix. Override for other prefixes, e.g. the Debian/Ubuntu
# `make CROSS_COMPILE=riscv64-linux-gnu-`, or `make CROSS_COMPILE=` for a
# native build on a RISC-V host.
CROSS_COMPILE ?= riscv64-unknown-linux-gnu-
QEMU_BIN ?= qemu-riscv${xlen}

# DUT assumption for this set: Zvbc present, Zvbc32e absent.
QEMU_CPU ?= rv$(xlen),v=true,zvbc=true,zvbc32e=false

ifeq ($(COMPILER),clang)
CC := $(CROSS_COMPILE)clang
CXX := $(CROSS_COMPILE)clang++
else
CC := $(CROSS_COMPILE)gcc
CXX := $(CROSS_COMPILE)g++
endif

CFLAGS := -march=rv$(xlen)gcv_zvbc -static -Os -ffunction-sections -fdata-sections -I../common -I../thirdparty -std=c++17
CXXFLAGS := -march=rv$(xlen)gcv_zvbc -mabi=${abi} -static -Os -ffunction-sections -fdata-sections -I../common -I../thirdparty -std=c++17

# Pin vstart=0 by default: non-zero vstart may legally trap (SPEC
# norm:vstart_vtype_dep); vector.ldst keeps randomized vstart.  Override via
# VSTART_MODE_DEFAULT in common/framework.h.
CXXFLAGS += -DVSTART_MODE_DEFAULT=\"zero\"
LDFLAGS := -Wl,--gc-sections

# Post-RVV1.0 clarification (norm:vreg_source_EEW_rsv): a masked instruction
# reads v0 at EEW=1, so it may not also read v0 as a source operand (vs1/vs2).
# Off by default; enable with `make VREG_SOURCE_EEW_RSV=1`.  See README
# "Build Option: VREG_SOURCE_EEW_RSV".
ifdef VREG_SOURCE_EEW_RSV
CXXFLAGS += -DVREG_SOURCE_EEW_RSV
endif

ifdef DEBUG
CFLAGS += -O0 -g
CXXFLAGS += -O0 -g
endif


SRC_C := $(wildcard *.c)
SRC_CPP := $(wildcard *.cpp)

OBJ_C := $(patsubst %.c,%.o,$(SRC_C))
OBJ_CPP := $(patsubst %.cpp,%.o,$(SRC_CPP))

EXE_C := $(patsubst %.c,%.elf,$(SRC_C))
EXE_CPP := $(patsubst %.cpp,%.elf,$(SRC_CPP))
QEMU := $(patsubst %.cpp, %.qemu, $(SRC_CPP))
TEST := $(patsubst %.cpp, %.test, $(SRC_CPP))

# Extra arguments injected verbatim into every test-ELF invocation for the qemu
# and test targets. Empty by default (injects nothing); override on the command
# line, e.g. `make qemu TEST_ARGS="--runtime 5000 --data"` or
# `make test TEST_ARGS="--abc 123 --xyz 456"`.
TEST_ARGS ?=

# Coverpoint stimulus data for --data replay, generated from the coverpoint
# matrix in COVERPOINTS/.  Each ELF reads <its own filename>.data, so the
# generated files are named <inst>.cpp.data.  VLEN must match the environment
# the data is replayed in: vl choices, mask patterns and VLMAX are all derived
# from it (use VLEN=256 for a 256-bit target).
DATA_GEN := ../scripts/gen_coverpoint_data.py
DATA_CSV := ../COVERPOINTS/Zvbc.csv
# The implementation lives in a package next to the entry point, so every
# module is a prerequisite: editing one has to invalidate the generated data.
DATA_SRC := $(DATA_GEN) $(wildcard ../scripts/coverpoint/*.py) \
            $(wildcard ../scripts/coverpoint/families/*.py)
VLEN ?= 128
DATA := $(patsubst %.cpp, %.cpp.data, $(SRC_CPP))

ifdef CASE
DATA := $(CASE).cpp.data
endif

all: $(EXE_CPP)

%.elf: %.cpp
		$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $<

qemu: $(EXE_CPP)
	@pass=0; fail=0; failed=""; \
	for elf in $(EXE_CPP); do \
		cmd="${QEMU_BIN} $(if $(QEMU_CPU),-cpu $(QEMU_CPU),) $$elf $(TEST_ARGS)"; \
		echo "==== $$cmd ===="; \
		if $$cmd; then \
			pass=$$((pass + 1)); \
		else \
			fail=$$((fail + 1)); failed="$$failed $$elf"; \
		fi; \
	done; \
	echo "========================================"; \
	echo "total: $$((pass + fail))  passed: $$pass  failed: $$fail"; \
	if [ "$$fail" -ne 0 ]; then \
		echo "FAILED:"; for f in $$failed; do echo "  $$f"; done; \
		exit 1; \
	fi

test: $(EXE_CPP)
ifneq ($(findstring riscv,$(UNAME_M)),)
	@pass=0; fail=0; failed=""; \
	for elf in $(EXE_CPP); do \
		cmd="./$$elf $(TEST_ARGS)"; \
		echo "==== $$cmd ===="; \
		if $$cmd; then \
			pass=$$((pass + 1)); \
		else \
			fail=$$((fail + 1)); failed="$$failed $$elf"; \
		fi; \
	done; \
	echo "========================================"; \
	echo "total: $$((pass + fail))  passed: $$pass  failed: $$fail"; \
	if [ "$$fail" -ne 0 ]; then \
		echo "FAILED:"; for f in $$failed; do echo "  $$f"; done; \
		exit 1; \
	fi
else
	$(error Please run the tests on a RISC-V platform)
endif

# Coverpoint data generation
# Usage: make data [CASE=vclmul.vv] [VLEN=256] [-j8]
data: $(DATA)

%.cpp.data: $(DATA_SRC) $(DATA_CSV)
		@python3 $(DATA_GEN) --csv $(DATA_CSV) --vlen $(VLEN) --inst $* --output $@

# Baremetal code generation and build
# Usage: make baremetal RUNTIME=100 [CASE=xxx]
RUNTIME ?= 100
BM_CROSS ?= riscv64-unknown-elf-
BM_CC    := $(BM_CROSS)gcc
BM_OBJDUMP := $(BM_CROSS)objdump
BM_CFLAGS  := -march=rv64gcv -mabi=$(abi) -mcmodel=medany -O0 -g -ffreestanding -nostdlib -fno-common

BAREMETAL := $(patsubst %.cpp, %.baremetal, $(SRC_CPP))

ifdef CASE
BAREMETAL := $(CASE).baremetal
endif


BM_GEN := $(patsubst %.cpp, %.baremetal-gen, $(SRC_CPP))
BM_BUILD := $(patsubst %.cpp, %.baremetal-build, $(SRC_CPP))

ifdef CASE
BM_GEN := $(CASE).baremetal-gen
BM_BUILD := $(CASE).baremetal-build
endif

baremetal-generate: $(BM_GEN)

%.baremetal-gen: %.elf
	qemu-riscv$(xlen) $< --runtime $(RUNTIME) --baremetal

baremetal-compile: $(BM_BUILD)

%.baremetal-build: %.cpp.baremetal.c %.cpp.baremetal_entry.S %.cpp.baremetal.ld
	$(BM_CC) $(BM_CFLAGS) -c $*.cpp.baremetal_entry.S -o $*.cpp.baremetal_entry.o
	$(BM_CC) $(BM_CFLAGS) -c $*.cpp.baremetal.c -o $*.cpp.baremetal.o
	$(BM_CC) $(BM_CFLAGS) -nostartfiles -T $*.cpp.baremetal.ld -o $*.baremetal.elf \
		$*.cpp.baremetal_entry.o $*.cpp.baremetal.o
	$(BM_OBJDUMP) -S $*.baremetal.elf > $*.baremetal.asm
	@echo "[OK] $*.baremetal.elf built"

# Baremetal QEMU system-mode run
# Usage: make baremetal-run [CASE=vadd.vv]
QEMU_SYSTEM ?= qemu-system-riscv$(xlen)
QEMU_SYS_FLAGS := -M virt -cpu max -nographic -bios none

BM_ELF := $(patsubst %.cpp, %.baremetal.elf, $(SRC_CPP))
BM_RUN := $(patsubst %.cpp, %.baremetal-run, $(SRC_CPP))

ifdef CASE
BM_RUN := $(CASE).baremetal-run
endif

baremetal-run: $(BM_RUN)

%.baremetal-run: %.baremetal.elf
	@echo "[RUN] $<"
	@timeout 10 $(QEMU_SYSTEM) $(QEMU_SYS_FLAGS) -kernel $< -d int 2>$*.baremetal.int.log; \
	 ILLEGAL=$$(grep -c illegal_instruction $*.baremetal.int.log 2>/dev/null || echo 0); \
	 ECALL=$$(grep -c machine_ecall $*.baremetal.int.log 2>/dev/null || echo 0); \
	 echo "  illegal=$$ILLEGAL ecall=$$ECALL"; \
	 if [ "$$ECALL" -eq 0 ]; then echo "  [WARN] no ecall - might have hung"; fi

# Baremetal Sail run
# Usage: make baremetal-sail [CASE=xxx]
SAIL_SIM ?= sail_riscv_sim
SAIL_INST_LIMIT ?= 100000

BM_SAIL := $(patsubst %.cpp, %.baremetal-sail, $(SRC_CPP))

ifdef CASE
BM_SAIL := $(CASE).baremetal-sail
endif

baremetal-sail: $(BM_SAIL)

%.baremetal-sail: %.baremetal.elf
	@echo "[SAIL] $<"
	@OUT=$$($(SAIL_SIM) --inst-limit $(SAIL_INST_LIMIT) $< 2>&1); \
	 if echo "$$OUT" | grep -q "SUCCESS"; then echo "  [PASS] $<"; \
	 else echo "  [FAIL] $<"; echo "$$OUT"; fi
	 else echo "  [FAIL] $<"; fi

clean:
	rm -f *.o $(EXE_CPP) *.bin
	rm -f *.baremetal.elf *.baremetal.asm *.baremetal.c *.baremetal.ld *.baremetal.mk *.baremetal_entry.S

cleandata:
	rm -f *.data

help:
	@echo "Available targets:"
	@echo "  all                - Build all Linux ELF binaries (default)"
	@echo "  qemu               - Run all tests in QEMU user mode"
	@echo "  test               - Run all tests on native RISC-V hardware"
	@echo "  data               - Generate coverpoint .data files for --data replay"
	@echo "  baremetal-generate - Generate baremetal source files via QEMU user mode"
	@echo "  baremetal-compile  - Compile generated baremetal sources into ELFs"
	@echo "  baremetal-run      - Run baremetal ELFs in QEMU system mode (-cpu max)"
	@echo "  baremetal-sail     - Run baremetal ELFs in Sail RISC-V simulator"
	@echo "  clean              - Remove all generated files"
	@echo ""
	@echo "Options:"
	@echo "  CASE=<name>    - Target a single test case (without .cpp extension)"
	@echo "                   e.g. make baremetal-generate CASE=vclmul.vv"
	@echo "  VLEN=<n>       - VLEN in bits the generated data targets (default: 128)"
	@echo "                   e.g. make data VLEN=256"
	@echo "  RUNTIME=<n>    - Number of random iterations for baremetal (default: 100)"
	@echo "  QEMU_CPU=<cpu> - QEMU CPU for the qemu target"
	@echo "                   (default: rv$(xlen),v=true,zvbc=true,zvbc32e=false)"
	@echo "  COMPILER=clang - Use clang instead of gcc"
	@echo "  DEBUG=1        - Build with -O0 -g for debugging"
	@echo ""
	@echo "Examples:"
	@echo "  make data CASE=vclmul.vv"
	@echo "  make qemu TEST_ARGS='--runtime 5000 --data'"
	@echo "  make baremetal-generate CASE=vclmul.vv RUNTIME=10"
	@echo "  make baremetal-run CASE=vclmul.vv"
	@echo "  make -j8 baremetal-compile"

.PHONY: help clean test data baremetal-generate baremetal-compile baremetal-run baremetal-sail cleandata
