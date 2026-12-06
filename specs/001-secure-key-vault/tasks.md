---

description: "Task list for the Secure Key Vault (Part B)"
---

# Tasks: Secure Key Vault (Part B)

**Input**: Design documents from `specs/001-secure-key-vault/`

**Prerequisites**: plan.md, spec.md, research.md, data-model.md, contracts/, quickstart.md

**Tests**: Included. Constitution Principle IV (NON-NEGOTIABLE) requires every requirement
to have an automated test, so each story starts with its test script, which must fail before
the implementation lands.

**Organization**: Tasks are grouped by user story. Story → release mapping: US1 + US2 = B4,
US3 = B5, US4 = B3, US5 = B6.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependencies)
- **[Story]**: Which user story this task belongs to (US1–US5)
- **Verify** tasks check a fact against the primary source named in research.md and record
  the source in a code comment or design note (Principle I). If a fact is wrong, update the
  matching research.md entry and contract before continuing.

## Path Conventions

- Build system and our code: `bsp/` (see plan.md "Project Structure")
- Upstream changes: `bsp/patches/<component>/NNNN-*.patch`, generated with
  `git format-patch` from the worktree in `bsp/out/src/<component>/`
- Product docs: `docs/`; tests: `bsp/scripts/`
- All build and test commands run in the container: `./bsp/dock make -C bsp <target>`

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Directory layout, version file, and container packages used by every release

- [X] T001 Create directories `bsp/patches/tf-a/`, `bsp/patches/optee_os/`, `bsp/patches/linux/`, `bsp/keyvault/{ta,lib,cli}/`, `docs/design/`, `docs/releases/` with a short `README.md` in `bsp/patches/` describing the patch workflow (research R-02)
- [X] T002 Create `bsp/VERSION` with `PRODUCT_VERSION=0.3.0` and `SECURITY_VERSION=1` and parse it in `bsp/Makefile` into `SKV_VER_MAJOR/MINOR/PATCH` and `SKV_SECURITY_VERSION` (research R-11)
- [X] T003 [P] Add `e2fsprogs` and `expect` (if missing) to `bsp/docker/Dockerfile`, keeping the pinned base image digest
- [X] T004 [P] Confirm `bsp/out/` (with `provision/`, `test-keys/`, `src/` under it), `*.pem`, `*.key` and `test-keys/` are ignored in `.gitignore`; add any missing pattern

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Patch application and test harness that every story builds on

**⚠️ CRITICAL**: No user story work can begin until this phase is complete

- [X] T005 Write `bsp/scripts/apply-patches.sh <component>`: create a git worktree of the pinned submodule commit at `bsp/out/src/<component>`, `git am` all `bsp/patches/<component>/*.patch`, write a stamp with the sha256 of the patch set, recreate the worktree when the stamp differs (research R-02)
- [X] T006 Change `bsp/Makefile` so TF-A, OP-TEE OS and Linux build from `bsp/out/src/<component>` via `apply-patches.sh` (add `patch-tf-a`, `patch-optee-os`, `patch-linux` prerequisites); with no patches present the build output must be identical to B1
- [X] T007 Run `./bsp/dock make -C bsp clean all test` and confirm `test_b1.sh` still passes and `git -C third_party/<each> status` is clean
- [X] T008 Extract the shared check helpers (`check`, panic scan, log paths) from `bsp/scripts/test_b1.sh` into `bsp/scripts/lib.sh` and source it from `test_b1.sh`
- [X] T009 Add a `test` aggregator in `bsp/Makefile` that runs every `bsp/scripts/test_b*.sh` present in order, fails if any fails, and supports `REPEAT=n` (repeat the full set n times, stop on first failure) and passes `BOOTS=n` to `test_b4.sh`
- [X] T010 [P] Add a `checkpatch` target in `bsp/Makefile` that runs the Linux tree's `scripts/checkpatch.pl` on `bsp/patches/linux/*.patch` and TF-A's checkpatch config on `bsp/patches/tf-a/*.patch`

**Checkpoint**: Patched-build pipeline and test harness ready; B1 still green

---

## Phase 3: User Story 1 - Sign data with the device key (Priority: P1) 🎯 MVP

**Goal**: A Linux application provisions a device key and gets signatures that verify on the host; no interface returns the private key (R2, release B4).

