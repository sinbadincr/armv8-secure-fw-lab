// SPDX-License-Identifier: BSD-2-Clause
/*
 * Key Vault TA: one ECDSA P-256 device key in secure storage, held in the
 * Secure world (specs/001-secure-key-vault/contracts/keyvault-ta.md,
 * data-model.md "Device key").
 *
 * No command returns the private value or anything derived from it other
 * than a signature.
 */
#include <string.h>
#include <tee_internal_api.h>
#include <tee_internal_api_extensions.h>

#include <keyvault_ta.h>

TEE_Result TA_CreateEntryPoint(void)
{
	return TEE_SUCCESS;
}

void TA_DestroyEntryPoint(void)
{
}

TEE_Result TA_OpenSessionEntryPoint(uint32_t param_types,
				    TEE_Param params[4],
				    void **sess_ctx)
{
	(void)params;
	(void)sess_ctx;

	if (param_types != TEE_PARAM_TYPES(TEE_PARAM_TYPE_NONE,
					   TEE_PARAM_TYPE_NONE,
					   TEE_PARAM_TYPE_NONE,
					   TEE_PARAM_TYPE_NONE))
		return TEE_ERROR_BAD_PARAMETERS;
	return TEE_SUCCESS;
}

void TA_CloseSessionEntryPoint(void *sess_ctx)
{
	(void)sess_ctx;
}

/* Fixed object ID of the device key (data-model.md, Device key.Object ID). */
static const char key_id[] = "skv.device-key.v1";
#define KEY_ID_LEN (sizeof(key_id) - 1)

#define PARAMS(t0, t1) \
	TEE_PARAM_TYPES(TEE_PARAM_TYPE_ ## t0, TEE_PARAM_TYPE_ ## t1, \
			TEE_PARAM_TYPE_NONE, TEE_PARAM_TYPE_NONE)

/*
 * Open the key for reading. TEE_SUCCESS: *obj is the handle. A missing key is
 * TEE_ERROR_ITEM_NOT_FOUND; every other result, such as
 * TEE_ERROR_CORRUPT_OBJECT, is returned as OP-TEE gave it. OP-TEE panics the
 * TA for failures outside its list (docs/design/keyvault-ta.md).
 */
static TEE_Result open_key(TEE_ObjectHandle *obj)
{
	return TEE_OpenPersistentObject(TEE_STORAGE_PRIVATE, key_id,
					KEY_ID_LEN, TEE_DATA_FLAG_ACCESS_READ,
					obj);
}

/*
 * Generate a key pair in a transient object and store it under the fixed ID
 * without TEE_DATA_FLAG_OVERWRITE, so an existing key is never replaced.
 * *existed is set when the name was taken.
 */
static TEE_Result create_key(bool *existed)
{
	TEE_ObjectHandle key = TEE_HANDLE_NULL;
	TEE_ObjectHandle stored = TEE_HANDLE_NULL;
	TEE_Attribute attr;
	TEE_Result res;

	*existed = false;

	res = TEE_AllocateTransientObject(TEE_TYPE_ECDSA_KEYPAIR, 256, &key);
	if (res != TEE_SUCCESS)
		return res;

	TEE_InitValueAttribute(&attr, TEE_ATTR_ECC_CURVE,
			       TEE_ECC_CURVE_NIST_P256, 0);
	res = TEE_GenerateKey(key, 256, &attr, 1);
	if (res != TEE_SUCCESS)
		goto out;

	/*
	 * A new object allows every usage, and "extractable" would let the
	 * private value be read. Keep only signing and verifying; the stored
	 * object inherits this.
	 */
	res = TEE_RestrictObjectUsage1(key, TEE_USAGE_SIGN | TEE_USAGE_VERIFY);
	if (res != TEE_SUCCESS)
		goto out;

	res = TEE_CreatePersistentObject(TEE_STORAGE_PRIVATE, key_id,
					 KEY_ID_LEN, TEE_DATA_FLAG_ACCESS_READ,
					 key, NULL, 0, &stored);
	if (res == TEE_SUCCESS)
		TEE_CloseObject(stored);
	else if (res == TEE_ERROR_ACCESS_CONFLICT) {
		*existed = true;
		res = TEE_SUCCESS;
	}
out:
	TEE_FreeTransientObject(key);
	return res;
}

