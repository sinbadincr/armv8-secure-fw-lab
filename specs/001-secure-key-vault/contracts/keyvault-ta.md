# Contract: Key Vault TA command interface v1

Provider: Key Vault Trusted Application (OP-TEE). Consumer: `libkeyvault` only (other
callers are possible but unsupported). Transport: GlobalPlatform TEE Client API.

- **TA UUID**: `d8628cca-672c-4e11-9231-2c03e5df2ae3`, also in `docs/KEYVAULT_API.md` and
  `bsp/keyvault/ta/include/keyvault_ta.h`.
- **Login**: `TEEC_LOGIN_PUBLIC`.
- **Instance**: single instance, multi session; commands are serialized.

## Commands

| ID | Name | params[0] | params[1] | Result |
|----|------|-----------|-----------|--------|
| 0 | `KV_CMD_GET_INFO` | `VALUE_OUTPUT`: a = interface version (`0x00010000` = 1.0), b = key state (0 absent, 1 present) | — | `TEE_SUCCESS`; storage errors below, never reported as "absent" |
| 1 | `KV_CMD_PROVISION` | `VALUE_OUTPUT`: a = 0 created, 1 already existed | — | `TEE_SUCCESS` |
| 2 | `KV_CMD_GET_PUBKEY` | `MEMREF_OUTPUT`: ≥ 65 bytes; filled with `0x04 || X || Y` | — | `TEE_SUCCESS`; `TEE_ERROR_SHORT_BUFFER` (size set to 65) |
| 3 | `KV_CMD_SIGN_DIGEST` | `MEMREF_INPUT`: exactly 32 bytes (SHA-256 digest) | `MEMREF_OUTPUT`: ≥ 64 bytes; filled with `r || s` | `TEE_SUCCESS` |

## Errors (all commands)

| Condition | Return |
|-----------|--------|
| Unknown command ID | `TEE_ERROR_NOT_SUPPORTED` |
| Wrong parameter types | `TEE_ERROR_BAD_PARAMETERS` |
| Digest size ≠ 32 | `TEE_ERROR_BAD_PARAMETERS` |
| No key (commands 2, 3) | `TEE_ERROR_ITEM_NOT_FOUND` |
| Stored key unreadable, altered, or from another device (all commands, first access only) | `TEE_ERROR_CORRUPT_OBJECT` |
| Storage full, or reporting itself unavailable | `TEE_ERROR_STORAGE_NO_SPACE` / `TEE_ERROR_STORAGE_NOT_AVAILABLE` |
| Unexpected storage failure (OP-TEE panics the TA) | caller gets `TEE_ERROR_TARGET_DEAD` |
| Supplicant not running (with our kernel patch) | open session fails, `TEE_ERROR_OUT_OF_MEMORY` |
| Output buffer too small | `TEE_ERROR_SHORT_BUFFER` with required size |

After the integrity error OP-TEE has deleted the corrupt data, so later calls see no key:
`GET_INFO` reports absent, commands 2 and 3 return `TEE_ERROR_ITEM_NOT_FOUND`, and
`PROVISION` creates a new key.

## Security rules

- No command, parameter, or log message carries `TEE_ATTR_ECC_PRIVATE_VALUE` or any buffer
  derived from it other than a signature.
- Inputs are copied into TA memory before use; sizes are checked before any copy.
- No build (debug or release) logs key material, digests, or signature inputs. TA log
  messages use only the format `KV: cmd=<n> len=<n> res=0x<hex>`.

## Versioning

`KV_CMD_GET_INFO` reports the interface version. New commands → minor bump; changed
semantics or removed commands → major bump and a new TA UUID.