**Independent Test**: boot, `keyvault provision`, `keyvault sign`, export pubkey, verify on the host with `openssl dgst -sha256 -verify`; export sweep finds no private data (quickstart.md "B4: sign and verify").

### Verification and contracts for User Story 1

- [X] T011 [US1] Verify OP-TEE 4.11.0 constants and behavior per research R-06 (`TEE_ALG_ECDSA_SHA256` name, `TEE_ECC_CURVE_NIST_P256`, atomic persistent object creation in `core/tee/tee_ree_fs.c`); record sources in `docs/design/keyvault-ta.md`
- [X] T012 [P] [US1] Verify DER layouts per research R-07 (RFC 5480 SubjectPublicKeyInfo for prime256v1, RFC 3279 ECDSA-Sig-Value); record in `docs/design/keyvault-ta.md`
- [X] T013 [US1] Publish `docs/KEYVAULT_API.md` from `specs/001-secure-key-vault/contracts/keyvault-ta.md`, `libkeyvault.md`, `keyvault-cli.md`, including the generated TA UUID and the TEE error → `kv_status` → CLI exit code table

### Tests for User Story 1 ⚠️ (write first, must fail)

- [X] T014 [US1] Extend `bsp/scripts/b4.exp` (boot, run a command list, print files as base64 between markers, poweroff) and `bsp/scripts/test_b4.sh` (both started in T072) with sign checks: sign without key exits 2; provision prints `created` then `exists`; host `openssl dgst -sha256 -verify` succeeds; one-byte change fails verification
- [X] T015 [US1] Add the export sweep to `bsp/scripts/test_b4.sh` and a test helper `bsp/keyvault/cli/kv-probe.c` (built only for tests) that calls TA command IDs 0–255 and wrong parameter types, checking each result against `contracts/keyvault-ta.md` (only commands 0–3 succeed; outputs are public data only, data-model.md Device key.Export); also check that every Key Vault TA line in `secure.log` matches the allowed format `KV: cmd=<n> len=<n> res=0x<hex>` from `contracts/keyvault-ta.md` and nothing else
- [X] T016 [P] [US1] Add SHA-256 (FIPS 180-4 vectors) and DER encoding unit tests (include `r`/`s` with leading zeros and with the top bit set, `docs/design/keyvault-ta.md`) in `bsp/keyvault/lib/test/test_lib.c`, run on the host in the container by `make -C bsp keyvault-unit`

### Implementation for User Story 1

- [X] T017 [US1] Create TA skeleton `bsp/keyvault/ta/` (`Makefile`, `sub.mk`, `user_ta_header_defines.h` with flags `TA_FLAG_SINGLE_INSTANCE | TA_FLAG_MULTI_SESSION`, `include/keyvault_ta.h` with UUID and command IDs from `contracts/keyvault-ta.md`)
- [X] T018 [US1] Implement `KV_CMD_GET_INFO` and `KV_CMD_PROVISION` in `bsp/keyvault/ta/keyvault_ta.c`: generate the key in a transient object and create the persistent object without overwrite (data-model.md Device key.Object ID, Device key.Type, Device key.Attributes, Device key.Access flags, Device key.Count; state machine in data-model.md Device key "States"); `GET_INFO` returns storage errors instead of "absent", and the key usage is restricted before storing (`docs/design/keyvault-ta.md`)
- [X] T019 [US1] Implement `KV_CMD_GET_PUBKEY` and `KV_CMD_SIGN_DIGEST` in `bsp/keyvault/ta/keyvault_ta.c` (data-model.md Device key.Export, Signature request.Input to TA, Signature request.TA output), with parameter-type and size checks and the error table from `contracts/keyvault-ta.md`; left-pad X and Y to 32 bytes (`docs/design/keyvault-ta.md`)
- [X] T020 [P] [US1] Implement SHA-256 in `bsp/keyvault/lib/sha256.c` and DER and PEM encoders in `bsp/keyvault/lib/der.c`, to the interfaces already declared in `sha256.h` and `der.h` (T016) (data-model.md Public key, Signature request.Library output)
- [X] T021 [US1] Implement `bsp/keyvault/lib/keyvault.c` and `bsp/keyvault/lib/include/keyvault.h` per `contracts/libkeyvault.md` (data-model.md Signature request.Input to library), soname `libkeyvault.so.1`, TA major-version check in `kv_open`
- [X] T022 [US1] Implement the CLI `bsp/keyvault/cli/keyvault.c` per `contracts/keyvault-cli.md` (commands, PEM/DER output, exit codes)
- [X] T023 [US1] Add Buildroot package `bsp/br-ext/package/keyvault/` (`Config.in`, `keyvault.mk`) building TA against `LAB_TA_DEV_KIT_DIR`, installing `<uuid>.ta` to `/lib/optee_armtz/`, the library, the CLI and the test helper `kv-probe` (T015, to `/usr/libexec/keyvault/`; build it against `libteec` only); enable it in `bsp/configs/buildroot_defconfig` and `bsp/br-ext/Config.in`
- [X] T024 [US1] Build and run `./bsp/dock make -C bsp test`; fix until `test_b4.sh` sign checks, export sweep and `keyvault-unit` pass and SC-006 (< 1 s per sign) holds
- [X] T025 [P] [US1] Write `docs/THREAT_MODEL.md`: attacker (root on Linux, physical access to storage), assets (device key, firmware integrity), threats and mitigations for the signing path (FR-020), including that corrupt storage is deleted (the device then looks unprovisioned) and that an older copy of the storage is accepted
- [X] T068 [US1] Add a concurrency check to `bsp/scripts/test_b4.sh`: 4 parallel `keyvault sign` runs on different files, all signatures verify on the host (spec edge case "many applications sign at the same time")
- [X] T026 [P] [US1] Write `docs/design/pkcs11-vs-keyvault.md` comparing with OP-TEE's PKCS#11 TA and explaining the choice (FR-022)

