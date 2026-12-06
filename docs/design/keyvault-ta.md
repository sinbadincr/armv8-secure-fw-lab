# Design note: Key Vault TA

Facts about OP-TEE that the Key Vault TA relies on, checked against the source
(constitution Principle I). Paths are in `third_party/optee_os` at tag 4.11.0
(`f54190f22611`) and `third_party/optee_client` at 4.11.0 (`da81fb7b3078`).

The OP-TEE entries below come from reading the source. Except where a section says
it was observed, they have not been exercised on the running system yet;
`bsp/scripts/test_b4.sh` is where that happens. The DER
layouts at the end were also checked by running them against OpenSSL.

## Constants (research R-06)

`lib/libutee/include/tee_api_defines.h`. The API level is GP Internal Core API
1.3.1 (lines 12-19).

| Name | Value | Line |
|------|-------|------|
| `TEE_ALG_ECDSA_SHA256` | `0x70003042` | 349 |
| `TEE_TYPE_ECDSA_KEYPAIR` | `0xA1000041` | 398 |
| `TEE_ECC_CURVE_NIST_P256` | `0x00000003` | 508 |
| `TEE_ATTR_ECC_PUBLIC_VALUE_X` / `_Y` | `0xD0000141` / `0xD0000241` | 457-458 |
| `TEE_ATTR_ECC_PRIVATE_VALUE` | `0xC0000341` | 459 |
| `TEE_STORAGE_PRIVATE` | `0x00000001` | 190 |

`TEE_ALG_ECDSA_P256` is a deprecated alias of `TEE_ALG_ECDSA_SHA256` (line 337).
The TA uses `TEE_ALG_ECDSA_SHA256`. Our TA is built without
`CFG_TA_OPTEE_CORE_API_COMPAT_1_1`.

## Output formats

- **Signature:** raw `r || s`, always 64 bytes for P-256, each half left-padded
  with zeros (`core/lib/libtomcrypt/src/pk/ecc/ecc_sign_hash.c:125`, called by
  `_ltc_ecc_sign`, `core/lib/libtomcrypt/ecc.c:264`).
- **Public key coordinates:** `TEE_GetObjectBufferAttribute` returns the
  shortest big-endian form of X and Y, which can be less than 32 bytes
  (`op_attr_bignum_to_user`, `core/tee/tee_svc_cryp.c:859`;
  `crypto_bignum_num_bytes`, `core/lib/libtomcrypt/mpi_desc.c:726`). **The TA
  must left-pad each to 32 bytes** before building `0x04 || X || Y`. Without
  this, roughly one key in 128 would give a malformed public key.

## Private key protection

Public attributes can always be read. Protected attributes can be read only if
the object usage includes `TEE_USAGE_EXTRACTABLE`
(`syscall_cryp_obj_get_attr`, `core/tee/tee_svc_cryp.c:1300`). A new object
allows every usage, so the TA restricts the transient key with
`TEE_RestrictObjectUsage1` to sign and verify before storing it. The persistent
object keeps that restriction (`tee_svc_storage_init_file` copies
`objectUsage`).

## Command serialization

With `TA_FLAG_SINGLE_INSTANCE | TA_FLAG_MULTI_SESSION` and without
`TA_FLAG_CONCURRENT`, a second caller waits until the TA is idle
(`tee_ta_try_set_busy`, `core/kernel/tee_ta_manager.c:127`).

## Atomic creation of the persistent object

`ree_fs_create` (`core/tee/tee_ree_fs.c:849`):

1. writes the object into a new, unreferenced file and syncs its hash tree;
2. `set_name` (line 800) returns `TEE_ERROR_ACCESS_CONFLICT` if the name exists
   and `TEE_DATA_FLAG_OVERWRITE` is not set;
3. otherwise adds the directory entry and commits `dirf.db`.

The commit point is the write of the `dirf.db` hash tree header
(`tee_fs_htree_sync_to_storage`, `core/tee/fs_htree.c:816`). The header has two
copies selected by a counter (`get_idx_from_counter`, line 304), so the old
version stays valid until the new header is written. `tee-supplicant` opens
storage files with `O_SYNC` and calls `fsync` on the storage directory after
create, remove and rename (`tee-supplicant/src/tee_supp_fs.c`,
`openat_wrapper` line 155, `fs_fsync` line 94).

So an interrupted provisioning leaves the key absent or complete. This assumes
the disk does not tear a single header write.

**One exception, before any key exists.** When `dirf.db` is created for the
first time, a power loss after the file is created and before its first write
leaves it empty. The next access reads a short header, reports
`TEE_ERROR_CORRUPT_OBJECT` once and deletes the file (`rpc_read`,
`fs_htree.c:109`; `ree_fs_open_primitive`, `tee_ree_fs.c:441`). Later accesses
see an empty store.

## What happens to altered or foreign storage

OP-TEE **deletes** what it finds corrupt.

