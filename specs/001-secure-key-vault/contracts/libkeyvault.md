# Contract: libkeyvault C API v1

Library `libkeyvault.so.1`, header `<keyvault.h>`. Thread-safe per context; one context per
thread is recommended. Depends on `libteec` only.

```c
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
int kv_sign(kv_ctx *ctx, const void *data, size_t len, unsigned char *sig, size_t *sig_len);
int kv_sign_digest(kv_ctx *ctx, const unsigned char digest[32],
		   unsigned char *sig, size_t *sig_len);

const char *kv_strerror(int status);
```

## Rules

- `*len` / `*sig_len` are in/out: buffer size in, bytes written out. Too small →
  `KV_ERR_ARG` and the required size in `*len`.
- `kv_sign` accepts any `len`, including 0; data never leaves the process (only the digest
  goes to the TA).
- Every TEE error maps to one `kv_status` (table in `docs/KEYVAULT_API.md`); no function
  returns raw `TEEC_Result`.
- `kv_open` fails with `KV_ERR_VERSION` if the TA reports a different major version, and
  with the mapped storage error if the TA cannot read the key state.
- `KV_ERR_INTEGRITY` (from `TEE_ERROR_CORRUPT_OBJECT`) is reported
  once: the corrupt data is then gone and later calls return `KV_ERR_NO_KEY`. A caller
  must report or log the integrity error when it gets it, because a later `KV_ERR_NO_KEY`
  looks the same as on a new device.
- No function returns, logs, or stores private key material (it never reaches this library).

## Versioning

Soname major = API major. Adding functions or status codes → minor; changing signatures or
meanings → major (`libkeyvault.so.2`).