**Checkpoint**: Signing works within one boot; MVP demonstrable

---

## Phase 4: User Story 2 - Key survives reboot and stays bound to the device (Priority: P2)

**Goal**: The same key after reboot; stored key data copied to another device or altered is unusable (R3, release B4).

**Independent Test**: provision, reboot, same pubkey; copy `data.img` to an instance with another device secret → exit 3; flip a byte → exit 3 (quickstart.md "B4: persistence and binding").

### Verification for User Story 2

- [X] T027 [US2] Verify per research R-08: default HUK source on `vexpress` (`core/kernel/otp_stubs.c`), tee-supplicant storage path in the pinned `optee_client`, `/dev/vda` naming for virtio-mmio block on QEMU `virt` with `bsp/configs/linux.config`; record in `docs/design/device-binding.md`

### Tests for User Story 2 ⚠️ (write first, must fail)

- [X] T028 [US2] Extend `bsp/scripts/test_b4.sh` with persistence over `BOOTS` consecutive boots (default 2; the release gate in T061/T063 sets `BOOTS=10`, SC-003; same PEM on every boot), clone test (second OP-TEE build with another device secret, same `data.img` → `keyvault sign` exit 3, then exit 2), and tamper test (host alters data that OP-TEE reads in a TA storage file inside `data.img` with `debugfs` → exit 3, then exit 2)

### Implementation for User Story 2