| Case | First access | Later accesses | Source |
|------|--------------|----------------|--------|
| Key object file altered | `TEE_ERROR_CORRUPT_OBJECT`; the object is removed | `TEE_ERROR_ITEM_NOT_FOUND` | `syscall_storage_obj_open` and `remove_corrupt_obj`, `core/tee/tee_svc_storage.c:170`, `:76` |
| `dirf.db` altered, or storage from another device secret | `TEE_ERROR_CORRUPT_OBJECT` (a TA panic for some header damage, see "Failures the TA cannot report"); `dirf.db` is removed, so the whole secure store is lost | `TEE_ERROR_ITEM_NOT_FOUND` | `ree_fs_open_primitive`, `tee_ree_fs.c:441` (removal at line 487) |

No signature is ever produced from corrupt data, so the first access satisfies
the spec (User Story 2, scenario 4). After it the device looks unprovisioned,
and `provision` creates a **new** key.

Each file keeps two versions of its headers and blocks, so a byte flipped in the
version that is not committed has no effect. The tamper test (T028) must change
data that is actually read.

Consequence for the TA: `KV_CMD_GET_INFO` opens the key to report its state, and
`kv_open` calls it first. It must return the storage error instead of reporting
"absent", or the only integrity report is swallowed.

### Decision

Keep the upstream behaviour; `data-model.md` and the contracts describe it.

- **Why:** the spec's requirement (report an integrity error, do not sign) holds
  at the first access, and the storage core stays unpatched.
- **Rejected:** patching OP-TEE to keep corrupt data so that every later access
  fails too. It changes error handling in the storage core and the patch would
  have to be carried across upgrades.
- **Cost:** after the first error the device looks unprovisioned, and
  `provision` creates a new identity. A verifier notices because the public key
  changes. With a damaged or foreign `dirf.db`, other TAs' objects in that store
  are lost too.

## Where the integrity error appears

Observed with the clone test (`test_b4.sh`): storage written by an OP-TEE with another
device secret does not fail in a TA command. OP-TEE reads its TA database from secure
storage before it starts any TA, and that read fails with `TEE_ERROR_CORRUPT_OBJECT`
(`0xf0100001`, `ldelf failed with res` in the secure log), so **opening the session**
fails. The next try works and finds no key, because OP-TEE has deleted the corrupt
files. `libkeyvault` therefore maps this result of the open to `KV_ERR_INTEGRITY`
(exit 3), the same as the same result from a command. A change to the key object
alone shows up in the command instead.

## Failures the TA cannot report

`TEE_OpenPersistentObject` and `TEE_CreatePersistentObject` call `TEE_Panic` for
any result outside a fixed list (`lib/libutee/tee_api_objects.c:599`, `:645`).
`TEE_ERROR_SECURITY` and `TEE_ERROR_GENERIC` are on neither list, and
`TEE_ERROR_STORAGE_NO_SPACE` is only on the create list. The caller then gets
`TEE_ERROR_TARGET_DEAD` (`core/kernel/tee_ta_manager.c:755`).

- Invalid header counters in `dirf.db` give `TEE_ERROR_SECURITY`
  (`init_head_from_data`, `core/tee/fs_htree.c:355`). A failed MAC check, which is
  what foreign storage produces, gives `TEE_ERROR_CORRUPT_OBJECT` (line 537).
- `tee-supplicant` reports file errors other than "no space" and "not found" as
  `TEEC_ERROR_GENERIC` (`errno_to_teec`, `tee-supplicant/src/tee_supp_fs.c:68`).

The TA cannot catch a panic, so these reach the library as an internal error.

## When tee-supplicant is not running

Upstream Linux makes a request from user space wait for a supplicant: `tee_open`
clears `supp_nowait` (`drivers/tee/tee_core.c:126`) and `optee_supp_thrd_req`
then queues the request and sleeps in `wait_for_completion_killable`
(`drivers/tee/optee/supp.c`, Linux v6.18.63). The TA binary and the secure storage
both come through the supplicant. The spec edge case "Linux helper not running"
asks for a clear error instead.

### Decision

Patch the driver (`bsp/patches/linux/0001-*`): `optee_supp_thrd_req` returns
`TEEC_ERROR_COMMUNICATION` when no supplicant has the device open, whoever the
client is. The check is made under `supp->mutex`, so a request cannot be queued
after `optee_supp_release` has aborted the pending ones.

- **Why:** it covers every caller, including applications that use `libkeyvault`
  directly.
- **Rejected:** a timeout in the `keyvault` command. It leaves upstream unchanged
  and would also catch a stuck supplicant, but library users would still hang.
- **Cost:** one more patch to carry; every TEE client on the system sees the new
  behaviour; a client that starts before the supplicant gets an error instead of
  waiting; a stuck supplicant still blocks.

### Observed

`bsp/scripts/test_b4.sh`, with `xtest -t regression 1004` (loads a TA) after
stopping the supplicant:

