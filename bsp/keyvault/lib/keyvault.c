// SPDX-License-Identifier: BSD-2-Clause
/*
 * libkeyvault: client of the Key Vault TA (contracts/libkeyvault.md). The error
 * mapping is the table in docs/KEYVAULT_API.md.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <tee_client_api.h>

#include <keyvault_ta.h>

#include "der.h"
#include "include/keyvault.h"
#include "sha256.h"

#define KV_API __attribute__((visibility("default")))

/* Results of the Trusted OS that the client header does not define. */
#define KV_TEE_ERROR_CORRUPT_OBJECT	0xF0100001
#define KV_TEE_ERROR_STORAGE_NO_SPACE	0xFFFF3041

struct kv_ctx {
	TEEC_Context ctx;
	TEEC_Session sess;
};

/* Status for a failed TEEC_OpenSession. */
static int map_open(TEEC_Result res)
{
	switch (res) {
	case TEEC_ERROR_BUSY:
		return KV_ERR_BUSY;
	case TEEC_ERROR_TARGET_DEAD:
		return KV_ERR_INTERNAL;
	case KV_TEE_ERROR_CORRUPT_OBJECT:
		/*
		 * OP-TEE reads its secure storage before it starts the TA. Storage
		 * that was altered, or written by a device with another secret,
		 * fails there.
		 */
		return KV_ERR_INTEGRITY;
	default:
		return KV_ERR_TEE;
	}
}

/* Status for a TEEC_InvokeCommand that returned RES. */
static int map_invoke(TEEC_Result res, uint32_t origin, uint32_t cmd)
{
	if (res == TEEC_SUCCESS)
		return KV_OK;
	if (res == TEEC_ERROR_COMMUNICATION || origin == TEEC_ORIGIN_COMMS)
		return KV_ERR_TEE;

	switch (res) {
	case TEEC_ERROR_ITEM_NOT_FOUND:
		if (origin == TEEC_ORIGIN_TRUSTED_APP &&
		    (cmd == KV_CMD_GET_PUBKEY || cmd == KV_CMD_SIGN_DIGEST))
			return KV_ERR_NO_KEY;
		return KV_ERR_INTERNAL;
	case KV_TEE_ERROR_CORRUPT_OBJECT:
		return KV_ERR_INTEGRITY;
	case TEEC_ERROR_STORAGE_NOT_AVAILABLE:
	case KV_TEE_ERROR_STORAGE_NO_SPACE:
		return KV_ERR_STORAGE;
	case TEEC_ERROR_BUSY:
		return KV_ERR_BUSY;
	default:
		return KV_ERR_INTERNAL;
	}
}

/* One command with at most two parameters, already filled in OP. */
static int invoke(kv_ctx *ctx, uint32_t cmd, TEEC_Operation *op)
{
	uint32_t origin = 0;
	TEEC_Result res;

	res = TEEC_InvokeCommand(&ctx->sess, cmd, op, &origin);
	return map_invoke(res, origin, cmd);
}

static int get_info(kv_ctx *ctx, uint32_t *version, uint32_t *state)
{
	TEEC_Operation op;
	int st;

	memset(&op, 0, sizeof(op));
	op.paramTypes = TEEC_PARAM_TYPES(TEEC_VALUE_OUTPUT, TEEC_NONE,
					 TEEC_NONE, TEEC_NONE);
	st = invoke(ctx, KV_CMD_GET_INFO, &op);
	if (st != KV_OK)
		return st;
	*version = op.params[0].value.a;
	*state = op.params[0].value.b;
	return KV_OK;
}

KV_API int kv_open(kv_ctx **out)
{
	TEEC_UUID uuid = TA_KEYVAULT_UUID;
	uint32_t origin = 0, version, state;
	kv_ctx *ctx;
	TEEC_Result res;
	int st;

	if (!out)
		return KV_ERR_ARG;
	*out = NULL;

	ctx = calloc(1, sizeof(*ctx));
	if (!ctx)
		return KV_ERR_INTERNAL;

	if (TEEC_InitializeContext(NULL, &ctx->ctx) != TEEC_SUCCESS) {
		free(ctx);
		return KV_ERR_TEE;
	}
	res = TEEC_OpenSession(&ctx->ctx, &ctx->sess, &uuid,
			       TEEC_LOGIN_PUBLIC, NULL, NULL, &origin);
	if (res != TEEC_SUCCESS) {
		st = map_open(res);
		goto err_ctx;
	}

	/* The key state is read now, so a storage problem shows up here. */
	st = get_info(ctx, &version, &state);
	if (st != KV_OK)
		goto err_sess;
	if ((version >> 16) != KV_API_VERSION_MAJOR) {
		st = KV_ERR_VERSION;
		goto err_sess;
	}

	*out = ctx;
	return KV_OK;

err_sess:
	TEEC_CloseSession(&ctx->sess);
err_ctx:
	TEEC_FinalizeContext(&ctx->ctx);
	free(ctx);
	return st;
}

KV_API void kv_close(kv_ctx *ctx)
{
	if (!ctx)
		return;
	TEEC_CloseSession(&ctx->sess);
	TEEC_FinalizeContext(&ctx->ctx);
	free(ctx);
}

KV_API int kv_provision(kv_ctx *ctx)
{
	TEEC_Operation op;
	int st;

	if (!ctx)
		return KV_ERR_ARG;
	memset(&op, 0, sizeof(op));
	op.paramTypes = TEEC_PARAM_TYPES(TEEC_VALUE_OUTPUT, TEEC_NONE,
					 TEEC_NONE, TEEC_NONE);
	st = invoke(ctx, KV_CMD_PROVISION, &op);
	if (st != KV_OK)
		return st;
	return op.params[0].value.a == 1 ? KV_EXISTS : KV_OK;
}