- [X] T069 [US2] Add a provisioning power-loss check to `bsp/scripts/test_b4.sh`: run `keyvault provision` and kill QEMU after a random delay of 0–500 ms, 20 times on a fresh `data.img` each time; after each reboot `keyvault status` reports absent or present and `keyvault sign` either exits 2 or succeeds; a single exit 3 from the first command is accepted only if the following commands report absent / exit 2 (data-model.md Device key "States")
- [X] T072 [US2] Write Linux patch `bsp/patches/linux/0001-tee-optee-fail-requests-when-no-supplicant-is-runnin.patch` so a request fails instead of waiting without tee-supplicant, with `bsp/scripts/b4.exp` and a first `bsp/scripts/test_b4.sh` check (decision in `docs/design/keyvault-ta.md`)
- [X] T070 [US2] Add a supplicant-down check to `bsp/scripts/test_b4.sh`: stop tee-supplicant, `keyvault sign` exits 5 within 10 s (spec edge case "Linux helper not running"; extends the xtest check from T072)
- [X] T029 [US2] Add a `data-img` target in `bsp/Makefile` creating `bsp/out/bin/data.img` (ext4, 64 MiB, `mke2fs`) and add the virtio-blk drive to `QEMU_FLAGS` (research R-08); (`VIRTIO_BLK`, `VIRTIO_MMIO`, `EXT4_FS` are already in the arm64 defconfig, T027); the drive uses the relative name `file=data.img` because `test_b4.sh` also boots a second instance from another directory
- [X] T030 [US2] Change `bsp/br-ext/package/optee-client-lab/S30optee` to mount `/dev/vda` on `/var/lib/tee` before starting tee-supplicant and give user `teesuppl` write access to it (T027), unmounting it again on `stop` so that `data.img` is consistent when QEMU ends (`test_b4.sh` edits it from the host), failing clearly if the disk is missing (spec edge case: storage unavailable)
- [X] T031 [US2] Write OP-TEE patch `bsp/patches/optee_os/0001-plat-vexpress-qemu-device-unique-HUK.patch`: implement `tee_otp_get_hw_unique_key()` from `CFG_SKV_DEVICE_SECRET` for `vexpress-qemu_armv8a`, build error if unset (data-model.md Device secret, Stored key data) Also add a `bin-clone` target in `bsp/Makefile` building a second OP-TEE with another secret (own output directory) and `bsp/out/bin-clone/` holding the same files as `bsp/out/bin/` except `bl32*.bin`; the `test` recipe exports it as `CLONE_BIN` (used by `test_b4.sh`, T028)
- [X] T032 [US2] Write `bsp/scripts/provision-device.sh` generating 16 random bytes into `bsp/out/provision/device-secret` (refuse to overwrite without `--force`) and creating `data.img`; pass the secret to OP-TEE as `CFG_SKV_DEVICE_SECRET` in `bsp/Makefile` (data-model.md Device secret)
- [X] T033 [US2] Run `./bsp/dock make -C bsp test`; fix until all `test_b4.sh` persistence, clone and tamper checks pass and B1 still passes
- [X] T034 [P] [US2] Write `docs/design/device-binding.md` (HUK stand-in, limitation that the secret is in the BL32 image on the host) and add the matching threat and limitation to `docs/THREAT_MODEL.md`

**Checkpoint**: B4 (R2 + R3) complete; tag-ready after US5 release flow

---

## Phase 5: User Story 3 - Only vendor-signed firmware boots (Priority: P3)

**Goal**: Trusted Board Boot with test keys; tampered, foreign-key and rolled-back images rejected (R5, release B5).

**Independent Test**: signed image boots; each tampered stage, a foreign-key image, and a lower security version after a newer one stop the boot (quickstart.md "B5: secure boot").

### Verification for User Story 3

- [X] T035 [US3] Verify per research R-09: Mbed TLS version required by TF-A `lts-v2.14` (`docs/getting_started/prerequisites.rst`), how `plat/qemu` builds the ROTPK hash from `ROT_KEY`, `PLAT_QEMU_FIP_BASE`, that pflash unit 0 is secure-only with `secure=on`; record in `docs/design/secure-boot.md`
- [X] T036 [US3] Verify per research R-10: current `plat_get_nv_ctr`/`plat_set_nv_ctr` in `plat/qemu/common/qemu_trusted_boot.c`, CFI command set of QEMU `hw/block/pflash_cfi01.c` vs TF-A's CFI driver, when TF-A updates NV counters during authentication; record in `docs/design/nv-counters.md`

### Tests for User Story 3 ⚠️ (write first, must fail)

- [X] T037 [US3] Write `bsp/scripts/b5.exp` and `bsp/scripts/test_b5.sh`: valid image boots to shell; for each of BL2, BL31, BL32, BL33 a one-byte-modified FIP fails with an authentication message and no `Linux version`; an image signed with a foreign root key fails; boot security version N+1 then N fails with a rollback message (FR-016)

### Implementation for User Story 3

