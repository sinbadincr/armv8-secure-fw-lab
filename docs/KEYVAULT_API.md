# Key Vault interfaces

| Interface | Version | For |
|-----------|---------|-----|
| TA commands | 1.0 | `libkeyvault` |
| C library `libkeyvault.so.1` | 1.0 | applications |
| `keyvault` command | 1.0.0 | users and scripts |

The device holds one ECDSA P-256 key, generated inside the Trusted Application (TA).
No interface returns the private key.

This document is published before the code (constitution Principle II). The OP-TEE
behaviour it describes comes from reading the source unless noted as observed; see
[design/keyvault-ta.md](design/keyvault-ta.md).

## Known limitations

1. **A supplicant that hangs still blocks requests.** While `tee-supplicant` is
   not running, a request fails at once (our kernel patch in
   `bsp/patches/linux/`; upstream Linux makes it wait). A supplicant that is
   running but stuck is not detected. A program started right after the
   supplicant may get the error until the supplicant has opened its device.
2. **Some storage failures are reported as an internal error.** OP-TEE panics a TA
   when opening or creating a stored object fails in an unexpected way, for example
   a damaged header of the storage directory file or a failing file operation. The
   caller gets `TEE_ERROR_TARGET_DEAD`, which maps to `KV_ERR_INTERNAL`.
3. **The integrity error is reported once.** OP-TEE deletes the data it finds
   corrupt. Later calls behave as on a device without a key.

## TA command interface

- **UUID**: `d8628cca-672c-4e11-9231-2c03e5df2ae3`

  ```c
  #define TA_KEYVAULT_UUID \
  	{ 0xd8628cca, 0x672c, 0x4e11, \
  	  { 0x92, 0x31, 0x2c, 0x03, 0xe5, 0xdf, 0x2a, 0xe3 } }
  ```

- **Transport**: GlobalPlatform TEE Client API, login `TEEC_LOGIN_PUBLIC`.
- **Instance**: single instance, multi session; commands are serialized.
- **Intended caller**: `libkeyvault`. Other callers are possible but unsupported.

### Commands

| ID | Name | params[0] | params[1] | Result |
|----|------|-----------|-----------|--------|
| 0 | `KV_CMD_GET_INFO` | `VALUE_OUTPUT`: a = interface version (`0x00010000` = 1.0), b = key state (0 absent, 1 present) | none | `TEE_SUCCESS`; a storage error is returned as such, never as "absent" |
| 1 | `KV_CMD_PROVISION` | `VALUE_OUTPUT`: a = 0 created, 1 already existed | none | `TEE_SUCCESS` |
| 2 | `KV_CMD_GET_PUBKEY` | `MEMREF_OUTPUT`: at least 65 bytes; filled with `0x04 \|\| X \|\| Y` | none | `TEE_SUCCESS` |
| 3 | `KV_CMD_SIGN_DIGEST` | `MEMREF_INPUT`: exactly 32 bytes (SHA-256 digest) | `MEMREF_OUTPUT`: at least 64 bytes; filled with `r \|\| s` | `TEE_SUCCESS` |

Unused parameters have type `NONE`.

### Errors

| Condition | Return |
|-----------|--------|
| Unknown command ID | `TEE_ERROR_NOT_SUPPORTED` |
| Wrong parameter types, or digest size other than 32 | `TEE_ERROR_BAD_PARAMETERS` |
| Output buffer too small | `TEE_ERROR_SHORT_BUFFER`, size set to the required one |
| No key (commands 2 and 3) | `TEE_ERROR_ITEM_NOT_FOUND` |
| Stored key altered, or from another device (first access only) | `TEE_ERROR_CORRUPT_OBJECT` |
| Storage full | `TEE_ERROR_STORAGE_NO_SPACE` |
| Storage reports itself unavailable | `TEE_ERROR_STORAGE_NOT_AVAILABLE` |
| Unexpected storage failure | the TA panics; the caller gets `TEE_ERROR_TARGET_DEAD` |

After the integrity error `GET_INFO` reports absent, commands 2 and 3 return
`TEE_ERROR_ITEM_NOT_FOUND`, and `PROVISION` creates a new key.

### Security rules

- No command, parameter or log message carries the private value, or any buffer
  derived from it other than a signature.
- Inputs are copied into TA memory before use; sizes are checked before any copy.
- No build, debug or release, logs key material, digests or signature inputs. TA
  log messages use only the format `KV: cmd=<n> len=<n> res=0x<hex>`.

## C library

Header `<keyvault.h>`, library `libkeyvault.so.1`, depends on `libteec` only. Use
one context per thread.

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
int kv_sign(kv_ctx *ctx, const void *data, size_t len,
	    unsigned char *sig, size_t *sig_len);
