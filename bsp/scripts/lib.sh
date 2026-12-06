# SPDX-License-Identifier: BSD-2-Clause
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

# check NAME TEXT REGEX: REGEX (extended) must match a line of TEXT.
check() {
    grep -qE -- "$3" <<<"$2" || fail "missing ($1): $3"
}

# check_no_panic TEXT...: no firmware, OP-TEE or kernel crash in the logs.
check_no_panic() {
    if grep -qE 'PANIC|Unhandled Exception|Kernel panic' <<<"$(printf '%s\n' "$@")"; then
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
