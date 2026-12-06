# Research: Secure Key Vault (Part B)

Each entry records a decision, why, and what was rejected. Under constitution Principle I,
facts marked **Verify** have not yet been checked against the named primary source; checking
them is the first task of the release that uses them, and the result (with the source) goes
into a code comment or design note. A fact that turns out wrong reopens its decision here.

## R-01 Scope of this plan

- **Decision**: one plan covering releases B3–B6 against the B1 baseline, delivered in README
  order; B3 and B4 may run in parallel.
- **Rationale**: the spec covers all of Part B; releases remain the unit of delivery and
  tagging.
- **Alternatives**: one spec per release (rejected for now: requirements cross releases,
  e.g. R3 binding depends on B4 storage and B5 boot chain).

## R-02 Applying upstream patches without touching `third_party/`

- **Decision**: `bsp/scripts/apply-patches.sh <component>` creates a git worktree of the
  pinned submodule commit under `bsp/out/src/<component>` and runs `git am` on
  `bsp/patches/<component>/*.patch`. The build points at the worktree for patched components
  (TF-A, OP-TEE OS, Linux) and at `third_party/` for the rest. A stamp file holds the hash of
  the patch set, so changed patches recreate the worktree.
- **Rationale**: keeps submodules pristine (B1 rule), keeps patches as the source of truth,
  and a worktree shares objects with the submodule (no second clone).
- **Alternatives**: `git am` inside `third_party/` (dirties submodules, CI diff noise);
  out-of-tree Linux module (rejected: README deliverable is an upstream-style patch series,
  and TF-A/OP-TEE changes cannot be out of tree anyway); full copy (disk and time).

## R-03 SiP service in BL31

- **Decision**: add a runtime service with `DECLARE_RT_SVC(..., OEN_SIP_START, OEN_SIP_END,
  SMC_TYPE_FAST, ...)` in `plat/qemu/common/` and enable it from `plat/qemu/qemu/platform.mk`.
  Functions use SMC32 fast calls (`0x8200xxxx`) because all results fit 32-bit registers.
  Standard queries use SMCCC function numbers `0xFF01` (UID) and `0xFF03` (revision).
  Unknown IDs return `SMC_UNK`.
- **Rationale**: this is TF-A's generic hook for vendor services, independent of Arm's own
  `arm_sip_svc` used by FVP/Juno.
- **Verify**: SMCCC (DEN0028) — SiP OEN = 2, fast-call bit 31, SMC32 bit 30 = 0, UID/revision
  function numbers, `NOT_SUPPORTED` = -1; TF-A `include/common/runtime_svc.h` and
  `include/lib/smccc.h` macro names in `lts-v2.14.14`; that `plat/qemu` does not already
  register a SiP service (conflicting OEN range).

## R-04 Device tree node for the Linux driver

- **Decision**: a TF-A patch in the QEMU BL2 DT fix-up adds
  `firmware { skv-platform { compatible = "skv,platform-services"; method = "smc"; }; }` to
  the DTB that U-Boot passes to Linux. Vendor prefix `skv` (Secure Key Vault) is added to
  `vendor-prefixes.yaml` in the Linux patch series, with a YAML binding.
- **Rationale**: platform firmware describes the services it provides, as BL2 already does
  for PSCI and OP-TEE reserved memory on QEMU; no U-Boot change needed.