static TEE_Result cmd_get_info(uint32_t param_types, TEE_Param params[4])
{
	TEE_ObjectHandle obj = TEE_HANDLE_NULL;
	TEE_Result res;
	uint32_t state;

	if (param_types != PARAMS(VALUE_OUTPUT, NONE))
		return TEE_ERROR_BAD_PARAMETERS;

	/* A storage error is returned, never turned into "absent". */
	res = open_key(&obj);
	if (res == TEE_SUCCESS) {
		TEE_CloseObject(obj);
		state = KV_KEY_PRESENT;
	} else if (res == TEE_ERROR_ITEM_NOT_FOUND) {
		state = KV_KEY_ABSENT;
	} else {
		return res;
	}

	params[0].value.a = KV_TA_INTERFACE_VERSION;
	params[0].value.b = state;
	return TEE_SUCCESS;
}

static TEE_Result cmd_provision(uint32_t param_types, TEE_Param params[4])
{
	TEE_ObjectHandle obj = TEE_HANDLE_NULL;
	bool existed;
	TEE_Result res;

	if (param_types != PARAMS(VALUE_OUTPUT, NONE))
		return TEE_ERROR_BAD_PARAMETERS;

	res = open_key(&obj);
	if (res == TEE_SUCCESS) {
		TEE_CloseObject(obj);
		existed = true;
	} else if (res == TEE_ERROR_ITEM_NOT_FOUND) {
		res = create_key(&existed);
		if (res != TEE_SUCCESS)
			return res;
	} else {
		return res;
	}

	params[0].value.a = existed ? 1 : 0;
	return TEE_SUCCESS;
}

/*
 * Read coordinate ATTR into out, KV_COORD bytes, right-aligned.
 * TEE_GetObjectBufferAttribute returns the shortest big-endian form, which
 * can be shorter than 32 bytes (docs/design/keyvault-ta.md), so each
 * coordinate is padded with zeros on the left.
 */
#define KV_COORD 32
static TEE_Result get_coord(TEE_ObjectHandle obj, uint32_t attr, uint8_t *out)
{
	uint8_t tmp[KV_COORD];
	size_t len = sizeof(tmp);
	TEE_Result res;

	res = TEE_GetObjectBufferAttribute(obj, attr, tmp, &len);
	if (res != TEE_SUCCESS)
		return res;
	if (len > KV_COORD)
		return TEE_ERROR_GENERIC;
	memset(out, 0, KV_COORD - len);
	memcpy(out + KV_COORD - len, tmp, len);
	return TEE_SUCCESS;
}

static TEE_Result cmd_get_pubkey(uint32_t param_types, TEE_Param params[4])
{
	TEE_ObjectHandle obj = TEE_HANDLE_NULL;
	uint8_t point[KV_PUBKEY_SIZE];
	TEE_Result res;

	if (param_types != PARAMS(MEMREF_OUTPUT, NONE))
		return TEE_ERROR_BAD_PARAMETERS;
	if (params[0].memref.size < KV_PUBKEY_SIZE) {
		params[0].memref.size = KV_PUBKEY_SIZE;
		return TEE_ERROR_SHORT_BUFFER;
	}

	res = open_key(&obj);
	if (res != TEE_SUCCESS)
		return res;

	point[0] = 0x04;
	res = get_coord(obj, TEE_ATTR_ECC_PUBLIC_VALUE_X, point + 1);
	if (res == TEE_SUCCESS)
		res = get_coord(obj, TEE_ATTR_ECC_PUBLIC_VALUE_Y,
				point + 1 + KV_COORD);
	TEE_CloseObject(obj);
	if (res != TEE_SUCCESS)
		return res;

	memcpy(params[0].memref.buffer, point, KV_PUBKEY_SIZE);
	params[0].memref.size = KV_PUBKEY_SIZE;
	return TEE_SUCCESS;
}

