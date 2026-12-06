# Implementation Plan: Secure Key Vault (Part B)

**Branch**: `001-secure-key-vault` | **Date**: 2026-12-03 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/001-secure-key-vault/spec.md`

## Summary

Build the Secure Key Vault on top of the B1 platform (TF-A → OP-TEE → U-Boot → Linux on QEMU
`virt`). The work is delivered as four releases that follow the README:

- **B3 Platform service API (R4)**: a SiP runtime service in TF-A BL31 that answers three
  SMCCC fast calls (ABI revision, firmware version, platform ID) and returns `SMC_UNK` for
  anything else; a Linux platform driver, probed from a device tree node that TF-A BL2 adds,
  exposes the results in sysfs.
- **B4 Key Vault MVP (R2, R3)**: an OP-TEE Trusted Application that generates one ECDSA
  P-256 key per device, stores it as a persistent object in OP-TEE secure storage, and signs
  SHA-256 digests; a C client library (`libkeyvault`) and CLI (`keyvault`) in Linux. Secure
  storage moves to a persistent virtio disk, and OP-TEE's hardware unique key comes from a
  per-device secret so stored keys are bound to the device.
- **B5 Secure boot (R5)**: TF-A Trusted Board Boot with a generated certificate chain,
  ROTPK hash in BL1, and anti-rollback NV counters persisted in secure flash; a script
  generates test keys and the flash image.
- **B6 Release readiness (R6)**: the full test suite in CI with caching, artifacts, and a
  tagged release.

B1 (R1) is done and is the baseline every release must keep passing.

## Technical Context

**Language/Version**: C (C11 for our code; upstream C dialect inside TF-A, OP-TEE, Linux),
AArch64 assembly only where TF-A requires it; POSIX shell and `expect` for tests.

**Primary Dependencies**: TF-A `lts-v2.14.14`, OP-TEE OS/client/test `4.11.0`, U-Boot
`v2026.10`, Linux `v6.18.63`, Buildroot `2026.02.3`, Arm GNU Toolchain `14.3.rel1`. New:
Mbed TLS (pinned to the version required by TF-A `lts-v2.14`, see research R-09) for Trusted
Board Boot. Host tools in the container: OpenSSL (`cert_create`, verification), e2fsprogs.

**Storage**: OP-TEE secure storage (REE FS, files under `/var/lib/tee` served by
`tee-supplicant`) on a persistent ext4 virtio-blk disk image; NV counters in a reserved
sector of QEMU secure flash (pflash unit 0).

**Testing**: pattern-based boot tests driven by `expect` (as `bsp/scripts/test_b1.sh`), one
script per release (`test_b3.sh`, `test_b4.sh`, `test_b5.sh`), aggregated by
`make -C bsp test`; host-side verification with `openssl`; `checkpatch.pl` on every patch;
`xtest` smoke set kept from B1.

**Target Platform**: QEMU `virt` (`secure=on`, `virtualization=off`, `gic-version=3`),
Cortex-A53, 2 CPUs, 1 GiB, run inside the pinned Debian 13 build container.

**Project Type**: embedded firmware + Trusted Application + Linux kernel driver + user-space
C library and CLI (BSP).

**Performance Goals**: one signature in < 1 s end to end from the CLI (SC-006).

**Constraints**: private key never leaves the TA (FR-004); no upstream source copied
(Principle III); all flags in `bsp/Makefile` (Principle VI); no private key in git (FR-015);
`third_party/` stays at the pinned commits.

**Scale/Scope**: one device key per device; 3 SiP services + standard UID/revision queries; 4 TA commands; ~8 patches
across TF-A, OP-TEE OS, Linux; 4 release test scripts.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Gate | Pre-design | Post-design |
|-----------|------|------------|-------------|
| I. Verify hardware facts | Every address, register, ABI value, QEMU behavior has a primary source before use | PASS: research.md lists each fact with its source and marks facts still to verify as the first task of their release | PASS |
| II. Interfaces are contracts | SMC ABI, TA commands, client API, CLI documented and versioned before code | PASS: `contracts/` written in Phase 1, each with a version and error table | PASS |
| III. Upstream pinned and unmodified | Submodules at pinned tags; changes as `format-patch` series in `bsp/patches/<component>/`; checkpatch; SPDX | PASS: patches applied to git worktrees under `bsp/out/src/` (R-02), so `third_party/` is never modified; Mbed TLS added as a pinned submodule | PASS |
| IV. Requirements tested automatically | Every R → release → automated test; CI blocks on failure | PASS: traceability table below; each release adds a test script to `make -C bsp test` | PASS |
| V. Secrets stay in Secure world | No key export; reject unknown requests; test keys generated; negative tests; threat model | PASS: TA has no export command; SiP returns `SMC_UNK`; keys in `bsp/out/test-keys/` (ignored); negative tests in B4/B5; `docs/THREAT_MODEL.md` in B4 | PASS |
| VI. Reproducible, explicit builds | Docker image pinned; flags in `bsp/Makefile`; release builds from clean checkout | PASS: new packages (e2fsprogs) added to the Dockerfile; every new flag explained in `bsp/Makefile` | PASS |
| VII. Product documentation | Interface docs, threat model, release notes, design notes | PASS: contracts become `docs/` interface documents; design notes for PKCS#11 comparison, device binding, NV counter storage | PASS |

No violations; Complexity Tracking is empty.

### Requirement traceability

| Req | Release | Automated test (final names) | Named deliverables | Result |
|-----|---------|------------------------------|--------------------|--------|
| R1 | B1 | `test_b1.sh`: every boot stage, OP-TEE found, `xtest` smoke set, power-off; also run on every secure boot build | `bsp/Makefile`, `bsp/docker/`, `.github/workflows/ci.yml` | pass |
| R4 | B3 | `test_b3.sh`: sysfs values match the ABI document, UID, revision, version and platform id through `raw_call`, undefined and SMC64 function IDs return `SMC_UNK`, IDs outside the SiP range refused, driver absent without the DT node (`bin-nonode`) | `docs/SIP_SMC_ABI.md`, TF-A patches 0001 and 0002, Linux patches 0002-0004 | pass |
| R2 | B4 | `test_b4.sh`: no key gives exit 2, provision `created` then `exists`, signatures of a file, of stdin and of an empty file verify with host `openssl` and fail after one byte changes, four parallel signatures, export sweep of the TA (`kv-probe`, command IDs 0-255 and parameter types), format of the TA log lines, supplicant down gives exit 5; `make keyvault-unit` (SHA-256 vectors, DER and PEM against OpenSSL) | `docs/KEYVAULT_API.md`, `docs/THREAT_MODEL.md`, `docs/design/pkcs11-vs-keyvault.md` | pass |
| R3 | B4 | `test_b4.sh`: same public key after every one of `BOOTS` boots (2 by default, 10 at the release gate), storage cloned to an instance with another device secret gives exit 3 then 2, altered key object gives exit 3 then 2 and `provision` makes a new key, `POWER_CUTS` power cuts while provisioning leave a whole key or none | `docs/design/device-binding.md`, OP-TEE patch 0001, `bsp/scripts/provision-device.sh` | pass |
| R5 | B5 | `test_b5.sh`: valid image boots; one changed byte in BL2, BL31, BL32 or BL33, and an image signed by another root key, do not boot, with the stage and image named; a lower security version is refused after a higher one booted (`rollback`) | `bsp/scripts/gen-test-keys.sh`, `docs/design/secure-boot.md`, `docs/design/nv-counters.md`, TF-A patches 0003 and 0004 | pass |
| R6 | B6 | `ci.yml` runs `make -C bsp test` on every change; `release.yml` runs `make -C bsp test REPEAT=10 BOOTS=10` on a tag | `.github/workflows/`, `docs/releases/` | workflows written; 10-run gate passed (T063, `docs/releases/v0.3.0.md`); first run on GitHub passed; required check `part-b` enabled on `master` (T071); failing-check test (T057) not run |

SC-009 holds for R1-R5 by passing tests (`make -C bsp test`, run 2026-12-06 on the default
secure boot build); R6 is mapped to named deliverables until its gate has run.

## Project Structure

### Documentation (this feature)

```text
specs/001-secure-key-vault/
├── plan.md              # This file
├── research.md          # Phase 0: decisions and facts to verify
├── data-model.md        # Phase 1: entities, states, validation
├── quickstart.md        # Phase 1: end-to-end validation guide
├── contracts/
│   ├── sip-smc-abi.md       # SiP SMC ABI v1.0 + DT binding
│   ├── keyvault-ta.md       # TA command interface v1
│   ├── libkeyvault.md       # C client library API v1
│   └── keyvault-cli.md      # CLI v1
└── tasks.md             # Phase 2 (/speckit-tasks)
```

### Source Code (repository root)

```text
bsp/
├── Makefile                    # + patch, data-img, keyvault, fip/flash, test targets
├── VERSION                     # product version (e.g. 0.3.0) + security version (NV counter)
├── docker/Dockerfile           # + e2fsprogs
├── configs/                    # + linux.config: SKV driver, VIRTIO_BLK, EXT4
├── patches/
│   ├── tf-a/                   # SiP service, DT node in BL2, NV counters in flash
│   ├── optee_os/               # per-device HUK for vexpress-qemu_armv8a
│   └── linux/                  # SKV platform driver and its DT binding; OP-TEE driver
│                               #   fails requests without tee-supplicant
├── keyvault/
│   ├── ta/                     # Key Vault TA (built against the TA dev kit)
│   ├── lib/                    # libkeyvault (libteec, SHA-256, DER encoding)
│   └── cli/                    # keyvault command-line tool
├── br-ext/package/
│   ├── keyvault/               # Buildroot package: TA + lib + CLI from bsp/keyvault/
│   └── optee-client-lab/S30optee  # mount data disk before tee-supplicant
└── scripts/
    ├── apply-patches.sh        # worktree per patched component + git am
    ├── gen-test-keys.sh        # ROT/trusted-world/non-trusted-world test keys
    ├── provision-device.sh     # per-device secret, data disk, NV counter reset
    ├── test_b1.sh test_b3.sh test_b4.sh test_b5.sh
    └── *.exp                   # expect drivers