- unpatched kernel: no answer until killed after 10 s;
- patched kernel: opening the session fails at once with
  `TEEC_ERROR_OUT_OF_MEMORY` (`0xffff000c`). The first request to the supplicant
  is for shared memory, and OP-TEE reports its failure that way
  (`get_rpc_alloc_res` in the secure log). After the supplicant is restarted the
  test passes.

Not exercised: a supplicant that stops while a session is already open. From the
source, a storage call then fails inside the TA, probably ending in
`KV_ERR_INTERNAL`.

## Signing time

Spec SC-006 asks for under one second per signature on the reference platform
(QEMU `virt`, Cortex-A53, TCG emulation). Measured with `kv-probe time` and by
timing `keyvault sign` on the target (`bsp/scripts/test_b4.sh`):

| OP-TEE build | one `SIGN_DIGEST` in an open session | `keyvault sign` end to end |
|--------------|--------------------------------------|----------------------------|
| `DEBUG=1` (`-O0`) | 0.7-1.1 s | 1.2-2.6 s: fails SC-006 |
| `DEBUG=0` (optimized) | 0.43-0.57 s | 0.6-1.06 s |

Opening the session (loading the TA) costs 0.12-0.37 s, `GET_INFO` and
`GET_PUBKEY` 30-100 ms. The time is in the ECDSA computation in the OP-TEE core,
so the build flag matters. The Makefile therefore builds OP-TEE optimized
(`OPTEE_DEBUG=0`) while TF-A keeps `DEBUG=1`, which B1 checks for.

The TA is not kept alive (`TA_FLAG_INSTANCE_KEEP_ALIVE` was tried and removed):
every `keyvault` run loads it again. With a kept-alive TA the session would open
without `tee-supplicant`, and the first storage access would then fail inside the TA,
which OP-TEE ends with a panic: `keyvault` exited 70 (internal error) after 0.04 s
instead of 5 (`test_b4.sh`, "supplicant down"). Without it, the load needs the
supplicant and the failure comes at once, when the session is opened.

The emulator's speed varies from run to run (the same command took 0.6 s and
1.06 s). `test_b4.sh` therefore takes the fastest of three signatures and fails
above 1 s. This margin is thin: a slower host can fail the check without the
product being wrong.

## Rollback of secure storage

The `vexpress-qemu_armv8a` build has `CFG_INSECURE=y` and no REE FS monotonic
counter (weak stubs in `core/kernel/nv_counter.c`), so an older copy of the
whole storage directory is accepted. This belongs in `docs/THREAT_MODEL.md`.

## Public key and signature encoding (research R-07)

`libkeyvault` builds both encodings; the TA only returns raw bytes.

### Public key: SubjectPublicKeyInfo

RFC 5480 section 2 defines the structure, section 2.1.1 `id-ecPublicKey`
(1.2.840.10045.2.1) with `namedCurve` parameters, section 2.1.1.1 `secp256r1`
(1.2.840.10045.3.1.7, the curve OpenSSL calls `prime256v1`), and section 2.2 puts
the point in the BIT STRING (`0x04` = uncompressed).

For P-256 with an uncompressed point it is always 91 bytes: a fixed 26-byte
prefix, then the 65-byte point from the TA.

```text
30 59                                SEQUENCE, 89 bytes
   30 13                             SEQUENCE AlgorithmIdentifier, 19 bytes
      06 07 2a 86 48 ce 3d 02 01     OID id-ecPublicKey
      06 08 2a 86 48 ce 3d 03 01 07  OID secp256r1
   03 42 00                          BIT STRING, 66 bytes, 0 unused bits
      04 || X (32) || Y (32)
```

PEM is that DER in base64, 64 characters per line, between
`-----BEGIN PUBLIC KEY-----` and `-----END PUBLIC KEY-----`, each line ended
(RFC 7468 sections 2, 3 and 13). We emit LF.

### Signature: ECDSA-Sig-Value

RFC 3279 section 2.2.3: `SEQUENCE { r INTEGER, s INTEGER }`. The RFC gives the
structure only; the integers follow DER (ITU-T X.690): strip leading zero bytes,
keeping at least one, then prepend `00` if the top bit is set. The content is at
most 70 bytes, so every length fits in one byte.

The result is at most 72 bytes. It is usually 70-72, but shorter when `r` or `s`
has leading zero bytes, so no code may assume a minimum of 70.

### Check against OpenSSL

Run on 2026-12-05 in the build container (OpenSSL 3.5.10), with throwaway keys and
a Python reference encoder written from the layout above:

- 2000 keys: DER and PEM identical to OpenSSL's, including 16 keys with a
  leading zero byte in X or Y;
- 100000 signatures: DER identical to OpenSSL's; lengths 69 (177 times), 70, 71
  and 72;
- `openssl dgst -sha256 -verify` accepts a signature and public key built by the
  reference encoder, and rejects them after the data changes.

The X.690 rules were confirmed by this comparison, not by reading X.690. The C
encoders are tested separately (`bsp/keyvault/lib/test/test_lib.c`).