int kv_sign_digest(kv_ctx *ctx, const unsigned char digest[32],
		   unsigned char *sig, size_t *sig_len);

const char *kv_strerror(int status);
```

- `*len` and `*sig_len` are in/out: buffer size in, bytes written out. If the
  buffer is too small the function returns `KV_ERR_ARG` and sets the required size.
- `kv_sign` accepts any `len`, including 0. Only the digest goes to the TA.
- `kv_open` fails with `KV_ERR_VERSION` if the TA reports another major version,
  and with the mapped storage error if the TA cannot read the key state.
- `KV_ERR_INTEGRITY` is reported once. The caller must report or log it, because
  the `KV_ERR_NO_KEY` that follows looks the same as on a new device.
- No function returns a raw `TEEC_Result`, and none returns, logs or stores private
  key material.

## `keyvault` command

Runs on the device. The user must be allowed to open `/dev/tee0` (group `tee`, or
root).

| Command | Effect | Output |
|---------|--------|--------|
| `keyvault provision` | create the device key if absent | `created` or `exists` on stdout |
| `keyvault status` | report key state and versions | `key: present` or `key: absent`, then `ta-interface: 1.0` and `cli: 1.0.0` |
| `keyvault pubkey [-o FILE] [--der]` | export the public key | PEM (default) or DER, to FILE or stdout |
| `keyvault sign -i FILE -o SIGFILE` | sign FILE (`-` = stdin) | DER signature in SIGFILE |
| `keyvault --version` | print the version | `keyvault 1.0.0` |

Errors go to stderr as `keyvault: <kv_strerror text>`. Exit codes are in the table
below; success is 0.

To check a signature on another machine:

```sh
openssl dgst -sha256 -verify pub.pem -signature data.sig data
```

## Error mapping

The meaning of a TEE code depends on the call that returned it.

| Call | TEE result (origin) | `kv_status` | Exit |
|------|---------------------|-------------|------|
| `TEEC_InitializeContext` | any failure | `KV_ERR_TEE` | 5 |
| open session | `TEEC_ERROR_BUSY` | `KV_ERR_BUSY` | 5 |
| open session | `TEEC_ERROR_TARGET_DEAD` | `KV_ERR_INTERNAL` | 70 |
| open session | `TEE_ERROR_CORRUPT_OBJECT` (OP-TEE found its storage altered, or written by another device, before it started the TA) | `KV_ERR_INTEGRITY` | 3 |
| open session | any other failure, including `TEEC_ERROR_ITEM_NOT_FOUND` (TA not installed) and `TEEC_ERROR_OUT_OF_MEMORY` (`tee-supplicant` not running) | `KV_ERR_TEE` | 5 |
| invoke | `TEEC_SUCCESS` | `KV_OK`, or `KV_EXISTS` when `PROVISION` returns a = 1 | 0 |
| invoke | `TEEC_ERROR_ITEM_NOT_FOUND` (trusted application), commands 2 and 3 | `KV_ERR_NO_KEY` | 2 |
| invoke | `TEE_ERROR_CORRUPT_OBJECT` | `KV_ERR_INTEGRITY` | 3 |
| invoke | `TEEC_ERROR_STORAGE_NOT_AVAILABLE`, `TEEC_ERROR_STORAGE_NO_SPACE` | `KV_ERR_STORAGE` | 4 |
| invoke | `TEEC_ERROR_BUSY` | `KV_ERR_BUSY` | 5 |
| invoke | `TEEC_ERROR_COMMUNICATION`, or any failure with origin `TEEC_ORIGIN_COMMS` | `KV_ERR_TEE` | 5 |
| invoke | anything else, including `TEEC_ERROR_TARGET_DEAD` | `KV_ERR_INTERNAL` | 70 |

Statuses that do not come from a TEE result:

| `kv_status` | Cause | Exit |
|-------------|-------|------|
| `KV_ERR_ARG` | bad argument to the library; the command checks its own arguments first, so there it is a bug | 70 |
| `KV_ERR_VERSION` | TA and library versions do not match | 70 |
| none | wrong command line | 1 |
| none | input or output file cannot be read or written | 6 |

An integrity error (exit 3) can come from any command, at the start of the session or
from the TA, and only once: the next `sign` or `pubkey` exits 2, and `provision` creates a new key with a
different public key.

## Versioning

- **TA**: `KV_CMD_GET_INFO` reports the interface version. New commands raise the
  minor version; changed or removed commands raise the major version and need a new
  UUID.
- **Library**: soname major equals API major. New functions or status codes raise
  the minor version; changed signatures or meanings raise the major version.
- **Command**: commands, options, exit codes and output formats are the interface.
  Adding one raises the minor version; changing one raises the major version.
