#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# B1 regression check: the unmodified stack boots through every stage, OP-TEE
# is found by Linux, the xtest smoke set passes, and poweroff works (PSCI).
# Run through bsp/Makefile ("make -C bsp test"), which sets BIN and QEMU_FLAGS.
set -u
cd "$(dirname "$0")"

TAG=B1
. ./lib.sh
# Smoke set: 1001 core self-tests, 1004 TA load and invoke, 4001 hash
# (crypto), 6001 secure storage (REE FS through tee-supplicant).
export XTEST_ARGS=${XTEST_ARGS:-"-t regression 1001 1004 4001 6001"}

fresh_disk
rm -f "$CONSOLE_LOG" "$SECURE_LOG"
./b1.exp | grep '^B1:'
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "boot script failed"
con=$(read_log "$CONSOLE_LOG")
sec=$(read_log "$SECURE_LOG")

# Version strings are checked exactly (no git suffix, see bsp/Makefile), so a
# checkout without tags (CI) gives the same strings as a local one.
# Boot stages, in order of appearance. BL2 runs at S-EL1, so it cannot enter
# EL3 itself: it hands BL31's entry point back to BL1 with an SMC, and BL1
# (still EL3) jumps there. Hence "BL1: Booting BL31", not "BL2: ...".
check console "$con" '^NOTICE:  Booting Trusted Firmware'
check console "$con" '^NOTICE:  BL1: Booting BL2'
check console "$con" '^NOTICE:  BL2: v2\.14\.14\(debug\):[0-9a-f]{12}$'
check console "$con" '^NOTICE:  BL1: Booting BL31'
check console "$con" '^NOTICE:  BL31: v2\.14\.14\(debug\):[0-9a-f]{12}$'
check secure  "$sec" 'I/TC: OP-TEE version: 4\.11-g[0-9a-f]{12} '
check secure  "$sec" 'I/TC: Primary CPU switching to normal world boot'
check console "$con" '^U-Boot 2026\.10 \('
check console "$con" 'Linux version 6\.18\.63 '
check console "$con" 'Booting Linux on physical CPU'
check console "$con" 'psci: PSCIv1\.1 detected in firmware'
check console "$con" 'optee: revision 4\.11'
check console "$con" 'optee: initialized driver'
# A kernel message can land between the name and "OK" of an init script line
# ("Starting tee-supplicant: [ 4.7] hrtimer: ...", then "OK"), so the lines are joined.
joined=$(tr '\n' ' ' <<<"$con")
check console "$joined" 'Starting tee-supplicant:.{0,300}OK'
check console "$con" '^[0-9]+ subtests of which 0 failed'
check console "$con" '^[0-9]+ test cases of which 0 failed'
check console "$con" 'reboot: Power down'

check_no_panic "$con" "$sec"
finish
