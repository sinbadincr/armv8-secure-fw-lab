#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# B3 checks (platform services, spec User Story 4): the SiP service of BL31 and the
# Linux driver that uses it (docs/SIP_SMC_ABI.md).
# - sysfs: abi_version, firmware_version (= bsp/VERSION) and platform_id;
# - debugfs raw_call: the UID, the revision, the version and the platform id come
#   back as documented, an undefined SiP function (and the SMC64 form of a defined
#   one) returns SMC_UNK, a function outside the SiP range is refused, and the
#   system keeps running;
# - on a build whose BL2 does not add the device tree node (test-only flag), the
#   driver does not probe and the system still boots.
#
# Run through bsp/Makefile ("make -C bsp test"), which sets BIN, QEMU_FLAGS and
# NONODE_BIN: a copy of the directory of images (bsp/Makefile, target bin-nonode)
# with a BL2 that does not add the node.
set -u
cd "$(dirname "$0")"

TAG=B3
. ./lib.sh

WORK=$BIN/b3
rm -rf "$WORK"
mkdir -p "$WORK"
DRIVER=b3.exp

version=$(sed -n 's/^PRODUCT_VERSION=//p' ../VERSION)
IFS=. read -r v_major v_minor v_patch <<<"$version"
DEV=/sys/bus/platform/devices/firmware:skv-platform
RAW=/sys/kernel/debug/skv_platform/raw_call

cat >"$WORK/commands" <<'EOF'
mount -t debugfs none /sys/kernel/debug
echo "ABI [$(cat /sys/bus/platform/devices/firmware:skv-platform/abi_version)]"
echo "FWV [$(cat /sys/bus/platform/devices/firmware:skv-platform/firmware_version)]"
echo "PID [$(cat /sys/bus/platform/devices/firmware:skv-platform/platform_id)]"
call() { echo "$1" >/sys/kernel/debug/skv_platform/raw_call; echo "CALL $1 $(cat /sys/kernel/debug/skv_platform/raw_call)"; }
call 8200ff01
call 8200ff03
call 82000001
call 82000002
call 82000099
call 8200ff00
call c2000001
call c200ff01
echo 84000000 >/sys/kernel/debug/skv_platform/raw_call 2>/dev/null; echo "OUTSIDE rc=$?"
echo 8200 >/sys/kernel/debug/skv_platform/raw_call 2>/dev/null; echo "SHORT rc=$?"
echo ALIVE
keyvault status; echo KEYVAULT rc=$?
EOF

fresh_disk
run_boot node "$WORK/commands"

check console "$con" '^ABI \[1\.0\]$'
check console "$con" "^FWV \\[$v_major\\.$v_minor\\.$v_patch\\]\$"
check console "$con" '^PID \[QEMU rev 1\]$'

# raw_call prints "w0=0x.. w1=0x.. w2=0x.. w3=0x.." in lower-case hex, 8 digits.
w() { printf 'w0=0x%08x w1=0x%08x w2=0x%08x w3=0x%08x' "$@"; }
check console "$con" "^CALL 8200ff01 $(w 0xcb0221a9 0x104f2937 0xa7bb8e84 0x94362e16)\$"
check console "$con" "^CALL 8200ff03 $(w 1 0 0 0)\$"
check console "$con" "^CALL 82000001 $(w 0 "$v_major" "$v_minor" "$v_patch")\$"
check console "$con" "^CALL 82000002 $(w 0 0x51454d55 1 0)\$"
# SMC_UNK in w0: an undefined function, the call count (not offered), and the
# SMC64 form of two defined ones.
for id in 82000099 8200ff00 c2000001 c200ff01; do
    check console "$con" "^CALL $id w0=0xffffffff "
done
# A function outside the SiP range, and a short ID, are refused by the driver
# before any SMC.
check console "$con" '^OUTSIDE rc=[1-9]'
check console "$con" '^SHORT rc=[1-9]'
check console "$con" '^ALIVE$'
check console "$con" '^KEYVAULT rc=0$'

# The device tree node is not there: no device, no driver, the system boots.
cat >"$WORK/commands.nonode" <<'EOF'
mount -t debugfs none /sys/kernel/debug
echo "DEVICES $(ls /sys/bus/platform/devices | grep -c skv)"
echo "DMESG $(dmesg | grep -ci skv)"
echo "DEBUGFS $([ -d /sys/kernel/debug/skv_platform ] && echo yes || echo no)"
echo ALIVE
EOF
if [ -n "${NONODE_BIN:-}" ] && [ -d "$NONODE_BIN" ] && [ -f "$DISK" ]; then
    fresh_disk
    cp "$DISK" "$NONODE_BIN/data.img"
    run_boot nonode "$WORK/commands.nonode" "$NONODE_BIN"
    check console "$con" '^DEVICES 0$'
    check console "$con" '^DMESG 0$'
    check console "$con" '^DEBUGFS no$'
    check console "$con" '^ALIVE$'
else
    fail "no build without the device tree node: NONODE_BIN='${NONODE_BIN:-}' or $DISK is missing"
fi

fresh_disk
finish
