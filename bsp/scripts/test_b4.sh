#!/bin/bash
# B4 checks (Key Vault):
# - signing (spec User Story 1): no key, provision, sign, and verification of
#   the signatures on the host with openssl;
# - the export sweep: no command or parameter type of the TA gives anything but
#   what the contract lists, and the TA writes only the allowed log lines;
# - a TEE request made while tee-supplicant is not running fails instead of
#   hanging (spec edge case "Linux helper not running", bsp/patches/linux/),
#   and works again once it is back;
# - persistence and binding (User Story 2): the key survives reboots, storage
#   copied to an instance with another device secret is refused, and so is
#   storage that was altered.
# Run through bsp/Makefile ("make -C bsp test"), which sets BIN and QEMU_FLAGS.
set -u
cd "$(dirname "$0")"

TAG=B4
. ./lib.sh

# Host copies of the files made on the target.
WORK=$BIN/b4
rm -rf "$WORK"
mkdir -p "$WORK"
B4_CMDS=$WORK/commands

# Boots in the persistence check (SC-003 asks for 10 at the release gate).
BOOTS=${BOOTS:-2}
case $BOOTS in '' | *[!0-9]* | 0) BOOTS=2 ;; esac

# The second instance, with another device secret, runs from $CLONE_BIN: the
# same files except OP-TEE (bsp/Makefile, target bin-clone). The data disk
# ($DISK) comes from lib.sh.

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

# Without tee-supplicant, a signature request fails instead of waiting
# (spec edge case "Linux helper not running"). The rootfs has no timeout(1): a
# watchdog kills a request still waiting after 10 s (exit 137).
/etc/init.d/S30optee stop; sleep 1; echo SUPP-PID=$(pidof tee-supplicant).
t0=$(up); keyvault sign -i data -o down.sig & p=$!; (sleep 10; kill -9 $p) 2>/dev/null & wait $p; echo SUPP-KV rc=$? cs=$(expr $(up) - $t0)
# xtest 1004 loads a TA, which OP-TEE can only get through tee-supplicant.
# The rootfs has no timeout(1): a watchdog kills a request still waiting after 10 s.
xtest -t regression 1004 & p=$!; (sleep 10; kill -9 $p) 2>/dev/null & wait $p; echo SUPP-DOWN rc=$?
/etc/init.d/S30optee start; sleep 1; xtest -t regression 1004; echo SUPP-UP rc=$?
keyvault sign -i data -o up.sig; echo SUPP-KV-UP rc=$?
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

# run_boot NAME COMMANDFILE [DIR]: one boot in DIR (default $BIN) that runs the
# commands. Sets $con and $sec to its console and OP-TEE logs, keeps copies in
# $WORK, and checks that it ended with a clean power-off and without a panic.
run_boot() {
    local name=$1 cmds=$2 dir=${3:-$BIN}

    : >"$dir/console.log"
    : >"$dir/secure.log"
    B4_CMDS=$cmds BIN=$dir ./b4.exp | grep '^B4:'
    [ "${PIPESTATUS[0]}" -eq 0 ] || fail "boot $name: boot script failed"
    con=$(read_log "$dir/console.log")
    sec=$(read_log "$dir/secure.log")
    printf '%s\n' "$con" >"$WORK/$name.console.log"
    printf '%s\n' "$sec" >"$WORK/$name.secure.log"
    check "console of boot $name" "$con" 'reboot: Power down'
    check_no_panic "$con" "$sec"
}

fresh_disk
run_boot first "$B4_CMDS"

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
# keyvault: "TEE not reachable", exit 5, within 10 s (centiseconds below).
check console "$con" '^SUPP-KV rc=5 cs=[0-9]+$'
supp_cs=$(sed -n 's/^SUPP-KV rc=[0-9]* cs=\([0-9]*\)$/\1/p' <<<"$con" | head -n 1)
[ "${supp_cs:-100000}" -lt 1000 ] || fail "keyvault took ${supp_cs:-too long} centiseconds without tee-supplicant (limit 1000)"
check console "$con" '^SUPP-KV-UP rc=0$'

# ---- Persistence: the same key after every reboot (spec User Story 2) ----

cp "$WORK/pub.pem" "$WORK/original.pem" 2>/dev/null

# persist_cmds N: commands of boot N (N >= 2); file names carry N.
persist_cmds() {
    sed "s/@N@/$1/g" <<'EOF'
cd /tmp
dd if=/dev/urandom of=data@N@ bs=1024 count=1 2>/dev/null
keyvault status; echo STATUS-@N@ rc=$?
keyvault pubkey -o again@N@.pem; echo PUBKEY-@N@ rc=$?
keyvault sign -i data@N@ -o again@N@.sig; echo SIGN-@N@ rc=$?
dump data@N@
dump again@N@.pem
dump again@N@.sig
EOF
}

