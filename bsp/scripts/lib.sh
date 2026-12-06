# SPDX-License-Identifier: BSD-3-Clause
# shellcheck shell=bash
#
# Helpers shared by the release test scripts (test_b*.sh). A script sets TAG
# (for example B1), sources this file from bsp/scripts/, runs its boots and
# checks, and ends with "finish".

: "${TAG:?set TAG before sourcing lib.sh}"
: "${BIN:?run via make -C bsp test}" "${QEMU_FLAGS:?run via make -C bsp test}"

# QEMU runs in $BIN. The expect driver logs the Normal world console to
# console.log; QEMU writes OP-TEE's UART to secure.log (see QEMU_FLAGS).
CONSOLE_LOG=$BIN/console.log
SECURE_LOG=$BIN/secure.log

# The data disk (bsp/Makefile, target data-img). A test that uses secure
# storage starts from an empty one; "make test" replaces what the disk holds.
DISK=$BIN/data.img

fail=0

# fail MESSAGE: record a failed check and keep going.
fail() {
    echo "$TAG: FAIL $*"
    fail=1
}

# read_log FILE: the log without carriage returns, empty if it does not exist.
read_log() {
    tr -d '\r' <"$1" 2>/dev/null
}

# fresh_disk: an empty ext4 data disk, as the first boot of a new device finds it.
fresh_disk() {
    : >"$DISK"
    mke2fs -q -t ext4 -F "$DISK" 64M || fail "cannot create $DISK"
}

# run_boot NAME COMMANDFILE [DIR]: one boot in DIR (default $BIN) that runs the
# shell commands of COMMANDFILE with the expect driver $DRIVER (default b4.exp).
# Sets $con and $sec to its console and OP-TEE logs, keeps copies in $WORK, and
# checks that it ended with a clean power-off and without a panic.
run_boot() {
    local name=$1 cmds=$2 dir=${3:-$BIN}

    : >"$dir/console.log"
    : >"$dir/secure.log"
    B4_CMDS=$cmds BIN=$dir ./"${DRIVER:-b4.exp}" | grep "^$TAG:"
    [ "${PIPESTATUS[0]}" -eq 0 ] || fail "boot $name: boot script failed"
    con=$(read_log "$dir/console.log")
    sec=$(read_log "$dir/secure.log")
    printf '%s\n' "$con" >"$WORK/$name.console.log"
    printf '%s\n' "$sec" >"$WORK/$name.secure.log"
    check "console of boot $name" "$con" 'reboot: Power down'
    check_no_panic "$con" "$sec"
}

# check NAME TEXT REGEX: REGEX (extended) must match a line of TEXT.
check() {
    grep -qE -- "$3" <<<"$2" || fail "missing ($1): $3"
}

# check_no_panic TEXT...: no firmware, OP-TEE or kernel crash in the logs.
#
# One "crash" is expected: BL31 powers QEMU off by writing to a GPIO and then
# calls panic(), because the function must not return (plat/qemu,
# qemu_system_off; the console says "QEMU System Power off: with GPIO."). QEMU
# normally exits before that text reaches secure.log, but not every time, so
# when the power-off message is present, the log from "PANIC in EL3." to its end
# (register dump and backtrace of qemu_system_off) is not counted.
check_no_panic() {
    local all text
    all=$(printf '%s\n' "$@")
    if grep -q 'QEMU System Power off' <<<"$all"; then
        all=$(awk '/^PANIC in EL3\./ { skip = 1 } !skip' <<<"$all")
    fi
    text=$all
    if grep -qE 'PANIC|Unhandled Exception|Kernel panic' <<<"$text"; then
        fail "panic in the logs"
    fi
}

# finish: print the verdict and exit.
finish() {
    if [ $fail -ne 0 ]; then
        echo "$TAG: logs: $CONSOLE_LOG $SECURE_LOG"
        exit 1
    fi
    echo "$TAG: PASS"
    exit 0
}
