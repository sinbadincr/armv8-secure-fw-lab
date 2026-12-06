# Design note: secure boot (Trusted Board Boot) on QEMU virt

Why the boot chain of this project is authenticated, how it is built, and where it
ends. The first part ("Facts") is what research R-09 and User Story 3 rely on, checked
against `third_party/trusted-firmware-a` at `b3367b5` (`lts-v2.14.14`) and against
QEMU in the build container (constitution Principle I). The second part ("Design")
describes what was built and tested (`bsp/scripts/test_b5.sh`).

# Facts

## 1. Which Mbed TLS

TF-A's own repository pins Mbed TLS as a nested submodule:
`contrib/mbed-tls` at commit `068ff080b369adfac81509f9b57b2afabaf82dc5`
(`git ls-tree HEAD contrib/mbed-tls`; `.gitmodules`, `shallow = true`). Its
`include/mbedtls/build_info.h` says **3.6.7**. The pinned submodule is already
checked out in our `third_party/trusted-firmware-a/contrib/mbed-tls`.

- The build accepts Mbed TLS **major version 3 only**
  (`drivers/auth/mbedtls/mbedtls_common.mk:32`, "TF-A only supports MbedTLS
  versions > 3.x"). A comment in the same file mentions the header changes of
  3.6.4.
- `docs/getting_started/prerequisites.rst` does **not** name a version (the task
  expected it to). The documents that mention Mbed TLS versions are
  `docs/design/trusted-board-boot-build.rst` ("a recent version ... see the
  Prerequisites") and `docs/about/lts.rst` ("updates ... time to time based on
  maintainers call"), so the pinned submodule is the only authoritative answer.
- TF-A compiles the Mbed TLS sources itself from `MBEDTLS_DIR`
  (`MBEDTLS_SOURCES` in `mbedtls_common.mk`, `mbedtls_crypto.mk`,
  `mbedtls_x509.mk`); nothing is built or installed separately.

Consequence: **no new submodule is needed.** The build uses
`MBEDTLS_DIR=$(TP)/trusted-firmware-a/contrib/mbed-tls`, the path in the pinned
checkout, not in the patched worktree `bsp/out/src/tf-a` (a git worktree does not
carry the nested submodule). A clean clone needs the nested submodule initialized
(`git submodule update --init --recursive third_party/trusted-firmware-a`).

## 2. Where the root of trust public key hash comes from

`plat/qemu/qemu/platform.mk:66-86`, for `TRUSTED_BOARD_BOOT=1`:

- `ROT_KEY = $(BUILD_PLAT)/rot_key.pem`: by default a **new RSA 2048 key** made with
  `openssl genrsa` in the build directory. It is a plain `=` assignment, so
  `ROT_KEY=<file>` on the command line replaces it; no key is committed
  (FR-015) and our own key comes from `bsp/out/test-keys/`.
- `ROTPK_HASH = $(BUILD_PLAT)/rotpk_sha256.bin`: SHA-256 of the DER
  SubjectPublicKeyInfo of that key (`openssl rsa -pubout -outform DER | openssl dgst
  -sha256 -binary`).
- `plat/qemu/common/qemu_rotpk.S` includes the hash in BL1 and BL2 after a fixed
  DER header (SHA-256 `DigestInfo`: `30 31 30 0D 06 09 60 86 48 01 65 03 04 02 01 05
  00 04 20`). `plat_get_rotpk_info()` in `qemu_trusted_boot.c` returns it with
  `ROTPK_IS_HASH`. So the hash is **compiled into BL1 and BL2**; the FIP carries the
  public key in the certificate and the firmware checks its hash against that.
- `certificates: $(ROT_KEY)` makes `cert_create` use the same key to sign.

## 3. Where the FIP is in flash

`plat/qemu/qemu/include/platform_def.h`: `QEMU_FLASH0_BASE` 0x0 and size
0x04000000 (64 MiB), `QEMU_FLASH1_BASE` 0x04000000, size 0x04000000;
`PLAT_QEMU_FIP_BASE` **0x00040000** and `PLAT_QEMU_FIP_MAX_SIZE` = flash size minus
that. `qemu_io_storage.c` reads the FIP from there through the memmap driver
(`fip_block_spec`, offset `PLAT_QEMU_FIP_BASE`). BL1 itself is at flash offset 0, so
BL1 is at most 0x40000 bytes.

## 4. Flash unit 0 is secure only (observed)

`qemu-system-aarch64 -M virt,secure=on ... -S -monitor stdio`, command `info mtree`
(QEMU of the build container):

- `cpu-secure-memory-0` maps `virt.flash0` at `0x0000000000000000-0x0000000003ffffff`
  and `virt.flash1` at `0x0000000004000000-0x0000000007ffffff`;
- `cpu-memory-0` and `memory` (what Linux sees) map **only** `virt.flash1`.

So pflash unit 0 (`-drive if=pflash,unit=0`) is reachable from the Secure world and
not from Linux; unit 1 is visible to both. A flash image with BL1, the FIP and the
rollback counters on unit 0 cannot be written by Linux. (The flash size matches
`QEMU_FLASH0_SIZE`: 64 MiB.)

## What this changes in the plan

| Plan item | Result |
|-----------|--------|
| T038: Mbed TLS as a submodule `third_party/mbedtls` | Not needed: use TF-A's pinned `contrib/mbed-tls` (3.6.7); the task is changed to initialize and document it |
| R-09: ROTPK hash from `ROT_KEY` | Confirmed: SHA-256 of the DER public key, compiled into BL1 and BL2; `ROT_KEY` can be given |
| FIP offset | 0x40000 in flash unit 0; BL1 must fit below it |
| pflash unit 0 secure only | Confirmed with `info mtree` |

# Design

## The chain

```text
flash.bin (pflash unit 0, secure only)
  BL1 at 0 ---- has the SHA-256 of the root public key (ROTPK)
     | checks: trusted key certificate (signed by the root key), BL2 certificate
  BL2 (FIP)
     | checks: BL31, BL32 (+extras) and BL33 certificates, then each image hash
  BL31, BL32 (OP-TEE), BL33 (U-Boot)
  -------------------------------------------------------------- end of the chain
  Linux Image and root filesystem (loaded by U-Boot, not verified)
```

- Build: `make -C bsp TBB=1` (flags and their reasons are in `bsp/Makefile`);
  `TRUSTED_BOARD_BOOT=1 GENERATE_COT=1`, the keys of `scripts/gen-test-keys.sh`, the
  Mbed TLS pinned by TF-A. The result is `flash.bin` (`scripts/mkflash.sh`: BL1 at 0,
  the FIP at 0x40000, the counter sector last) and QEMU boots it with
  `-drive if=pflash,unit=0`.
- Every certificate carries the security version of `bsp/VERSION`
  (`TFW_NVCTR_VAL`, `NTFW_NVCTR_VAL`); the platform refuses lower ones
  ([nv-counters.md](nv-counters.md)).
- Upstream only prints `Failed to load image id N (-80)` when this fails. The patch
  `bsp/patches/tf-a/0004-*` adds the stage, the image and the reason (FR-016):

  | Case | Message (from the test logs) |
  |------|-----------------------------|
  | image changed | `BL2: BL31 authentication failed`, after `BL31 (image id 3) failed the check of the chain of trust` |
  | BL2 changed, or certificates signed by another root key | `BL1: BL2 authentication failed` |
  | older security version | `BL1: rollback: security version 1 is lower than the platform's 2`, then the lines above |

## What `make test` checks (`test_b5.sh`)

| Check | Result |
|-------|--------|
| valid flash | boots to the shell, powers off |
| one byte changed in BL2, BL31, BL32 or BL33 | no Linux; the message above for that image and stage |
| FIP signed with another root key | refused by BL1 |
| version N+1 booted, then version N with the counters left behind | refused with "rollback"; version N on a flash with counters at 0 still boots |

`make TBB=1 test` also runs B1 and B4 on the secure boot build; the clone of the
device binding test gets a FIP of its own because the certificate of OP-TEE holds the
hash of its image.

## Limitations

1. **The chain ends at BL33.** U-Boot loads the Linux image and the root filesystem
   from the host directory by semihosting and does not check them. A changed kernel
   boots. Verifying them (a signed FIT image) is outside this release.
2. **The root of trust is writable flash.** On QEMU, BL1 and its ROTPK hash are in
   pflash unit 0, which the Secure world can write (the counters need that). Real
   hardware has BL1 in mask ROM. Anyone who can write `flash.bin` on the host can
   replace BL1 and the hash.
3. **The test keys are on the build host** (`bsp/out/test-keys/`, mode 0600). Whoever
   reads them can sign firmware that boots. A product keeps the root key in an HSM.
4. **No measured boot, no encryption of the images.**
5. **Linux cannot touch the flash:** it is secure only (section 4 of the facts), so
   root on Linux cannot change BL1, the FIP or the counters.
