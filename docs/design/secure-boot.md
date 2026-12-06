# Design note: secure boot (Trusted Board Boot) on QEMU virt

Facts that research R-09 and User Story 3 rely on, checked against
`third_party/trusted-firmware-a` at `b3367b5` (`lts-v2.14.14`) and against QEMU in
the build container (constitution Principle I). The design sections are added
with the implementation.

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
