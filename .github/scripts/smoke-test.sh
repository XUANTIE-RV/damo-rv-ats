#!/usr/bin/env bash
# Fast gate for the long suite jobs: it proves, in seconds instead of tens of
# minutes, the two things every test case depends on.
#
#   1. The GNU toolchain compiles C++17 with -march=rv64gcv and links it
#      statically, which is how every test ELF is built.
#   2. qemu-riscv64 runs the result with the vector extension enabled: neither
#      'csrr vlenb' nor 'vsetvli' traps, and both report a sane value.
#
# Usage: smoke-test.sh

set -euo pipefail

CXX="${CXX:-riscv64-unknown-linux-gnu-g++}"
QEMU="${QEMU:-qemu-riscv64}"

WORKDIR="$(mktemp -d)"
trap 'rm -rf "$WORKDIR"' EXIT

cat > "$WORKDIR/smoke.cpp" <<'EOF'
#include <cstdint>
#include <cstdio>

int main(void)
{
    uintptr_t vlenb = 0;
    uintptr_t vl = 0;

    /* Both instructions trap when the vector extension is not enabled. */
    __asm__ volatile("csrr %0, vlenb" : "=r"(vlenb));
    /* rs1=x0 with rd!=x0 sets vl to VLMAX for the requested vtype. */
    __asm__ volatile("vsetvli %0, zero, e32, m1, ta, ma" : "=r"(vl));

    std::printf("vlenb=%u vl=%u\n",
                static_cast<unsigned>(vlenb), static_cast<unsigned>(vl));

    return (vlenb != 0 && vl != 0) ? 0 : 1;
}
EOF

echo "[smoke] compiling a static RVV binary with $CXX"
"$CXX" -march=rv64gcv -mabi=lp64d -static -Os -std=c++17 \
    -o "$WORKDIR/smoke.elf" "$WORKDIR/smoke.cpp"

echo "[smoke] running it under $QEMU"
"$QEMU" "$WORKDIR/smoke.elf"

echo "[smoke] toolchain + QEMU are usable for the vector suites"
