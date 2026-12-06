#!/bin/bash
# B4 checks (Key Vault):
# - signing (spec User Story 1): no key, provision, sign, and verification of
#   the signatures on the host with openssl;
# - the export sweep: no command or parameter type of the TA gives anything but
#   what the contract lists, and the TA writes only the allowed log lines;
# - a TEE request made while tee-supplicant is not running fails instead of
#   hanging (spec edge case "Linux helper not running", bsp/patches/linux/),
#   and works again once it is back.
# Run through bsp/Makefile ("make -C bsp test"), which sets BIN and QEMU_FLAGS.
set -u
cd "$(dirname "$0")"

TAG=B4
. ./lib.sh

# Host copies of the files made on the target.
WORK=$BIN/b4
rm -rf "$WORK"
mkdir -p "$WORK"
export B4_CMDS=$WORK/commands

# Each command prints a marker with its exit status for the checks below.
cat >"$B4_CMDS" <<'EOF'
cd /tmp
dd if=/dev/urandom of=data bs=1024 count=4 2>/dev/null; : >empty

keyvault sign -i data -o nokey.sig; echo SIGN-NOKEY rc=$?
o=$(keyvault provision); echo PROVISION-1 rc=$? out=$o.
o=$(keyvault provision); echo PROVISION-2 rc=$? out=$o.
keyvault pubkey -o pub.pem; echo PUBKEY-PEM rc=$?
keyvault pubkey --der -o pub.der; echo PUBKEY-DER rc=$?
keyvault sign -i data -o data.sig; echo SIGN-FILE rc=$?
keyvault sign -i - -o stdin.sig <data; echo SIGN-STDIN rc=$?
keyvault sign -i empty -o empty.sig; echo SIGN-EMPTY rc=$?
up() { sed 's/\.//; s/ .*//' /proc/uptime; }
for i in 1 2 3; do t0=$(up); keyvault sign -i data -o time.sig; t1=$(up); echo SIGN-CS=$(expr $t1 - $t0); done
dump data
dump pub.pem
dump pub.der
dump data.sig
dump stdin.sig
dump empty.sig

# Four applications sign at the same time, each its own file.
for i in 1 2 3 4; do dd if=/dev/urandom of=par$i bs=1024 count=2 2>/dev/null; done
for i in 1 2 3 4; do (keyvault sign -i par$i -o par$i.sig; echo PAR$i rc=$?) & done; wait
for i in 1 2 3 4; do dump par$i; dump par$i.sig; done

# Export sweep (needs the key made above): kv-probe checks every TA command ID
# and parameter types against contracts/keyvault-ta.md.
/usr/libexec/keyvault/kv-probe; echo PROBE rc=$?

# xtest 1004 loads a TA, which OP-TEE can only get through tee-supplicant.
/etc/init.d/S30optee stop; sleep 1; echo SUPP-PID=$(pidof tee-supplicant).
# The rootfs has no timeout(1): a watchdog kills a request still waiting after 10 s.
xtest -t regression 1004 & p=$!; (sleep 10; kill -9 $p) 2>/dev/null & wait $p; echo SUPP-DOWN rc=$?
/etc/init.d/S30optee start; sleep 1; xtest -t regression 1004; echo SUPP-UP rc=$?
EOF

# fetch NAME: copy the file dumped as NAME from the console log to $WORK/NAME.
fetch() {
    awk -v begin="@@FILE $1" '
        $0 == begin { copy = 1; next }
        copy && $0 == "@@END" { found = 1; exit }
        copy { print }
        END { exit !found }' <<<"$con" >"$WORK/$1.b64" &&
        base64 -d "$WORK/$1.b64" >"$WORK/$1" 2>/dev/null ||
        { rm -f "$WORK/$1"; fail "file not copied from the target: $1"; }
}

# verify PUBKEY SIGNATURE DATA: openssl's verdict on the host.
verify() {
    openssl dgst -sha256 -verify "$WORK/$1" -signature "$WORK/$2" "$WORK/$3" 2>&1
}

# check_signature SIGNATURE DATA: it verifies with the exported public key, and
# no longer does once one byte of the data has changed.
check_signature() {
    local out size
    [ -s "$WORK/pub.pem" ] && [ -s "$WORK/$1" ] && [ -f "$WORK/$2" ] || {
        fail "nothing to verify: $1 over $2"
        return
    }
    out=$(verify pub.pem "$1" "$2") || fail "$1 does not verify: $out"

    cp "$WORK/$2" "$WORK/$2.changed"
    size=$(stat -c %s "$WORK/$2")
    if [ "$size" -eq 0 ]; then
        printf 'x' >"$WORK/$2.changed"
    else
        # Flip the lowest bit of the last byte.
        printf "\\x$(printf '%02x' $((0x$(tail -c 1 "$WORK/$2" |
            od -An -tx1 | tr -d ' ') ^ 1)))" |
            dd of="$WORK/$2.changed" bs=1 seek=$((size - 1)) conv=notrunc \
                status=none
    fi
    cmp -s "$WORK/$2" "$WORK/$2.changed" && fail "could not change $2"
    out=$(verify pub.pem "$1" "$2.changed") &&
        fail "$1 verifies over changed data"
    grep -qi 'verification failure' <<<"$out" ||
        fail "$1 over changed data: unexpected openssl error: $out"
}

