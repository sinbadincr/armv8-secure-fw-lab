#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause
#
# Generate the test keys of the secure boot chain of trust (spec FR-015).
#
#   gen-test-keys.sh [--force] [--out DIR]
#
# Writes RSA 2048 private keys (PEM, mode 0600) into DIR (default bsp/out/test-keys,
# which is git-ignored; no key is ever committed):
#
#   rot_key.pem                  root of trust; BL1 and BL2 carry its public key hash
#   trusted_world_key.pem        signs the trusted world certificates
#   non_trusted_world_key.pem    signs the non-trusted world certificates
#   bl31_key.pem                 content key of BL31 (EL3 runtime)
#   bl32_key.pem                 content key of BL32 (OP-TEE)
#   bl33_key.pem                 content key of BL33 (U-Boot)
#   foreign_rot_key.pem          another root key, for the test that an image signed
#                                by someone else is refused
#
# These are test keys, for the QEMU lab: they sit on the build machine, so anyone
# who can read the directory can sign firmware that boots. Real keys would stay in
# an HSM (docs/THREAT_MODEL.md).
#
# Existing keys are never replaced without --force: a new root key changes the hash
# built into BL1, so every earlier image stops booting.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
out=$here/../out/test-keys
force=0

while [ $# -gt 0 ]; do
    case $1 in
        --force) force=1 ;;
        --out)
            [ $# -ge 2 ] || { echo "gen-test-keys: --out needs a directory" >&2; exit 2; }
            out=$2
            shift
            ;;
        *)
            echo "usage: gen-test-keys.sh [--force] [--out DIR]" >&2
            exit 2
            ;;
    esac
    shift
done

keys="rot_key trusted_world_key non_trusted_world_key bl31_key bl32_key bl33_key foreign_rot_key"

if [ "$force" -eq 0 ]; then
    for k in $keys; do
        if [ -e "$out/$k.pem" ]; then
            echo "gen-test-keys: $out/$k.pem exists; use --force to replace the keys" >&2
            echo "  (a new root key changes the hash built into BL1)" >&2
            exit 1
        fi
    done
fi

mkdir -p "$out"
chmod 0700 "$out"
for k in $keys; do
    (umask 077 && openssl genrsa 2048 >"$out/$k.pem" 2>/dev/null)
    chmod 0600 "$out/$k.pem"
done
echo "gen-test-keys: $(echo $keys | wc -w) keys in $out"
