#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Make a FIP like the one of the TBB=1 build, with the certificates changed:
#
#   mkfip-variant.sh OUTDIR SECURITY_VERSION ROT_KEY
#
# Certificates and fip.bin go to OUTDIR. The images are those of the build (BL2,
# BL31, OP-TEE, U-Boot), so the FIP differs from the original in its certificates
# only: the security version they carry and the key that signs them. The calls
# to cert_create and fiptool are the ones TF-A's Makefile makes for the qemu
# platform ("make TBB=1 -n tf-a" shows them).
#
# Env: TFA_OUT (TF-A build directory, with bl2.bin, bl31.bin and the tools),
#      OPTEE_OUT, UBOOT_OUT, TEST_KEYS; BL2_BIN to take another BL2 than
#      $TFA_OUT/bl2.bin.
set -eu

[ $# -eq 3 ] || { echo "usage: mkfip-variant.sh OUTDIR SECURITY_VERSION ROT_KEY" >&2; exit 2; }
out=$1 version=$2 rot_key=$3
: "${TFA_OUT:?}" "${OPTEE_OUT:?}" "${UBOOT_OUT:?}" "${TEST_KEYS:?}"

mkdir -p "$out"
tee=$OPTEE_OUT/core
bl2=${BL2_BIN:-$TFA_OUT/bl2.bin}

"$TFA_OUT/tools/cert_create/cert_create" \
    --tos-fw-extra1 "$tee/tee-pager_v2.bin" \
    --tos-fw-extra2 "$tee/tee-pageable_v2.bin" \
    -n --tfw-nvctr "$version" --ntfw-nvctr "$version" \
    --trusted-key-cert "$out/trusted_key.crt" \
    --key-alg rsa --key-size 2048 --hash-alg sha256 \
    --rot-key "$rot_key" \
    --trusted-world-key "$TEST_KEYS/trusted_world_key.pem" \
    --non-trusted-world-key "$TEST_KEYS/non_trusted_world_key.pem" \
    --tb-fw-cert "$out/tb_fw.crt" \
    --soc-fw-key "$TEST_KEYS/bl31_key.pem" \
    --soc-fw-cert "$out/soc_fw_content.crt" \
    --soc-fw-key-cert "$out/soc_fw_key.crt" \
    --tos-fw-key "$TEST_KEYS/bl32_key.pem" \
    --tos-fw-cert "$out/tos_fw_content.crt" \
    --tos-fw-key-cert "$out/tos_fw_key.crt" \
    --nt-fw-key "$TEST_KEYS/bl33_key.pem" \
    --nt-fw-cert "$out/nt_fw_content.crt" \
    --nt-fw-key-cert "$out/nt_fw_key.crt" \
    --tb-fw "$bl2" \
    --soc-fw "$TFA_OUT/bl31.bin" \
    --tos-fw "$tee/tee-header_v2.bin" \
    --nt-fw "$UBOOT_OUT/u-boot.bin" >/dev/null

"$TFA_OUT/tools/fiptool/fiptool" create \
    --tos-fw-extra1 "$tee/tee-pager_v2.bin" \
    --tos-fw-extra2 "$tee/tee-pageable_v2.bin" \
    --trusted-key-cert "$out/trusted_key.crt" \
    --tb-fw-cert "$out/tb_fw.crt" \
    --soc-fw-cert "$out/soc_fw_content.crt" \
    --soc-fw-key-cert "$out/soc_fw_key.crt" \
    --tos-fw-cert "$out/tos_fw_content.crt" \
    --tos-fw-key-cert "$out/tos_fw_key.crt" \
    --nt-fw-cert "$out/nt_fw_content.crt" \
    --nt-fw-key-cert "$out/nt_fw_key.crt" \
    --tb-fw "$bl2" \
    --soc-fw "$TFA_OUT/bl31.bin" \
    --tos-fw "$tee/tee-header_v2.bin" \
    --nt-fw "$UBOOT_OUT/u-boot.bin" \
    "$out/fip.bin" >/dev/null