n=2
while [ "$n" -le "$BOOTS" ]; do
    persist_cmds "$n" >"$WORK/commands.$n"
    run_boot "boot$n" "$WORK/commands.$n"
    check console "$con" '^key: present$'
    check console "$con" "^STATUS-$n rc=0\$"
    check console "$con" "^PUBKEY-$n rc=0\$"
    check console "$con" "^SIGN-$n rc=0\$"
    for f in data$n again$n.pem again$n.sig; do
        fetch "$f"
    done
    if [ -s "$WORK/again$n.pem" ] && [ -s "$WORK/original.pem" ]; then
        cmp -s "$WORK/again$n.pem" "$WORK/original.pem" ||
            fail "boot $n: the public key is not the one of the first boot"
    else
        fail "boot $n: no public key to compare"
    fi
    # Signed in this boot, verified with the key exported in the first one.
    check_signature again$n.sig data$n
    n=$((n + 1))
done

# ---- Clone: storage copied to an instance with another device secret ----

cat >"$WORK/commands.clone" <<'EOF'
cd /tmp
echo clone > data
keyvault sign -i data -o clone.sig; echo CLONE-1 rc=$?
keyvault sign -i data -o clone.sig; echo CLONE-2 rc=$?
EOF
if [ -n "${CLONE_BIN:-}" ] && [ -d "$CLONE_BIN" ] && [ -f "$DISK" ]; then
    cp "$DISK" "$CLONE_BIN/data.img"
    run_boot clone "$WORK/commands.clone" "$CLONE_BIN"
    # The first request meets the foreign data: integrity error. OP-TEE deletes
    # what it found corrupt, so the next one sees no key.
    check console "$con" '^keyvault: stored key was altered or belongs to another device$'
    check console "$con" '^CLONE-1 rc=3$'
    check console "$con" '^CLONE-2 rc=2$'
else
    fail "no second instance: CLONE_BIN='${CLONE_BIN:-}' or $DISK is missing"
fi

# ---- Tamper: altered storage is refused, then looks like no key ----

# tamper_disk: flip one bit in every block of the key object's file on the data
# disk. That is the file created last: before the key, OP-TEE has made its own
# files (dirf.db and the TA database); altering those would stop every TA from
# loading, not only ours. OP-TEE keeps two versions of the headers and blocks,
# so changing all blocks makes sure that data it reads is changed. The disk must
# have been shut down cleanly.
tamper_disk() {
    local bs name blk off count=0

    bs=$(dumpe2fs -h "$DISK" 2>/dev/null | sed -n 's/^Block size: *//p')
    [ -n "$bs" ] || { fail "tamper: cannot read the block size of $DISK"; return; }
    # "ls -p": /inode/mode/uid/gid/name/size/ ; regular files have mode 100xxx;
    # the highest inode number is the newest file.
    name=$(debugfs -R 'ls -p /' "$DISK" 2>/dev/null |
        awk -F/ '$3 ~ /^100/ && $6 != "dirf.db" { print $2, $6 }' |
        sort -n | tail -n 1 | cut -d' ' -f2)
    [ -n "$name" ] || { fail "tamper: no object file on the data disk"; return; }
    for blk in $(debugfs -R "blocks /$name" "$DISK" 2>/dev/null); do
        off=$((blk * bs + 100))
        printf "\\x$(printf '%02x' $((0x$(dd if="$DISK" bs=1 skip=$off \
            count=1 status=none | od -An -tx1 | tr -d ' ') ^ 1)))" |
            dd of="$DISK" bs=1 seek=$off conv=notrunc status=none
        count=$((count + 1))
    done
    [ "$count" -gt 0 ] || fail "tamper: object file $name has no blocks"
}

fresh_disk
cat >"$WORK/commands.tamper1" <<'EOF'
cd /tmp
o=$(keyvault provision); echo TAMPER-PROV-1 rc=$? out=$o.
keyvault pubkey -o orig.pem; echo TAMPER-PUB-1 rc=$?
dump orig.pem
EOF
run_boot tamper1 "$WORK/commands.tamper1"
check console "$con" '^TAMPER-PROV-1 rc=0 out=created\.$'
fetch orig.pem

tamper_disk

