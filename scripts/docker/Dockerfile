# Test container for Part A, for hosts whose QEMU differs from Debian 13's.
# With Ubuntu 24.04's QEMU 8.2.2, an unaligned load with the MMU off does not
# fault, so A3-A6 fail. Debian 13 (QEMU 10.0) is what docs/NOTES.md was
# verified against, and what CI uses. Use it through scripts/dock.
FROM debian:trixie-slim@sha256:a72b4433de1cf7d6bae0c4cee74d0547f58601a643b3375f070c51600d63b6b2

RUN apt-get update && apt-get install -y --no-install-recommends \
        gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
        qemu-system-arm gdb-multiarch make device-tree-compiler \
    && rm -rf /var/lib/apt/lists/*