- **Verify**: that TF-A `plat/qemu` BL2 edits the QEMU-provided DTB in place (look for the
  PSCI node fix-up in `qemu_bl2_setup.c`) and that U-Boot `qemu_arm64` hands the same DTB to
  Linux unchanged (check `/proc/device-tree/psci` after boot matches TF-A's version).
- **Alternatives**: U-Boot `fdt` commands in the boot script (splits ownership of the ABI
  description); DT overlay (more moving parts); ACPI (B1 runs `acpi=off`).

## R-05 Linux driver interface

- **Decision**: platform driver `skv-platform` calls `arm_smccc_1_1_invoke()`; read-only
  sysfs attributes `abi_version`, `firmware_version`, `platform_id`; a debugfs file
  `skv_platform/raw_call` (root only, only built with `CONFIG_DEBUG_FS`) lets the test send a
  raw function ID in the SiP range to check `SMC_UNK`.
- **Rationale**: sysfs is enough for three read-only values; debugfs keeps the raw-call test
  hook out of the stable ABI.
- **Alternatives**: character device with ioctls (heavier, needs its own ABI document);
  testing unknown IDs from U-Boot's `smc` command (spec requires Linux).

## R-06 Key Vault TA design

- **Decision**: one TA, flags `TA_FLAG_SINGLE_INSTANCE | TA_FLAG_MULTI_SESSION`, no
  `TA_FLAG_CONCURRENT`, so OP-TEE serializes commands. Key: `TEE_TYPE_ECDSA_KEYPAIR`,
  `TEE_ECC_CURVE_NIST_P256`, generated in a transient object, then stored atomically with
  `TEE_CreatePersistentObject(TEE_STORAGE_PRIVATE, ..., flags without OVERWRITE)`. Signing
  uses `TEE_ALG_ECDSA_SHA256` over a 32-byte digest; output is raw `r || s` (64 bytes). Public
  key exported as uncompressed point (65 bytes). No command returns `TEE_ATTR_ECC_PRIVATE_VALUE`.
- **Rationale**: GP Internal Core API is the portable way; atomic create covers the
  power-loss edge case; digest input removes any data-size limit in the TA.
- **Verified** (OP-TEE 4.11.0 source, details in `docs/design/keyvault-ta.md`):
  `TEE_ALG_ECDSA_SHA256` is the current name (`TEE_ALG_ECDSA_P256` is a deprecated alias);
  `TEE_ECC_CURVE_NIST_P256` exists; REE FS persistent object creation is atomic through the
  `dirf.db` commit.
- **Found while verifying**: X and Y can be returned shorter than 32 bytes (TA pads them);
  OP-TEE deletes corrupt objects and a corrupt `dirf.db`, so an integrity error is reported
  once and the key is then absent. Decision: keep this upstream behaviour; data-model.md and
  the contracts describe it.
- **Alternatives**: OP-TEE PKCS#11 TA (rejected for MVP, see design note in B4: general
  token, larger attack surface, more client code); RSA-2048 (larger, slower keygen).

**Corrected while writing the API document (T013)**: OP-TEE panics the TA on
unexpected storage errors, including `TEE_ERROR_SECURITY`. Upstream Linux also
makes a request wait while `tee-supplicant` is not running; we patch the driver so
that it fails (`bsp/patches/linux/`). Sources and the decision are in
`docs/design/keyvault-ta.md`.

## R-07 Client library and CLI

- **Decision**: `libkeyvault.so.1` in C on top of `libteec`; hashes data with an embedded
  SHA-256 (tested against FIPS 180-4 vectors), converts `r || s` to DER `ECDSA-Sig-Value` and
  the public point to DER/PEM `SubjectPublicKeyInfo`. The `keyvault` CLI wraps it. No OpenSSL
  dependency on the target.
- **Rationale**: small, auditable, one dependency; host verification still uses OpenSSL.
- **Verified** (details in `docs/design/keyvault-ta.md`): `SubjectPublicKeyInfo` for
  id-ecPublicKey + prime256v1 (RFC 5480) is 91 bytes; `ECDSA-Sig-Value` (RFC 3279) is at most
  72 bytes and can be shorter than 70. Both match OpenSSL byte for byte.
- **Alternatives**: link OpenSSL on target (bigger rootfs, more code in the trust path of
  the client).

## R-08 Persistent secure storage and device binding

- **Decision**:
  1. Add a persistent ext4 disk (`bsp/out/bin/data.img`, created by `mke2fs` in the
     container) as `-drive if=none,file=data.img,format=raw,id=data -device
     virtio-blk-device,drive=data`; `S30optee` mounts `/dev/vda` on `/var/lib/tee` before
     starting `tee-supplicant`.
  2. OP-TEE patch for `vexpress-qemu_armv8a` implements `tee_otp_get_hw_unique_key()` from a
     16-byte device secret passed at build time (`CFG_SKV_DEVICE_SECRET`, read by
     `bsp/Makefile` from `bsp/out/provision/device-secret`, generated by
     `provision-device.sh`, never committed). OP-TEE derives the secure storage key from the
     HUK, so storage copied to an instance with another secret fails to decrypt.