- [X] T038 [US3] Use the Mbed TLS that TF-A pins as its nested submodule `third_party/trusted-firmware-a/contrib/mbed-tls` (3.6.7, commit `068ff080b369`; no new submodule, T035): set `MBEDTLS_DIR` to that path in `bsp/Makefile`, make clean checkouts and CI initialize it (`git submodule update --init --recursive third_party/trusted-firmware-a`), and list it in the README component table
- [X] T039 [P] [US3] Write `bsp/scripts/gen-test-keys.sh` generating ROT, trusted-world, non-trusted-world and content keys into `bsp/out/test-keys/` (refuse to overwrite; never under version control) (data-model.md Firmware image.Keys)
- [X] T040 [US3] Add `TBB=1` build mode in `bsp/Makefile`: TF-A with `TRUSTED_BOARD_BOOT=1 GENERATE_COT=1 MBEDTLS_DIR`, key paths, `TFW_NVCTR_VAL`/`NTFW_NVCTR_VAL` from `SKV_SECURITY_VERSION`, each flag explained (data-model.md Firmware image.Certificates, Firmware image.ROTPK, Anti-rollback counter.Source of image value)
- [X] T041 [US3] Add a `flash` target in `bsp/Makefile` assembling `bsp/out/bin/flash.bin` (BL1 at 0, FIP at the verified FIP offset, NV counter sector at the end) and switch `QEMU_FLAGS` to `-drive if=pflash,unit=0,format=raw,file=flash.bin` when `TBB=1` (data-model.md Firmware image.Flash image)
- [X] T042 [US3] Write TF-A patch `bsp/patches/tf-a/0003-plat-qemu-keep-the-NV-counters-in-secure-flash.patch` implementing `plat_get_nv_ctr`/`plat_set_nv_ctr` on the reserved flash sector, monotonic only (data-model.md Anti-rollback counter.Trusted FW counter, Anti-rollback counter.Non-trusted FW counter, Anti-rollback counter.Update); also map the last flash sector device/read-write in BL1 and BL2 (the flash is cacheable read-only today) and keep two copies of each counter for power loss (`docs/design/nv-counters.md`, T036)
- [X] T073 [US3] Write TF-A patch `bsp/patches/tf-a/0004-auth-report-authentication-and-rollback-failures.patch`: on a failed authentication BL1 and BL2 print `ERROR:   <stage>: <image> authentication failed` (stage BL1 or BL2, image BL2/BL31/BL32/BL33 as in the FIP) and on a counter below the platform's `ERROR:   <stage>: <image> rejected: security version <cert> is lower than <platform> (rollback)`; upstream only prints `Failed to load image id N (-80)`, which names neither the image nor the reason (FR-016; messages are what `test_b5.sh` matches)
- [X] T043 [US3] Extend `bsp/scripts/provision-device.sh` to initialize the NV counter sector in `flash.bin` to 0
- [X] T044 [US3] Add a `b5-images` target in `bsp/Makefile` building into `bsp/out/b5/` the flash images `test_b5.sh` needs (`flash.bin` version N, `flash-next.bin` version N+1, `flash-foreign.bin` signed with another root key), export `B5_DIR`, `FIPTOOL` and `TBB` from the `test` recipe, and make `test` depend on it with `TBB=1`; run `./bsp/dock make -C bsp TBB=1 test` and fix until B1, B4 and B5 checks pass with TBB enabled
- [X] T045 [P] [US3] Finish `docs/design/secure-boot.md` and `docs/design/nv-counters.md`; document the NV counter maximum behavior in `docs/design/nv-counters.md`; add secure boot threats and the "chain ends at BL33, kernel not verified" limitation to `docs/THREAT_MODEL.md`

**Checkpoint**: B5 complete; TBB becomes the default build in US5

---

## Phase 6: User Story 4 - Platform services through a documented interface (Priority: P4)

**Goal**: SiP SMC service in BL31 with a DT-probed Linux driver and a published ABI (R4, release B3).

**Independent Test**: sysfs values match the ABI document; an unknown SiP function returns `SMC_UNK`; without the DT node the driver does not load (quickstart.md "B3").

### Verification and contracts for User Story 4

