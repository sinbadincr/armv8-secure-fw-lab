#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
#
# Provision a new device instance: its secret and an empty data disk.
#
#   provision-device.sh [--force] [--secret-only] [--out DIR]
#
# The device secret is 16 random bytes in DIR/provision/device-secret (mode 0600,
# never committed: out/ is ignored). The build gives it to OP-TEE as the hardware
# unique key, from which secure storage is encrypted (data-model.md "Device
# secret"). The data disk is DIR/bin/data.img, an empty 64 MiB ext4 file system.
#
# An existing secret or disk is never replaced without --force: a new secret makes
# the old disk unreadable, and a new disk loses the device key.
#
#   --force        replace what exists
#   --secret-only  do not touch the data disk (used by bsp/Makefile)
#   --out DIR      output directory (default: bsp/out)
set -eu

here=$(cd "$(dirname "$0")" && pwd)
out=$here/../out
force=0
secret_only=0

while [ $# -gt 0 ]; do
    case $1 in
        --force) force=1 ;;
        --secret-only) secret_only=1 ;;
        --out)
            [ $# -ge 2 ] || { echo "provision-device: --out needs a directory" >&2; exit 2; }
            out=$2
            shift
            ;;
        *)
            echo "usage: provision-device.sh [--force] [--secret-only] [--out DIR]" >&2
            exit 2
            ;;
    esac
    shift
done

secret=$out/provision/device-secret
disk=$out/bin/data.img

if [ "$force" -eq 0 ]; then
    for f in "$secret" $([ "$secret_only" -eq 0 ] && echo "$disk"); do
        if [ -e "$f" ]; then
            echo "provision-device: $f exists; use --force to replace it" >&2
            echo "  (a new secret makes the old data disk unreadable)" >&2
            exit 1
        fi
    done
fi

mkdir -p "$out/provision"
(umask 077 && head -c 16 /dev/urandom >"$secret")
chmod 0600 "$secret"
echo "provision-device: new device secret in $secret"

if [ "$secret_only" -eq 0 ]; then
    mkdir -p "$out/bin"
    : >"$disk"
    mke2fs -q -t ext4 -F "$disk" 64M
    echo "provision-device: empty data disk $disk"
fi