- **Rationale**: the initramfs loses `/var/lib/tee` on reboot, so R3 needs a disk; a
  different HUK per instance is the agreed stand-in for fused device keys (spec Q2 = A).
- **Limitation (threat model)**: the secret is inside the BL32 image on the host; a real
  device would read it from fuses or a secure element. Documented in `THREAT_MODEL.md`.
- **Verify**: the default HUK on `vexpress` comes from the weak stub in
  `core/kernel/otp_stubs.c` (all zeros); `CFG_TEE_FS_PARENT_PATH` / tee-supplicant default
  path in the pinned `optee_client`; virtio-mmio block device naming (`/dev/vda`) on QEMU
  `virt` with the B1 Linux config.
- **Alternatives**: secret in a secure-only flash sector read at boot (better realism, more
  patch code; candidate for a later release); RPMB (out of scope).

## R-09 Trusted Board Boot

- **Decision**: build TF-A with `TRUSTED_BOARD_BOOT=1 GENERATE_COT=1 MBEDTLS_DIR=...` and keys
  from `bsp/out/test-keys/` (`ROT_KEY`, `TRUSTED_WORLD_KEY`, `NON_TRUSTED_WORLD_KEY`, and BL3x
  content keys), with `TFW_NVCTR_VAL`/`NTFW_NVCTR_VAL` from `bsp/VERSION`. Boot from a single
  flash image (BL1 + FIP) attached as `-drive if=pflash,unit=0,format=raw` instead of
  `-bios`, so it is writable for NV counters.
- **Rationale**: upstream TBB with `cert_create` is the README deliverable and the standard
  CoT; a FIP is required once certificates exist.
- **Verify**: the Mbed TLS version TF-A `lts-v2.14` requires
  (`docs/getting_started/prerequisites.rst`); how `plat/qemu` gets the ROTPK hash from
  `ROT_KEY`; FIP offset in QEMU flash (`PLAT_QEMU_FIP_BASE`); that QEMU `virt secure=on` maps
  pflash unit 0 as secure-only flash.
- **Alternatives**: keep semihosting loading (no FIP, cannot use writable flash for
  counters); U-Boot FIT verification for Linux (out of scope: chain covers firmware through
  BL33, the kernel is noted in the threat model).

## R-10 Anti-rollback NV counters

- **Decision**: TF-A patch implements `plat_get_nv_ctr()` / `plat_set_nv_ctr()` for QEMU
  using a reserved last sector of secure flash, written with TF-A's CFI flash driver.
  `provision-device.sh` initializes the sector. The counter only increases.
- **Rationale**: QEMU has no OTP; secure flash persists across runs and Linux cannot reach it.
- **Verify**: current QEMU behavior of `plat_get_nv_ctr`/`plat_set_nv_ctr` in
  `plat/qemu/common/qemu_trusted_boot.c`; CFI command set QEMU pflash emulates
  (`hw/block/pflash_cfi01.c`) vs the TF-A driver; when TF-A calls `plat_set_nv_ctr2` during
  authentication.
- **Alternatives**: counter fixed at build time (cannot demonstrate "rolled-back image
  rejected after a newer one booted"); counter in OP-TEE storage (BL1/BL2 cannot read it).

## R-11 Product version and platform ID

- **Decision**: `bsp/VERSION` holds the product version (`MAJOR.MINOR.PATCH`) and the
  security version (NV counter). `bsp/Makefile` passes them to TF-A as build defines; the
  SiP service returns them. Platform ID is the FourCC `'QEMU'` plus board revision 1.
- **Rationale**: one source of truth for release tags, SiP answers, and rollback counters.

## R-12 Tests and CI

- **Decision**: one `expect` driver + check script per release, same style as B1; `make -C
  bsp test` runs B1, B3, B4, B5 in order and supports `REPEAT=n`. CI caches `bsp/out/dl`,
  ccache, and the Docker image; uploads `console.log`, `secure.log`, and images as artifacts;
  a tag-triggered job publishes the release.
- **Rationale**: extends the proven B1 harness; pattern matching per constitution IV.
- **Verify**: GitHub Actions cache size limits vs Buildroot download size.