rm -f "$CONSOLE_LOG" "$SECURE_LOG"
./b4.exp | grep '^B4:'
[ "${PIPESTATUS[0]}" -eq 0 ] || fail "boot script failed"
con=$(read_log "$CONSOLE_LOG")
sec=$(read_log "$SECURE_LOG")

# Exit codes and output: specs/001-secure-key-vault/contracts/keyvault-cli.md.
check console "$con" '^keyvault: '
check console "$con" '^SIGN-NOKEY rc=2$'
check console "$con" '^PROVISION-1 rc=0 out=created\.$'
check console "$con" '^PROVISION-2 rc=0 out=exists\.$'
check console "$con" '^PUBKEY-PEM rc=0$'
check console "$con" '^PUBKEY-DER rc=0$'
check console "$con" '^SIGN-FILE rc=0$'
check console "$con" '^SIGN-STDIN rc=0$'
check console "$con" '^SIGN-EMPTY rc=0$'
# SC-006: one signature in under a second, process start included.
# The emulator's speed varies from run to run, so the fastest of three counts.
sign_cs=$(sed -n 's/^SIGN-CS=\([0-9]*\)$/\1/p' <<<"$con" | sort -n | head -n 1)
[ "${sign_cs:-100000}" -lt 100 ] || fail "fastest of 3 signatures took ${sign_cs:-too long} centiseconds (limit 100)"

for f in data pub.pem pub.der data.sig stdin.sig empty.sig \
    par1 par1.sig par2 par2.sig par3 par3.sig par4 par4.sig; do
    fetch "$f"
done
: >"$WORK/empty"

# --der and PEM give the same public key, a P-256 one.
if [ -s "$WORK/pub.pem" ] && [ -s "$WORK/pub.der" ]; then
    openssl pkey -pubin -in "$WORK/pub.pem" -outform DER 2>/dev/null |
        cmp -s - "$WORK/pub.der" || fail "pub.der and pub.pem differ"
    openssl pkey -pubin -in "$WORK/pub.pem" -noout -text 2>/dev/null |
        grep -q 'ASN1 OID: prime256v1' || fail "pub.pem is not a P-256 key"
fi
check_signature data.sig data
check_signature stdin.sig data
check_signature empty.sig empty
for i in 1 2 3 4; do
    check console "$con" "^PAR$i rc=0\$"
    check_signature par$i.sig par$i
done

# Export sweep.
check console "$con" '^PROBE rc=0$'
check console "$con" '^PROBE calls=[0-9]+ failures=0$'
probe_calls=$(sed -n 's/^PROBE calls=\([0-9]*\) .*/\1/p' <<<"$con" | head -n 1)
[ "${probe_calls:-0}" -ge 1000 ] || fail "export sweep made too few calls: ${probe_calls:-none}"
if grep -q '^PROBE-FAIL' <<<"$con"; then
    fail "export sweep: $(grep '^PROBE-FAIL' <<<"$con" | head -n 5)"
fi

# Log lines of the TA: only "KV: cmd=<n> len=<n> res=0x<hex>" is allowed. A TA
# line is "<level>/TA:" and a prefix (debug builds add "function:line"); other
# TAs (xtest) may log too, so only lines that start with "KV" are held to the
# format, and no TA line may carry a run of 32 or more hex digits (a digest, a
# signature or a key).
ta_lines=$(grep -E '^[A-Z]/TA:' <<<"$sec" | sed -E 's|^[A-Z]/TA: +([A-Za-z0-9_]+:[0-9]+ )?||')
if bad=$(grep -E '^KV' <<<"$ta_lines" |
    grep -Ev '^KV: cmd=[0-9]+ len=[0-9]+ res=0x[0-9a-f]+$') && [ -n "$bad" ]; then
    fail "Key Vault log line in a format that is not allowed: $(head -n 3 <<<"$bad")"
fi
if grep -qE '[0-9a-fA-F]{32,}' <<<"$ta_lines"; then
    fail "a TA log line carries a long hex string"
fi

check console "$con" '^SUPP-PID=\.$'
# A request still hanging is killed by the watchdog (137); a failing one makes
# xtest exit 1.
check console "$con" 'SUPP-DOWN rc=1$'
check console "$con" 'SUPP-UP rc=0$'
check console "$con" 'reboot: Power down'

check_no_panic "$con" "$sec"
finish
