#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Assemble the secure flash image of QEMU virt (pflash unit 0, 64 MiB):
#
#   mkflash.sh BL1 FIP OUT
#
#   0x00000000  BL1
#   0x00040000  the FIP (PLAT_QEMU_FIP_BASE)
#   last 256 KiB sector  the anti-rollback counters, left erased (counters at 0)
#
# The rest is 0xFF, as in erased NOR flash.
set -eu

[ $# -eq 3 ] || { echo "usage: mkflash.sh BL1 FIP OUT" >&2; exit 2; }
bl1=$1 fip=$2 out=$3

flash_size=67108864
sector=262144
fip_offset=262144

[ "$(stat -c %s "$bl1")" -le "$fip_offset" ] ||
    { echo "mkflash: BL1 does not fit below the FIP" >&2; exit 1; }
[ $(($(stat -c %s "$fip") + fip_offset)) -le $((flash_size - sector)) ] ||
    { echo "mkflash: the FIP runs into the counter sector" >&2; exit 1; }

head -c "$flash_size" /dev/zero | tr '\000' '\377' >"$out.tmp"
dd if="$bl1" of="$out.tmp" conv=notrunc status=none
dd if="$fip" of="$out.tmp" bs=4096 seek=$((fip_offset / 4096)) conv=notrunc status=none
mv "$out.tmp" "$out"
