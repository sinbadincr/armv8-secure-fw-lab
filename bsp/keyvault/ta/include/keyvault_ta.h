/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Key Vault TA command interface v1 (specs/001-secure-key-vault/contracts/
 * keyvault-ta.md, docs/KEYVAULT_API.md). Shared by the TA and libkeyvault.
 */
#ifndef KEYVAULT_TA_H
#define KEYVAULT_TA_H

/* d8628cca-672c-4e11-9231-2c03e5df2ae3 */
#define TA_KEYVAULT_UUID \
	{ 0xd8628cca, 0x672c, 0x4e11, \
	  { 0x92, 0x31, 0x2c, 0x03, 0xe5, 0xdf, 0x2a, 0xe3 } }

/* Interface version reported by KV_CMD_GET_INFO: major in the high 16 bits. */
#define KV_TA_INTERFACE_VERSION	0x00010000

#define KV_CMD_GET_INFO		0 /* out: value a = version, b = key state */
#define KV_CMD_PROVISION	1 /* out: value a = 0 created, 1 existed */
#define KV_CMD_GET_PUBKEY	2 /* out: memref >= 65 bytes, 0x04 || X || Y */
#define KV_CMD_SIGN_DIGEST	3 /* in: memref 32 bytes; out: memref >= 64, r || s */

#define KV_KEY_ABSENT		0
#define KV_KEY_PRESENT		1

#define KV_PUBKEY_SIZE		65
#define KV_DIGEST_SIZE		32
#define KV_RAWSIG_SIZE		64

#endif /* KEYVAULT_TA_H */