static TEE_Result cmd_sign_digest(uint32_t param_types, TEE_Param params[4])
{
	TEE_ObjectHandle obj = TEE_HANDLE_NULL;
	TEE_OperationHandle op = TEE_HANDLE_NULL;
	uint8_t digest[KV_DIGEST_SIZE];
	uint8_t sig[KV_RAWSIG_SIZE];
	size_t sig_len = sizeof(sig);
	TEE_Result res;

	if (param_types != PARAMS(MEMREF_INPUT, MEMREF_OUTPUT))
		return TEE_ERROR_BAD_PARAMETERS;
	if (params[0].memref.size != KV_DIGEST_SIZE)
		return TEE_ERROR_BAD_PARAMETERS;
	if (params[1].memref.size < KV_RAWSIG_SIZE) {
		params[1].memref.size = KV_RAWSIG_SIZE;
		return TEE_ERROR_SHORT_BUFFER;
	}

	/* The digest is copied into TA memory before it is used. */
	memcpy(digest, params[0].memref.buffer, KV_DIGEST_SIZE);

	res = open_key(&obj);
	if (res != TEE_SUCCESS)
		return res;

	res = TEE_AllocateOperation(&op, TEE_ALG_ECDSA_SHA256, TEE_MODE_SIGN,
				    256);
	if (res != TEE_SUCCESS)
		goto out;
	res = TEE_SetOperationKey(op, obj);
	if (res != TEE_SUCCESS)
		goto out;
	res = TEE_AsymmetricSignDigest(op, NULL, 0, digest, sizeof(digest),
				       sig, &sig_len);
	if (res == TEE_SUCCESS && sig_len != KV_RAWSIG_SIZE)
		res = TEE_ERROR_GENERIC;
	if (res == TEE_SUCCESS) {
		memcpy(params[1].memref.buffer, sig, KV_RAWSIG_SIZE);
		params[1].memref.size = KV_RAWSIG_SIZE;
	}
out:
	if (op != TEE_HANDLE_NULL)
		TEE_FreeOperation(op);
	TEE_CloseObject(obj);
	TEE_MemFill(sig, 0, sizeof(sig));
	TEE_MemFill(digest, 0, sizeof(digest));
	return res;
}

/* Total size of the memref parameters: the "len" of the log line. */
static uint32_t memref_len(uint32_t param_types, TEE_Param params[4])
{
	uint32_t len = 0, i;

	for (i = 0; i < 4; i++) {
		switch (TEE_PARAM_TYPE_GET(param_types, i)) {
		case TEE_PARAM_TYPE_MEMREF_INPUT:
		case TEE_PARAM_TYPE_MEMREF_OUTPUT:
		case TEE_PARAM_TYPE_MEMREF_INOUT:
			len += params[i].memref.size;
			break;
		default:
			break;
		}
	}
	return len;
}

TEE_Result TA_InvokeCommandEntryPoint(void *sess_ctx, uint32_t cmd_id,
				      uint32_t param_types,
				      TEE_Param params[4])
{
	TEE_Result res;

	(void)sess_ctx;

	switch (cmd_id) {
	case KV_CMD_GET_INFO:
		res = cmd_get_info(param_types, params);
		break;
	case KV_CMD_PROVISION:
		res = cmd_provision(param_types, params);
		break;
	case KV_CMD_GET_PUBKEY:
		res = cmd_get_pubkey(param_types, params);
		break;
	case KV_CMD_SIGN_DIGEST:
		res = cmd_sign_digest(param_types, params);
		break;
	default:
		res = TEE_ERROR_NOT_SUPPORTED;
		break;
	}

	/* The only log format the contract allows: no data, only sizes. */
	IMSG("KV: cmd=%u len=%u res=0x%x", (unsigned int)cmd_id,
	     (unsigned int)memref_len(param_types, params),
	     (unsigned int)res);
	return res;
}