cat >"$WORK/commands.tamper2" <<'EOF'
cd /tmp
echo tamper > data
keyvault sign -i data -o t.sig; echo TAMPER-1 rc=$?
keyvault sign -i data -o t.sig; echo TAMPER-2 rc=$?
o=$(keyvault provision); echo TAMPER-PROV-2 rc=$? out=$o.
keyvault pubkey -o new.pem; echo TAMPER-PUB-2 rc=$?
dump new.pem
EOF
run_boot tamper2 "$WORK/commands.tamper2"
check console "$con" '^keyvault: stored key was altered or belongs to another device$'
check console "$con" '^TAMPER-1 rc=3$'
check console "$con" '^TAMPER-2 rc=2$'
# Nothing recreates the key by itself; an explicit provision makes a new one.
check console "$con" '^TAMPER-PROV-2 rc=0 out=created\.$'
fetch new.pem
if [ -s "$WORK/orig.pem" ] && [ -s "$WORK/new.pem" ]; then
    cmp -s "$WORK/orig.pem" "$WORK/new.pem" &&
        fail "the new key has the same public key as the altered one"
fi

# ---- Power loss while provisioning (data-model.md, Device key "States") ----

# POWER_CUTS runs, each on an empty disk: boot, start "keyvault provision", kill
# QEMU after a random 0-500 ms, boot again. Each run costs two boots, so the
# default of 20 takes a long time.
POWER_CUTS=${POWER_CUTS:-20}
case $POWER_CUTS in '' | *[!0-9]*) POWER_CUTS=20 ;; esac

cat >"$WORK/commands.cut" <<'EOF'
cd /tmp
echo cut > data
o=$(keyvault status 2>&1); r=$?; echo "ST1 rc=$r $(echo "$o" | head -n 1)"
o=$(keyvault status 2>&1); r=$?; echo "ST2 rc=$r $(echo "$o" | head -n 1)"
keyvault sign -i data -o cut.sig; echo SG rc=$?
EOF

# check_cut RUN: what the boot after the power cut reports. The key is absent or
# complete. An integrity error may come once from the first command (empty
# storage file left by the cut, keyvault-ta.md), and then everything after it
# must see no key.
check_cut() {
    local run=$1 st1 st2 sg k1 k2

    st1=$(sed -n 's/^ST1 rc=\([0-9]*\) .*/\1/p' <<<"$con" | head -n 1)
    st2=$(sed -n 's/^ST2 rc=\([0-9]*\) .*/\1/p' <<<"$con" | head -n 1)
    sg=$(sed -n 's/^SG rc=\([0-9]*\)$/\1/p' <<<"$con" | head -n 1)
    k1=$(sed -n 's/^ST1 rc=[0-9]* key: \([a-z]*\)$/\1/p' <<<"$con" | head -n 1)
    k2=$(sed -n 's/^ST2 rc=[0-9]* key: \([a-z]*\)$/\1/p' <<<"$con" | head -n 1)

    if [ "$st1" = 3 ]; then
        cut_integrity=$((cut_integrity + 1))
        [ "$st2" = 0 ] && [ "$k2" = absent ] && [ "$sg" = 2 ] ||
            fail "power cut $run: integrity error, then not 'absent' and exit 2 (ST2=$st2/$k2, sign=$sg)"
    elif [ "$st1" = 0 ] && [ "$k1" = present ]; then
        cut_present=$((cut_present + 1))
        [ "$st2" = 0 ] && [ "$k2" = present ] && [ "$sg" = 0 ] ||
            fail "power cut $run: key present, then ST2=$st2/$k2, sign=$sg"
    elif [ "$st1" = 0 ] && [ "$k1" = absent ]; then
        cut_absent=$((cut_absent + 1))
        [ "$st2" = 0 ] && [ "$k2" = absent ] && [ "$sg" = 2 ] ||
            fail "power cut $run: key absent, then ST2=$st2/$k2, sign=$sg"
    else
        fail "power cut $run: first status gave rc=${st1:-none} key=${k1:-none}"
    fi
}

cut_present=0
cut_absent=0
cut_integrity=0
run=1
while [ "$run" -le "$POWER_CUTS" ]; do
    fresh_disk
    delay=$((RANDOM % 501))
    # Odd runs cut a cold TA, even runs a warm one (b4kill.exp).
    BIN=$BIN DELAY_MS=$delay WARM=$((run % 2 == 0)) ./b4kill.exp | grep '^B4:'
    [ "${PIPESTATUS[0]}" -eq 0 ] || fail "power cut $run: boot script failed"
    cp "$BIN/console.log" "$WORK/cut$run.killed.log"
    run_boot "cut$run" "$WORK/commands.cut"
    check_cut "$run"
    run=$((run + 1))
done
echo "B4: power cuts: $POWER_CUTS runs, key present $cut_present, absent $cut_absent, integrity error $cut_integrity"

# Leave an empty disk behind, not the altered one.
fresh_disk
finish
