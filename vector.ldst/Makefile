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

ifeq ($(COMPILER),clang)
CC := $(CROSS_COMPILE)clang
CXX := $(CROSS_COMPILE)clang++
else
CC := $(CROSS_COMPILE)gcc
CXX := $(CROSS_COMPILE)g++
endif

CFLAGS :=  -march=rv$(xlen)gcv -static -Os -ffunction-sections -fdata-sections -I../common -I../thirdparty -std=c++17
CXXFLAGS :=  -march=rv$(xlen)gcv -mabi=${abi} -static -Os -ffunction-sections -fdata-sections -I../common -I../thirdparty -std=c++17
LDFLAGS := -Wl,--gc-sections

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

# Coverpoint stimulus data for --data replay, generated from the coverpoint
# matrix in COVERPOINTS/.  Each ELF reads <its own filename>.data, so the
# generated files are named <inst>.cpp.data.  VLEN must match the environment
# the data is replayed in: vl choices, mask patterns and VLMAX are all derived
# from it (use VLEN=256 for a 256-bit target).
DATA_GEN := ../scripts/gen_coverpoint_data.py
DATA_CSV := ../COVERPOINTS/Vls.csv
# The implementation lives in a package next to the entry point, so every
# module is a prerequisite: editing one has to invalidate the generated data.
DATA_SRC := $(DATA_GEN) $(wildcard ../scripts/coverpoint/*.py) \
            $(wildcard ../scripts/coverpoint/families/*.py)
VLEN ?= 128
DATA := $(patsubst %.cpp, %.cpp.data, $(SRC_CPP))

ifdef CASE
DATA := $(CASE).cpp.data
endif

# Extra arguments injected verbatim into every test-ELF invocation for the qemu
# and test targets. Empty by default (injects nothing); override on the command
# line, e.g. `make qemu TEST_ARGS="--runtime 5000 --data"` or
# `make test TEST_ARGS="--abc 123 --xyz 456"`.
TEST_ARGS ?=

# QEMU CPU model for the qemu target. Empty by default = qemu's generic rv64 CPU
# (VLEN=128), which is what this standard-V set has always been smoke-run on.
# Override it on the command line to run against a different VLEN, e.g.
# `make qemu QEMU_CPU=<model>,vlen=256`.  Some vtype encodings are RESERVED
# rather than illegal (SPEC norm:vtype_lmul_fval_rsv leaves setting vill
# implementation-defined), so the vset{,i}vl{i} expectations are only comparable
# against a CPU whose vtype legality rules are known.  The recipe echoes the
# full command line, so the CPU actually used is always visible in the log.
QEMU_CPU ?=

all: $(EXE_CPP)

%.elf: %.cpp
		$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $<

qemu: $(EXE_CPP)
	@pass=0; fail=0; failed=""; \
	for elf in $(EXE_CPP); do \
		cmd="qemu-riscv${xlen} $(if $(QEMU_CPU),-cpu $(QEMU_CPU),) $$elf $(TEST_ARGS)"; \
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
# Usage: make data [CASE=vle8.v] [VLEN=256] [-j8]
data: $(DATA)

%.cpp.data: $(DATA_SRC) $(DATA_CSV)
	@python3 $(DATA_GEN) --csv $(DATA_CSV) --vlen $(VLEN) --inst $* --output $@

# Baremetal code generation and build
# Usage: make baremetal RUNTIME=100 [CASE=xxx]
RUNTIME ?= 100
BM_CROSS ?= riscv64-unknown-elf-
BM_CC    := $(BM_CROSS)gcc
BM_OBJDUMP := $(BM_CROSS)objdump
BM_CFLAGS  := -march=rv$(xlen)gcv -mabi=$(abi) -mcmodel=medany -O0 -g -ffreestanding -nostdlib -fno-common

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
	@echo "                   e.g. make baremetal-generate CASE=vl1re16.v"
	@echo "  VLEN=<n>       - VLEN in bits the generated data targets (default: 128)"
	@echo "                   e.g. make data VLEN=256"
	@echo "  RUNTIME=<n>    - Number of random iterations for baremetal (default: 100)"
	@echo "  COMPILER=clang - Use clang instead of gcc"
	@echo "  DEBUG=1        - Build with -O0 -g for debugging"
	@echo "  QEMU_CPU=<cpu> - QEMU CPU model for 'make qemu' (default: generic rv64)"
	@echo "                   e.g. make qemu QEMU_CPU=max,vlen=256"
	@echo "  TEST_ARGS=...  - Extra args for every test ELF (qemu and test targets)"
	@echo ""
	@echo "Examples:"
	@echo "  make data CASE=vle8.v"
	@echo "  make baremetal-generate CASE=vl1re16.v RUNTIME=10"
	@echo "  make baremetal-run CASE=vl1re16.v"
	@echo "  make -j8 baremetal-compile"

.PHONY: help clean test data baremetal-generate baremetal-compile baremetal-run baremetal-sail cleandata
