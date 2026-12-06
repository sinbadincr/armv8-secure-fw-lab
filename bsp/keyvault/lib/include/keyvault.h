/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * libkeyvault C API v1 (specs/001-secure-key-vault/contracts/libkeyvault.md,
 * docs/KEYVAULT_API.md). Talks to the Key Vault TA through libteec. The private
 * key never leaves the Secure world.
 */
#ifndef KEYVAULT_H
#define KEYVAULT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KV_API_VERSION_MAJOR 1
#define KV_API_VERSION_MINOR 0

typedef struct kv_ctx kv_ctx;

enum kv_status {
	KV_OK = 0,
	KV_EXISTS = 1,           /* provision: key already present (not an error) */
	KV_ERR_NO_KEY = -1,      /* no key provisioned */
	KV_ERR_INTEGRITY = -2,   /* stored key altered or bound to another device */
	KV_ERR_STORAGE = -3,     /* secure storage unavailable or full */
	KV_ERR_BUSY = -4,        /* TEE busy; retry */
	KV_ERR_TEE = -5,         /* TEE not reachable */
	KV_ERR_ARG = -6,         /* invalid argument or buffer too small */
	KV_ERR_VERSION = -7,     /* TA interface major version not supported */
	KV_ERR_INTERNAL = -8,
};

int kv_open(kv_ctx **ctx);
void kv_close(kv_ctx *ctx);

int kv_provision(kv_ctx *ctx);   /* KV_OK (created) or KV_EXISTS */
int kv_key_present(kv_ctx *ctx, int *present);

/* Public key. DER SubjectPublicKeyInfo (91 bytes) or PEM (NUL-terminated). */
int kv_pubkey_der(kv_ctx *ctx, unsigned char *buf, size_t *len);
int kv_pubkey_pem(kv_ctx *ctx, char *buf, size_t *len);

/* Sign: SHA-256 over data, ECDSA P-256, DER ECDSA-Sig-Value (<= 72 bytes). */
int kv_sign(kv_ctx *ctx, const void *data, size_t len,
	    unsigned char *sig, size_t *sig_len);
int kv_sign_digest(kv_ctx *ctx, const unsigned char digest[32],
		   unsigned char *sig, size_t *sig_len);

const char *kv_strerror(int status);

#ifdef __cplusplus
}
#endif

#endif /* KEYVAULT_H */