- [X] T046 [US4] Verify per research R-03: SMCCC DEN0028 SiP OEN, fast/SMC32 bits, UID (`0xFF01`) and revision (`0xFF03`) numbers, `NOT_SUPPORTED` = -1; TF-A `lts-v2.14.14` `runtime_svc.h`/`smccc.h` macro names; no existing SiP service in `plat/qemu`; record in `docs/SIP_SMC_ABI.md` sources section
- [X] T047 [US4] Verify per research R-04: QEMU BL2 DT fix-up in `qemu_bl2_setup.c` edits the DTB in place and U-Boot passes it to Linux unchanged (compare `/proc/device-tree/psci` with TF-A's node on a B1 boot)
- [X] T048 [US4] Publish `docs/SIP_SMC_ABI.md` from `specs/001-secure-key-vault/contracts/sip-smc-abi.md` with the fixed UID value and verified sysfs paths (data-model.md Platform service.Function ID, Platform service.Result, Platform service.Unknown ID)

### Tests for User Story 4 ⚠️ (write first, must fail)

- [X] T049 [US4] Write `bsp/scripts/b3.exp` and `bsp/scripts/test_b3.sh`: sysfs `abi_version` = `1.0`, `firmware_version` = `bsp/VERSION`, `platform_id` = `QEMU rev 1`; debugfs `raw_call` with an undefined SiP ID returns `w0=0xffffffff` and the system keeps running; a run with the DT node disabled (test-only TF-A build flag) shows no driver probe and still boots; the disabled run uses `NONODE_BIN`, the directory made by a `bin-nonode` target in `bsp/Makefile` (T052: TF-A built with `SKV_DT_NODE=0`, so only its BL2 differs; with `TBB=1` a FIP of its own)

### Implementation for User Story 4

- [X] T050 [US4] Write TF-A patch `bsp/patches/tf-a/0001-plat-qemu-add-a-SiP-platform-service.patch`: `DECLARE_RT_SVC` handler in `plat/qemu/common/qemu_sip_svc.c` implementing the functions in `contracts/sip-smc-abi.md` and the `SMC_UNK` default, version values from build defines (data-model.md Platform service.Function ID, Platform service.Result, Platform service.Unknown ID)
- [X] T051 [US4] Pass `SKV_VER_MAJOR/MINOR/PATCH` to TF-A in `bsp/Makefile` and explain the flags
- [X] T052 [US4] Write TF-A patch `bsp/patches/tf-a/0002-plat-qemu-describe-the-SiP-service-in-the-device-tre.patch` adding the `firmware/skv-platform` node in the BL2 DT fix-up, guarded by a build option for the negative test
- [X] T053 [P] [US4] Write Linux patch `bsp/patches/linux/0002-dt-bindings-vendor-prefixes-add-skv.patch` and `0003-dt-bindings-firmware-add-skv-platform-services.patch` (YAML binding per `contracts/sip-smc-abi.md`)
- [X] T054 [US4] Write Linux patch `bsp/patches/linux/0004-firmware-add-the-Secure-Key-Vault-platform-services-.patch`: platform driver matching `skv,platform-services`, checks revision major == 1, sysfs attributes, debugfs `raw_call` limited to the SiP range, Kconfig `SKV_PLATFORM` (data-model.md Platform service.Result)
- [X] T055 [US4] Enable `CONFIG_SKV_PLATFORM=y` and `CONFIG_DEBUG_FS=y` in `bsp/configs/linux.config`
- [X] T056 [US4] Run `./bsp/dock make -C bsp checkpatch test`; fix until patches are checkpatch-clean and `test_b3.sh` plus B1 pass

**Checkpoint**: B3 complete

---

## Phase 7: User Story 5 - Reproducible builds and release evidence (Priority: P5)

**Goal**: Full suite in CI with caching and artifacts; tagged releases rebuildable from a clean checkout (R1, R6, release B6).

**Independent Test**: clean checkout of a tag builds and passes `make -C bsp test`; CI blocks a failing change; release page has images, logs, notes (quickstart.md "B6").

### Tests for User Story 5 ⚠️

- [ ] T057 [US5] Add a CI job step in `.github/workflows/ci.yml` running `./bsp/dock make -C bsp test` (all releases, TBB on) and verify on a throwaway branch that a deliberately failing check fails the job (step written in `.github/workflows/ci.yml`; the check on a throwaway branch needs GitHub Actions and is the repository owner's to do, `docs/releases/README.md`)

### Implementation for User Story 5

- [X] T058 [US5] Make `TBB=1` the default in `bsp/Makefile` and run `provision-device.sh` and `gen-test-keys.sh` automatically in the `test` target when their outputs are missing
- [X] T059 [US5] Add caching to `.github/workflows/ci.yml` for the Docker image, `bsp/out/dl` (exists), and ccache for TF-A/OP-TEE/Linux; check sizes against the cache limit (research R-12)
- [X] T060 [US5] Upload `console.log`, `secure.log`, test summary and images as artifacts in `.github/workflows/ci.yml`
- [X] T061 [US5] Add a tag-triggered release job in `.github/workflows/release.yml` that checks the tag equals `bsp/VERSION`, builds from a clean checkout, runs `make -C bsp test REPEAT=10 BOOTS=10`, and publishes flash image, `Image`, `rootfs.cpio.gz`, logs and `docs/releases/<tag>.md` (data-model.md Release)
- [ ] T071 [US5] Enable a required status check for the `part-b` CI job on `master` in the GitHub repository settings (done by the repository owner) and record it in `docs/releases/README.md` (FR-018)
- [X] T062 [US5] Write `docs/releases/v0.3.0.md` template content (requirements covered, interface versions, known limitations) and a release checklist in `docs/releases/README.md`
- [ ] T063 [US5] Run `./bsp/dock make -C bsp clean test REPEAT=10 BOOTS=10` locally from a fresh clone and record the result (SC-007, SC-008)

**Checkpoint**: All stories complete; release can be tagged

---

## Phase 8: Polish & Cross-Cutting Concerns

- [ ] T064 [P] Update `README.md`: B3–B6 status, new components (Mbed TLS), build/run commands (`provision-device.sh`, `gen-test-keys.sh`, `TBB`), links to `docs/SIP_SMC_ABI.md`, `docs/KEYVAULT_API.md`, `docs/THREAT_MODEL.md`
- [ ] T065 [P] Check every patch for SPDX headers and preserved license headers (Principle III) and every new file under `bsp/keyvault/` for an SPDX line
- [ ] T066 Walk through `specs/001-secure-key-vault/quickstart.md` by hand on a clean build and fix any step that differs (SC-005: provision and first signature within 5 minutes)
- [ ] T067 Update the traceability table in `specs/001-secure-key-vault/plan.md` with the final test names and confirm every requirement R1–R6 maps to a passing test (SC-009)

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)** → **Foundational (Phase 2)** → user stories → **Polish (Phase 8)**
- Foundational T005–T007 block every story (patched builds); T008–T009 block every test script

### User Story Dependencies

- **US1 (P1, B4)**: after Foundational; no other story needed
- **US2 (P2, B4)**: after US1 (needs the TA and CLI to observe persistence)
- **US3 (P3, B5)**: after Foundational; independent of US1/US2, but T044 runs the B4 tests with TBB, so finish after US2 if both are in flight
- **US4 (P4, B3)**: after Foundational; independent of US1–US3 (different components: TF-A BL31/BL2, Linux)
- **US5 (P5, B6)**: after US1–US4

US3 and US4 both patch TF-A: keep patch numbering as listed (0001–0002 for US4, 0003 for US3) and rebase the series if US3 lands first.

### Within Each User Story

- Verify tasks → contract/doc publication → test script (fails) → implementation → green run → docs

### Parallel Opportunities

- Setup: T003, T004
- Foundational: T010 alongside T008–T009
- US1: T012 with T011; T016 with T014 (T015 and T068 after T014, same file); T020 with T017–T019; T025, T026 any time after T013
- US4 can run fully in parallel with US1/US2 (different files)
- US3 T039 in parallel with T038

---

## Parallel Example: User Story 1

```bash
Task: "Verify DER layouts per research R-07 in docs/design/keyvault-ta.md"
Task: "Add SHA-256 and DER unit tests in bsp/keyvault/lib/test/test_lib.c"
Task: "Implement SHA-256 in bsp/keyvault/lib/sha256.c and DER in bsp/keyvault/lib/der.c"
Task: "Write docs/design/pkcs11-vs-keyvault.md"
```

## Parallel Example: User Story 4 alongside User Story 1

```bash
Task: "Write TF-A patch bsp/patches/tf-a/0001-plat-qemu-add-a-SiP-platform-service.patch"
Task: "Implement KV_CMD_GET_PUBKEY and KV_CMD_SIGN_DIGEST in bsp/keyvault/ta/keyvault_ta.c"
```

---

## Implementation Strategy

### MVP First (User Story 1)

1. Phase 1 + Phase 2 (B1 still green)
2. Phase 3 (US1): sign and verify within one boot
3. **STOP and VALIDATE** with `test_b4.sh` sign checks and the host `openssl` verification

### Incremental Delivery (README releases)

1. US4 → B3 (can be first if preferred; it is the smallest)
2. US1 + US2 → B4
3. US3 → B5
4. US5 → B6, then tag `v0.3.0` or the version in `bsp/VERSION`

---

## Notes

- Every release keeps all earlier test scripts green (`make -C bsp test` runs them all)
- Commit after each task or logical group with a release prefix (`B3:`, `B4:`, ...)
- No private key, device secret or generated test key is ever committed
