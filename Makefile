
EXTENSIONS ?= vector.int vector.float vector.ldst zvbb zvbc zvkg zvkned zvksed zvknh zvksh zvfbfmin zvfbfwma

# Default target
all:

# List of supported top-level targets
TARGETS := all clean cleandata qemu test

.PHONY: $(TARGETS) $(EXTENSIONS) help

# For each target, iterate over all extension directories
$(TARGETS):
	@for dir in $(EXTENSIONS); do \
		echo "=== make -C $$dir $@ ==="; \
		$(MAKE) -C $$dir $@ || exit 1; \
	done

help:
	@echo "Top-level Makefile - dispatches to extension directories"
	@echo ""
	@echo "Available targets:"
	@echo "  all                - Build all Linux ELF binaries (default)"
	@echo "  qemu               - Run all tests in QEMU user mode"
	@echo "  test               - Run all tests on native RISC-V hardware"
	@echo "  clean              - Remove all generated files"
	@echo "  cleandata          - Remove all generated data"
	@echo ""
	@echo "Options:"
	@echo "  EXTENSIONS=...  - Override extension list (default: vector.int vector.float vector.ldst zvbb zvbc)"
	@echo "  CASE=<name>     - Target a single test case (passed to sub-make)"
	@echo "  RUNTIME=<n>     - Iterations for baremetal generation (default: 1000)"
