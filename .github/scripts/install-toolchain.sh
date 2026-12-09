#!/usr/bin/env bash
# Install the pre-built RISC-V GNU cross toolchain (glibc / linux-gnu flavour)
# from the riscv-collab/riscv-gnu-toolchain releases.
#
# Every test ELF is compiled with `-march=rv64gcv -static` and linked against
# the static C/C++ runtimes, and the suite Makefiles default to
# CROSS_COMPILE=riscv64-unknown-linux-gnu-, which is exactly the prefix this
# tarball provides, so no CROSS_COMPILE override is needed.
#
# The baremetal flow is not part of CI; it would additionally need the newlib
# (riscv64-unknown-elf-) toolchain.
#
# Usage: install-toolchain.sh <install-dir>
# Bump TOOLCHAIN_VERSION to track a newer release; the CI cache key is derived
# from this script's content hash, so any edit auto-invalidates the cache.

set -euo pipefail

INSTALL_DIR="${1:?Usage: install-toolchain.sh <install-dir>}"
TOOLCHAIN_VERSION="2026.12.08"
# Host image the pre-built binaries were produced on.  Keep it in sync with the
# runner label in .github/workflows/ci.yml.
HOST_IMAGE="ubuntu-24.04"

# ---- Dependencies -----------------------------------------------------------
sudo apt-get update
sudo apt-get install -y xz-utils

# ---- Download and extract ---------------------------------------------------
# The tarball has a single top-level directory, so --strip-components=1 puts
# bin/, lib/ and sysroot/ directly under INSTALL_DIR.
mkdir -p "$INSTALL_DIR"
curl --fail --location --retry 5 --retry-all-errors --retry-delay 5 \
    "https://github.com/riscv-collab/riscv-gnu-toolchain/releases/download/${TOOLCHAIN_VERSION}/riscv64-glibc-${HOST_IMAGE}-gcc.tar.xz" \
    | tar xJ --directory="$INSTALL_DIR" --strip-components=1
