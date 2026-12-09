#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Build and install QEMU from the upstream release tarball.
#
# Only the RISC-V linux-user target is built: `make qemu` runs every statically
# linked test ELF through qemu-riscv64 in user mode.  QEMU user mode defaults to
# its 'max' CPU model, so RVV 1.0 (VLEN=128) and the Zv* sub-extensions used by
# the suites are available without any -cpu flag.  Extend QEMU_TARGETS with
# riscv32-linux-user for an `xlen=32` job, or with riscv64-softmmu if the
# baremetal flow (`make baremetal-run`) is ever needed here.
#
# Usage: install-qemu.sh <install-dir>
# Bump QEMU_VERSION to build a newer release; the CI cache key is derived from
# this script's content hash, so any edit auto-invalidates the cache.

set -euo pipefail

INSTALL_DIR="${1:?Usage: install-qemu.sh <install-dir>}"
QEMU_VERSION="11.1.4"
QEMU_TARGETS="riscv64-linux-user"

# ---- Build dependencies -----------------------------------------------------
sudo apt-get update
sudo apt-get install -y libglib2.0-dev ninja-build pkg-config python3-venv xz-utils

# ---- Download, build and install --------------------------------------------
curl --fail --location --retry 5 --retry-all-errors --retry-delay 5 \
    "https://download.qemu.org/qemu-${QEMU_VERSION}.tar.xz" | tar xJ
cd "qemu-${QEMU_VERSION}"
# --disable-werror: a released tarball must not fail CI just because a newer
# host compiler turned one more warning into an error.
./configure --prefix="$INSTALL_DIR" --target-list="$QEMU_TARGETS" --disable-werror
make -j"$(nproc)"
make install
