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
#
# With --counters, it does nothing else than set the anti-rollback counters of a
# secure boot flash image to 0:
#
#   provision-device.sh --counters [FLASH]       (default DIR/bin/flash.bin)
#
# The counters are in the last 256 KiB sector of the 64 MiB flash image, a log in
# which an erased sector (all bytes 0xFF) reads as both counters at 0
# (docs/design/nv-counters.md). The sector is erased again only when it holds a
# counter above 0 and --force is given: the device then accepts older firmware
# again, which is what the counters are there to prevent.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
out=$here/../out
force=0
secret_only=0
counters=0
flash=

while [ $# -gt 0 ]; do
    case $1 in
        --force) force=1 ;;
        --secret-only) secret_only=1 ;;
        --counters)
            counters=1
            if [ $# -ge 2 ] && [ "${2#--}" = "$2" ]; then
                flash=$2
                shift
            fi
            ;;
        --out)
            [ $# -ge 2 ] || { echo "provision-device: --out needs a directory" >&2; exit 2; }
            out=$2
            shift
            ;;
        *)
            echo "usage: provision-device.sh [--force] [--secret-only] [--out DIR]" >&2
            echo "       provision-device.sh [--force] [--out DIR] --counters [FLASH]" >&2
            exit 2
            ;;
    esac
    shift
done

if [ "$counters" -eq 1 ]; then
    flash=${flash:-$out/bin/flash.bin}
    flash_size=67108864
    sector=262144
    [ -f "$flash" ] || { echo "provision-device: no flash image $flash" >&2; exit 1; }
    [ "$(stat -c %s "$flash")" -eq "$flash_size" ] ||
        { echo "provision-device: $flash is not a 64 MiB flash image" >&2; exit 1; }
    # Is the sector erased already? Compare it with the same number of 0xFF.
    if head -c "$sector" /dev/zero | tr '\000' '\377' |
        cmp -s - <(dd if="$flash" bs="$sector" skip=$((flash_size / sector - 1)) \
            count=1 status=none); then
        echo "provision-device: the counters of $flash are 0 already"
        exit 0
    fi
    if [ "$force" -eq 0 ]; then
        echo "provision-device: $flash is not erased, so it may hold counters above 0; use --force to set them to 0" >&2
        echo "  (older firmware would boot again)" >&2
        exit 1
    fi
    head -c "$sector" /dev/zero | tr '\000' '\377' |
        dd of="$flash" bs="$sector" seek=$((flash_size / sector - 1)) \
            conv=notrunc status=none
    echo "provision-device: counters of $flash set to 0"
    exit 0
fi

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
