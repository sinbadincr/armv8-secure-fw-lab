#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# B5 checks (secure boot, spec User Story 3):
# - a valid image boots to the shell;
# - an image with one byte changed in BL2, BL31, BL32 or BL33 does not boot, and
#   TF-A says which stage rejected which image;
# - an image signed with another root key does not boot;
# - after a firmware with security version N+1 has booted, version N is refused,
#   and the message says rollback (FR-016).
#
# Run through bsp/Makefile ("make -C bsp test"; TBB=1 is the default). Besides BIN and QEMU_FLAGS
# it needs B5_DIR, with the flash images the Makefile builds (target b5-images):
#   flash.bin          security version N, signed with the test root key
#   flash-next.bin     security version N+1, same keys
#   flash-foreign.bin  version N, certificates signed with another root key
# and FIPTOOL, the fiptool binary of the TF-A build. Each flash image is 64 MiB:
# BL1 at 0, the FIP at 0x40000, the NV counter sector in the last 256 KiB.
set -u
cd "$(dirname "$0")"

TAG=B5
. ./lib.sh
# Secure boot is in the default build (TBB=1); a TBB=0 build has none to test.
if [ "${TBB:-0}" != 1 ]; then
    echo "B5: SKIP (not a secure boot build: make TBB=1 test)"
    exit 0
fi
: "${B5_DIR:?run via make -C bsp TBB=1 test}" "${FIPTOOL:?run via make -C bsp TBB=1 test}"

WORK=$BIN/b5
rm -rf "$WORK"
mkdir -p "$WORK"

FIP_BASE=$((0x40000))
SECTOR=$((0x40000))

# The messages TF-A prints (bsp/patches/tf-a, "report authentication and rollback
# failures"): the stage that stops the boot, the image, and the reason.
AUTH_RE='^ERROR: +(BL1|BL2): (BL2|BL31|BL32|BL33) authentication failed'
ROLLBACK_RE='^ERROR: +(BL1|BL2): .*rollback'

# scenario NAME FLASH: a directory to boot from, with a copy of the flash image.
scenario() {
    local dir=$WORK/$1
    mkdir -p "$dir"
    cp "$2" "$dir/flash.bin"
    ln -sf "$BIN/Image" "$dir/Image"
    ln -sf "$BIN/rootfs.cpio.gz" "$dir/rootfs.cpio.gz"
    : >"$dir/data.img"
    mke2fs -q -t ext4 -F "$dir/data.img" 64M || fail "cannot create the data disk of $1"
}

# boot NAME: boot the scenario; sets $con, $sec and $result.
boot() {
    local dir=$WORK/$1
    result=$(BIN=$dir ./b5.exp | grep '^B5-RESULT')
    con=$(read_log "$dir/console.log")
    sec=$(read_log "$dir/secure.log")
}

# expect_boot NAME: it boots to the shell.
expect_boot() {
    boot "$1"
    [ "$result" = "B5-RESULT booted=1 errors=0" ] || fail "$1: did not boot to the shell ($result)"
    check "$1 console" "$con" 'Linux version 6\.18\.63 '
    check "$1 console" "$con" 'reboot: Power down'
    check_no_panic "$con" "$sec"
}

# expect_stop NAME REGEX: it does not boot; no Linux, and the message matches.
expect_stop() {
    boot "$1"
    [ "$result" = "B5-RESULT booted=0 errors=1" ] || fail "$1: expected a stop with an error ($result)"
    grep -q 'Linux version' <<<"$con" && fail "$1: Linux started"
    check "$1 console" "$con" "$2"
}

# fip_image FLASH NAME: "offset size" of the image NAME inside the FIP of FLASH.
fip_image() {
    local fip=$WORK/fip.$$
    dd if="$1" of="$fip" bs=$FIP_BASE skip=1 count=64 status=none 2>/dev/null
    "$FIPTOOL" info "$fip" |
        sed -n "s/^$2: offset=\(0x[0-9A-Fa-f]*\), size=\(0x[0-9A-Fa-f]*\).*/\1 \2/p" |
        head -n 1
    : >"$fip"
}

# flip_byte FILE OFFSET: change one bit of the byte at OFFSET.
flip_byte() {
    local b
    b=$(dd if="$1" bs=1 skip="$2" count=1 status=none | od -An -tx1 | tr -d ' ')
    printf "\\x$(printf '%02x' $((0x$b ^ 1)))" |
        dd of="$1" bs=1 seek="$2" conv=notrunc status=none
}

# Valid image.
scenario valid "$B5_DIR/flash.bin"
expect_boot valid
check console "$con" '^NOTICE:  BL1: Booting BL2'

# One byte changed in each image of the FIP. The images are named as fiptool
# names them; the stage that must reject each is BL1 for BL2, BL2 for the rest.
while IFS='|' read -r label image; do
    read -r off size <<<"$(fip_image "$B5_DIR/flash.bin" "$label")"
    if [ -z "${off:-}" ]; then
        fail "no $image in the FIP of $B5_DIR/flash.bin"
        continue
    fi
    scenario "tamper-$image" "$B5_DIR/flash.bin"
    flip_byte "$WORK/tamper-$image/flash.bin" $((FIP_BASE + off + size / 2))
    expect_stop "tamper-$image" "^ERROR: +(BL1|BL2): $image authentication failed"
done <<'EOF2'
Trusted Boot Firmware BL2|BL2
EL3 Runtime Firmware BL31|BL31
Secure Payload BL32 (Trusted OS)|BL32
Non-Trusted Firmware BL33|BL33
EOF2

# Certificates signed with another root key.
scenario foreign "$B5_DIR/flash-foreign.bin"
expect_stop foreign "$AUTH_RE"

# Rollback: version N+1 boots and raises the counter in its flash; version N,
# started with that counter, is refused. The counter is in the last sector.
scenario next "$B5_DIR/flash-next.bin"
expect_boot next
scenario older "$B5_DIR/flash.bin"
size=$(stat -c %s "$WORK/next/flash.bin")
dd if="$WORK/next/flash.bin" of="$WORK/older/flash.bin" bs=$SECTOR \
    skip=$((size / SECTOR - 1)) seek=$((size / SECTOR - 1)) count=1 \
    conv=notrunc status=none
expect_stop older "$ROLLBACK_RE"
# Control: version N on a flash with the counter at its start still boots.
scenario older-fresh "$B5_DIR/flash.bin"
expect_boot older-fresh

finish