docs/
├── SIP_SMC_ABI.md  KEYVAULT_API.md  THREAT_MODEL.md
├── design/                     # ADR-style design notes
└── releases/                   # release notes per tag
third_party/mbedtls/            # new pinned submodule (B5)
.github/workflows/ci.yml        # + caching, artifacts, release job (B6)
```

**Structure Decision**: our own Secure Key Vault code (TA, library, CLI) lives in
`bsp/keyvault/` and is built through a Buildroot package in `bsp/br-ext/`, like the existing
OP-TEE user-space packages. All changes to upstream code are patch series in
`bsp/patches/<component>/`, applied to worktrees in `bsp/out/src/` by
`bsp/scripts/apply-patches.sh`.

## Release plan

| Release | Depends on | Main steps |
|---------|------------|------------|
| B3 | B1 | verify SMCCC/TF-A facts → write ABI doc → TF-A SiP service patch → BL2 DT node patch → Linux driver + binding patch → `test_b3.sh` |
| B4 | B1 (B3 independent) | persistent data disk → per-device HUK patch → TA → libkeyvault → CLI → `test_b4.sh` (incl. negative tests) → threat model + design notes |
| B5 | B1 (best after B4) | Mbed TLS submodule → test keys script → TBB build + flash image → NV counter flash patch → `test_b5.sh` |
| B6 | B3–B5 | CI caching + artifacts → `REPEAT` support → release workflow + notes → tag |

B3 and B4 touch different components and can proceed in parallel.

## Complexity Tracking

No constitution violations to justify.