KV_API int kv_key_present(kv_ctx *ctx, int *present)
{
	uint32_t version, state;
	int st;

	if (!ctx || !present)
		return KV_ERR_ARG;
	st = get_info(ctx, &version, &state);
	if (st != KV_OK)
		return st;
	*present = state == KV_KEY_PRESENT;
	return KV_OK;
}

/* The uncompressed public point from the TA. */
static int get_point(kv_ctx *ctx, uint8_t point[KV_POINT_SIZE])
{
	TEEC_Operation op;
	int st;

	memset(&op, 0, sizeof(op));
	op.paramTypes = TEEC_PARAM_TYPES(TEEC_MEMREF_TEMP_OUTPUT, TEEC_NONE,
					 TEEC_NONE, TEEC_NONE);
	op.params[0].tmpref.buffer = point;
	op.params[0].tmpref.size = KV_POINT_SIZE;
	st = invoke(ctx, KV_CMD_GET_PUBKEY, &op);
	if (st != KV_OK)
		return st;
	if (op.params[0].tmpref.size != KV_POINT_SIZE || point[0] != 0x04)
		return KV_ERR_INTERNAL;
	return KV_OK;
}

KV_API int kv_pubkey_der(kv_ctx *ctx, unsigned char *buf, size_t *len)
{
	uint8_t point[KV_POINT_SIZE];
	int st;

	if (!ctx || !buf || !len)
		return KV_ERR_ARG;
	if (*len < KV_DER_SPKI_LEN) {
		*len = KV_DER_SPKI_LEN;
		return KV_ERR_ARG;
	}
	st = get_point(ctx, point);
	if (st != KV_OK)
		return st;
	kv_der_p256_spki(point, buf);
	*len = KV_DER_SPKI_LEN;
	return KV_OK;
}

KV_API int kv_pubkey_pem(kv_ctx *ctx, char *buf, size_t *len)
{
	uint8_t point[KV_POINT_SIZE], der[KV_DER_SPKI_LEN];
	int st;

	if (!ctx || !buf || !len)
		return KV_ERR_ARG;
	st = get_point(ctx, point);
	if (st != KV_OK)
		return st;
	kv_der_p256_spki(point, der);
	return kv_pem_public_key(der, buf, len) == 0 ? KV_OK : KV_ERR_ARG;
}

KV_API int kv_sign_digest(kv_ctx *ctx, const unsigned char digest[32],
			  unsigned char *sig, size_t *sig_len)
{
	uint8_t din[KV_SHA256_DIGEST_SIZE], raw[KV_RAWSIG_SIZE];
	uint8_t der[KV_DER_SIG_MAX];
	TEEC_Operation op;
	size_t n;
	int st;

	if (!ctx || !digest || !sig || !sig_len)
		return KV_ERR_ARG;

	memcpy(din, digest, sizeof(din));
	memset(&op, 0, sizeof(op));
	op.paramTypes = TEEC_PARAM_TYPES(TEEC_MEMREF_TEMP_INPUT,
					 TEEC_MEMREF_TEMP_OUTPUT, TEEC_NONE,
					 TEEC_NONE);
	op.params[0].tmpref.buffer = din;
	op.params[0].tmpref.size = sizeof(din);
	op.params[1].tmpref.buffer = raw;
	op.params[1].tmpref.size = sizeof(raw);
	st = invoke(ctx, KV_CMD_SIGN_DIGEST, &op);
	if (st != KV_OK)
		return st;
	if (op.params[1].tmpref.size != KV_RAWSIG_SIZE)
		return KV_ERR_INTERNAL;

	/* The DER length depends on the signature, so it is known only now. */
	n = kv_der_ecdsa_sig(raw, der);
	if (*sig_len < n) {
		*sig_len = n;
		return KV_ERR_ARG;
	}
	memcpy(sig, der, n);
	*sig_len = n;
	return KV_OK;
}

KV_API int kv_sign(kv_ctx *ctx, const void *data, size_t len,
		   unsigned char *sig, size_t *sig_len)
{
	struct kv_sha256 h;
	uint8_t digest[KV_SHA256_DIGEST_SIZE];

	if (!ctx || (!data && len) || !sig || !sig_len)
		return KV_ERR_ARG;

	/* Only the digest goes to the TA. */
	kv_sha256_init(&h);
	kv_sha256_update(&h, data, len);
	kv_sha256_final(&h, digest);
	return kv_sign_digest(ctx, digest, sig, sig_len);
}

KV_API const char *kv_strerror(int status)
{
	switch (status) {
	case KV_OK:
		return "success";
	case KV_EXISTS:
		return "key already present";
	case KV_ERR_NO_KEY:
		return "no key provisioned";
	case KV_ERR_INTEGRITY:
		return "stored key was altered or belongs to another device";
	case KV_ERR_STORAGE:
		return "secure storage unavailable or full";
	case KV_ERR_BUSY:
		return "TEE busy, try again";
	case KV_ERR_TEE:
		return "TEE not reachable";
	case KV_ERR_ARG:
		return "invalid argument or buffer too small";
	case KV_ERR_VERSION:
		return "Key Vault TA version not supported";
	case KV_ERR_INTERNAL:
		return "internal error";
	default:
		return "unknown status";
	}
}
