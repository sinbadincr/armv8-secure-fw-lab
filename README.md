# armv8-secure-fw-lab

**Secure firmware on ARMv8-A (AArch64)**: a secure platform built on Arm
Trusted Firmware-A (TF-A) and OP-TEE, plus the bare-metal groundwork that came
before it.

- **Part A** was the learning phase: bare-metal EL3 firmware written from
  scratch to understand CPU reset, exceptions, SMC calls and the
  secure/non-secure split. It is finished and kept as a reference and
  regression suite.
- **Part B** is a product: the *Secure Key Vault*, a TF-A + OP-TEE + Linux
  platform that gives Linux applications a hardware-backed signing service.
  It is built against written requirements and shipped as tagged releases.

> **Status:** Part A is done; Part B is in progress (see the
> [Roadmap](#roadmap)). Project rules (interfaces, testing, security, releases)
> are in the [constitution](.specify/memory/constitution.md). Hardware
> addresses and QEMU behaviors are verified against a primary source before
> they are used in code, and the source is cited where they are used.

## Roadmap

The project has three parts. **Part A** is done; **Part B** is being worked on
now.

| Part | Goal | Platform |
|------|------|----------|
| **A** | Bare-metal AArch64 firmware written from scratch | QEMU `virt`, `secure=on`, Cortex-A53 |
| **B** | "Secure Key Vault": TF-A + OP-TEE + Linux, end to end | QEMU, Docker build |
| **C** | U-Boot, Linux driver, device tree, Yocto practice | BeagleBone Black (real hardware) |

### Part A: bare-metal firmware (done)

The firmware starts at CPU reset in **EL3**, with no TF-A and no external
libraries. Each milestone adds one layer.

| # | Milestone | What it teaches |
|---|-----------|-----------------|
| A1 | `start.S`, linker script, Makefile | Reset entry, stack setup, clearing BSS, jumping to C `main()` |
| A2 | PL011 UART driver (polling) | MMIO with `volatile`, `uart_putc` / `uart_puts`, a minimal `printf` |
| A3 | EL3 vector table and exception handler | Exception model; reading `ESR_EL3`, `ELR_EL3`, `FAR_EL3`; deliberate faults |
| A4 | EL3 → EL1 with `eret` (first Secure EL1, then Non-secure EL1 via `SCR_EL3.NS`), then `smc` back to EL3 | Exception levels, secure/non-secure world switch, SMCCC (function ID in `x0`, args in `x1`–`x3`), returning a result |
| A5 | MMU at Non-secure EL1 with hand-written translation tables | Page tables, Device vs. Normal memory attributes |
| A6 | GICv3 and generic timer (one PPI) | Interrupt routing, periodic timer interrupts |

Design decisions for Part A:

- The final payload runs in **Non-secure EL1**, like BL31 handing over to
  BL33/Linux in Part B. The EL3 firmware lives in Secure RAM and the payload in
  Non-secure RAM, so the A1 linker script reserves both regions.
- The interrupt controller is **GICv3** (`-M virt,secure=on,gic-version=3`),
  using the `ICC_*` system registers, not the GICv2 MMIO CPU interface.
- Every milestone has an automated check: a GDB batch script for A1, and
  UART-output pattern checks for A2–A6 (no word-for-word diffs).
  The first GDB session of each milestone is still done by hand.

### Part B: Secure Key Vault (current)

**Product.** A secure platform for an ARMv8 device that gives Linux
applications a hardware-backed signing service. The device key is generated
and kept in the Secure world: an attacker with root on Linux can ask for
signatures, but can never read the key. The device only boots firmware signed
by the vendor.

**Platform.** TF-A (BL1, BL2, BL31 at EL3) → OP-TEE (BL32, Secure EL1) →
U-Boot (BL33) → Linux (Non-secure EL1). QEMU `virt` (Cortex-A53,
`secure=on`) stands in for the board.

**Requirements**

| ID | Requirement |
|----|-------------|
| R1 | The full stack boots from pinned upstream sources, with a reproducible build |
| R2 | A Linux application can sign data with the device key through a client library; the private key never leaves the Secure world |
| R3 | The device key survives a reboot and is bound to the device |
| R4 | Platform firmware offers vendor (SiP) services to Linux through a documented SMC ABI |
| R5 | Only vendor-signed firmware boots; tampered or older images are rejected |
| R6 | Every change is built and boot-tested automatically; releases ship with their images and test logs |

**Releases**

| # | Release | Deliverables | Acceptance criteria | Covers | Status |
|---|---------|--------------|---------------------|--------|--------|
| B1 | Platform bring-up | Unmodified upstream stack, Docker build environment, Buildroot rootfs, boot test | Boots to a shell; `xtest` smoke set passes; boot test script; CI builds the stack | R1 | Done |
| B3 | Platform service API | SiP SMC service in BL31 (patch series), DT-probed Linux driver, SMC ABI document | User-space test passes; an unknown function ID returns `SMC_UNK`; `checkpatch.pl` clean | R4 | Done |
| B4 | Key Vault MVP | Key Vault Trusted Application, client library and CLI, threat model | Data signed in the TEE verifies on the host with `openssl`; no command exports the key; the key survives a reboot; `docs/THREAT_MODEL.md`; design note comparing with OP-TEE's PKCS#11 TA | R2, R3 | Done |
| B5 | Secure boot | Trusted Board Boot with a certificate chain (`cert_create`), ROTPK, anti-rollback NV counters, test-key provisioning script | A valid image boots; a tampered image and a rolled-back image are rejected | R5 | Done |
| B6 | Release readiness | Full test suite in CI with build caching, boot logs as artifacts, tagged release with images | Full suite passes in CI; `make test REPEAT=10` passes; a tagged release builds from a clean checkout | R6 | CI and release workflows written; the 10-run gate and the repository settings are pending (`docs/releases/README.md`) |

Out of scope: real hardware (Part C), RPMB-backed storage, remote
attestation, more than one key per device.

Engineering practices:

- **Pinned upstream versions** (no `master`), tracked as shallow git
  submodules under `third_party/`. Changes to upstream live as patch series in
  `bsp/patches/<component>/` (`git format-patch`), applied by a script.
- **Own build system.** `bsp/Makefile` builds each component with explicit
  flags, so every flag is visible and explained. The OP-TEE `build` repository
  (`qemu_v8.mk`) is used only as a **reference** for known-good flags, not as
  the build system.
- **Reproducible build** in a Docker image (`bsp/docker/`) with a pinned base
  image and toolchain; CI uses the same image.
- **Upstream coding style** for code that touches TF-A, OP-TEE and Linux
  (`checkpatch.pl`, SPDX headers).
- **Interfaces are contracts.** The SMC ABI, the TA command interface, the
  client library API and the CLI are documented before they are implemented,
  carry a version, and define their error behavior.
- **Requirement traceability.** Every requirement maps to the release that
  delivers it and to an automated test that proves it; CI runs them all.
- **Releases** are tagged with semantic versions and ship images, boot and
  test logs, release notes, and a design note for each significant decision.

| Component | Version | Role |
|-----------|---------|------|
| TF-A | `lts-v2.14.14` | BL1, BL2, BL31 (EL3 runtime, SPD `opteed`) |
| OP-TEE OS / client / test | `4.11.0` | BL32 (Secure EL1), `tee-supplicant` + `libteec`, `xtest` |
| U-Boot | `v2026.10` | BL33, loads Linux |
| Linux | `v6.18.63` (LTS) | Non-secure OS |
| Buildroot | `2026.02.3` (LTS) | Root filesystem (initramfs) |
| Mbed TLS | `3.6.7` (pinned by TF-A as its submodule `contrib/mbed-tls`) | Signature and hash checks of secure boot (B5); TF-A compiles it, nothing is installed |
| Arm GNU Toolchain | `14.3.rel1` (`aarch64-none-linux-gnu`) | Single cross compiler for every component |

### Part C: real hardware (later)

BeagleBone Black (TI AM335x, Cortex-A8, ARMv7-A 32-bit) for U-Boot, a Linux
driver, device tree and Yocto. It is **not** used for Parts A and B, because it
is not ARMv8 and gives no usable TrustZone for custom code.

## Architecture (Part A, target design)

```
 Host (Debian 13)
 ┌─────────────────────────────────────────────────────────────┐
 │  aarch64-linux-gnu-gcc ──► firmware.elf / firmware.bin      │
 │                                  │                          │
 │                                  ▼                          │
 │  qemu-system-aarch64 -M virt,secure=on -cpu cortex-a53      │
 │  ┌───────────────────────────────────────────────────────┐  │
 │  │  Emulated Arm system                                  │  │
 │  │                                                       │  │
 │  │   EL3  firmware: reset entry, vectors, SMC handler    │  │
 │  │    │ ▲                                                │  │
 │  │ eret │ │ smc                                          │  │
 │  │    ▼ │                                                │  │
 │  │   EL1  test payload: MMU on, timer IRQ                │  │
 │  │                                                       │  │
 │  │   Devices: PL011 UART, GIC, generic timer, RAM        │  │
 │  └───────────────────────────────────────────────────────┘  │
 │        ▲ serial console             ▲ gdbstub (-s -S)       │
 │        └──── terminal               └──── gdb-multiarch     │
 └─────────────────────────────────────────────────────────────┘
```

## Repository layout

```
armv8-secure-fw-lab/
├── README.md
├── LICENSE             # BSD-3-Clause
├── Makefile            # Part A build
├── docs/
│   ├── NOTES.md        # Part A learning log: what was done, bugs, how they were debugged
│   ├── KEYVAULT_API.md, SIP_SMC_ABI.md, THREAT_MODEL.md   # Part B interfaces and threat model
│   ├── design/         # Part B design notes
│   └── releases/       # release notes and the release checklist
├── scripts/            # Part A test scripts, dock + docker/ (test container)
├── linker/             # Part A linker script
├── src/ include/ payload/   # Part A firmware and EL1 payload
├── third_party/        # Part B: pinned upstream submodules (TF-A, OP-TEE, U-Boot, Linux, Buildroot)
├── bsp/                # Part B: our build system and code
│   ├── Makefile        # builds every component out of tree into bsp/out/
│   ├── dock            # runs a command inside the build container
│   ├── docker/         # Dockerfile of the build container
│   ├── configs/        # Kconfig fragments (U-Boot, Linux) and the Buildroot defconfig
│   ├── br-ext/         # Buildroot external tree: OP-TEE user space and the keyvault package
│   ├── keyvault/       # Key Vault: TA (ta/), libkeyvault (lib/), keyvault command (cli/)
│   ├── patches/        # patches on the upstream sources: tf-a/, optee_os/, linux/
│   ├── VERSION         # product version and security version (anti-rollback counter)
│   └── scripts/        # Part B tests, key and device provisioning, flash image tools
└── .github/workflows/  # CI for Part A and Part B
```

## Prerequisites

Part A uses native tools on Debian 13 (trixie):

| Tool | Debian package |
|------|----------------|
| `aarch64-linux-gnu-gcc` (built with `-ffreestanding -nostdlib`) | `gcc-aarch64-linux-gnu` |
| `aarch64-linux-gnu-ld`, `objdump`, `objcopy` | `binutils-aarch64-linux-gnu` |
| `qemu-system-aarch64` | `qemu-system-arm` |
| `gdb-multiarch` | `gdb-multiarch` |
| `make`, `git` | `make`, `git` |
| `dtc` | `device-tree-compiler` |

`aarch64-none-elf-gcc` is not packaged in Debian, so the Linux cross toolchain
is used in freestanding mode instead.

```sh
sudo apt install gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
                 qemu-system-arm gdb-multiarch make git device-tree-compiler
```

On other distributions the QEMU version may be too old: with Ubuntu 24.04's QEMU
8.2.2, tests A3-A6 fail because an unaligned load with the MMU off does not
fault. With Docker installed, run Part A in a Debian 13 container instead:
`make docker-test`.

Part B additionally needs Docker. Every Part B tool (toolchain, QEMU, Buildroot
host dependencies) lives in the Docker image, so nothing else is installed on
the host. Plan for about 15 GB of free disk space (sources, build output and
the image).

## Build and run

Part A (native tools):

```sh
make            # build the firmware ELF/binary
make run        # run on QEMU, serial output on the terminal
make debug      # run on QEMU paused, waiting for GDB (-s -S)
make test       # run the checks of all finished milestones (regression check)
make docker-test  # the same checks in the Debian 13 container (needs Docker)
make clean
```

Part B (inside the build container; the first call builds the image):

```sh
git submodule update --init --recursive --depth 1   # once, after cloning
./bsp/dock make -C bsp          # build everything; secure boot is on (TBB=1)
./bsp/dock make -C bsp run      # boot to a shell (login: root); OP-TEE log in bsp/out/bin/secure.log
./bsp/dock make -C bsp debug    # same, paused for GDB on :1234
./bsp/dock make -C bsp test     # B1, B3, B4 and B5: boot, platform service, key vault, secure boot
./bsp/dock make -C bsp checkpatch  # style check of our patches
./bsp/dock make -C bsp keyvault-unit  # SHA-256 and DER encoders, on the host
./bsp/dock make -C bsp clean
```

The first build makes, once and under `bsp/out/` (never committed): the test keys of
secure boot (`bsp/scripts/gen-test-keys.sh`), the device secret and the data disk
(`bsp/scripts/provision-device.sh`). `make test` replaces the content of the data disk.
`TBB=0` builds without secure boot, `OPTEE_DEBUG=1` builds OP-TEE without optimization
for GDB.

Test options (the release gate is `REPEAT=10 BOOTS=10`):
`REPEAT=n` runs the whole set n times, `BOOTS=n` is the number of boots of the
persistence check, `POWER_CUTS=n` the number of power cuts while provisioning.
One script: `make -C bsp test TEST_SCRIPTS=$PWD/bsp/scripts/test_b4.sh`.

Using the key vault, in the shell of the booted system:

```sh
keyvault provision                       # created (or exists)
keyvault pubkey -o pub.pem
keyvault sign -i data -o data.sig        # DER signature; verify on a host with
                                         # openssl dgst -sha256 -verify pub.pem -signature data.sig data
```

The interfaces are in [docs/KEYVAULT_API.md](docs/KEYVAULT_API.md) and
[docs/SIP_SMC_ABI.md](docs/SIP_SMC_ABI.md), what is and is not protected in
[docs/THREAT_MODEL.md](docs/THREAT_MODEL.md).

Single components can be rebuilt with the targets `optee-os`, `u-boot`,
`tf-a`, `buildroot` and `linux`. `JOBS=n` limits parallel jobs (the Linux build
needs about 0.5 GB of RAM per job).

Debugging with GDB (from A1 onward):

```sh
# terminal 1
make debug

# terminal 2
gdb-multiarch build/firmware.elf
(gdb) target remote :1234
(gdb) break _start
(gdb) continue
```

Leave QEMU with `Ctrl-A` then `X` when using `-nographic`.

## Code standards

- Embedded-style C: `volatile` for MMIO, no libc, fixed-width integer types
  (`uint32_t`, ...), register definitions in headers
- Code comments in English
- Small, plain commits prefixed with the milestone, release or area
  (`A6:`, `B3:`, `Docs:`, `CI:`)

## Working with third-party code (Part B)

- **No upstream source is copied into this repository.** TF-A, OP-TEE and Linux
  are tracked as git submodules, or as a patch series (`git format-patch`)
  with a script that clones upstream and applies the patches. This keeps the
  repository small and keeps the original licenses intact. It also matches the
  real BSP workflow: track upstream updates and merge them into the BSP.
- **License headers:** when changing a TF-A or OP-TEE file, keep the original
  header. Add a copyright line only for a significant change.
- **Keys:** secure-boot keys here are **test keys only**, named clearly (for
  example `test-keys/`). Preferably a script generates them, and **no private
  key is ever committed**.

## License

This project is licensed under the [BSD 3-Clause License](LICENSE).

## Documentation

- **Part A:** `docs/NOTES.md` is the learning log. Each milestone records what
  was built, the bugs hit, and how they were debugged, with knowledge and lab
  documents in `docs/`.
- **Part B:** each release ships product documentation: interface documents
  ([Key Vault](docs/KEYVAULT_API.md), [SMC ABI](docs/SIP_SMC_ABI.md)),
  [threat model](docs/THREAT_MODEL.md), [release notes](docs/releases/) and
  [design notes](docs/design/) (Key Vault TA, device binding, secure boot, NV
  counters, PKCS#11 comparison).

Reference material:

- [Arm Architecture Reference Manual for A-profile (Arm ARM)](https://developer.arm.com/documentation/ddi0487/latest)
- [Arm SMC Calling Convention (SMCCC)](https://developer.arm.com/documentation/den0028/latest)
- [Trusted Firmware-A documentation](https://trustedfirmware-a.readthedocs.io/)
- [OP-TEE documentation](https://optee.readthedocs.io/)
- [QEMU `virt` machine documentation](https://www.qemu.org/docs/master/system/arm/virt.html)
