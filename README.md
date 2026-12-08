# armv8-secure-fw-lab

[![CI](https://github.com/sinbadincr/armv8-secure-fw-lab/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/sinbadincr/armv8-secure-fw-lab/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/sinbadincr/armv8-secure-fw-lab)](https://github.com/sinbadincr/armv8-secure-fw-lab/releases/latest)
[![License: BSD-3-Clause](https://img.shields.io/badge/license-BSD--3--Clause-blue)](LICENSE)

A Secure Key Vault on ARMv8: a TF-A + OP-TEE + Linux platform that boots only
signed firmware and lets Linux applications sign data with a device key that
never leaves the Secure world. It runs on QEMU `virt` (Cortex-A53,
`secure=on`) and is released as [v0.3.1](docs/releases/v0.3.1.md).

<p align="center">
  <img src="docs/design/diagrams/part-b-architecture.svg" width="860"
       alt="Linux user space and drivers in the Normal world, BL31 at EL3, OP-TEE OS and the Key Vault TA in the Secure world, with the encrypted data disk and the secure flash">
  <br>
  <sub><b>Figure 1.</b> Where each Part B piece runs</sub>
</p>

The other four diagrams are under [Part B](#part-b-secure-key-vault).

<!-- TODO: 60-second demo (asciinema or GIF): keyvault provision, keyvault sign,
     openssl verify OK on the host, then one byte of BL2 changed and the boot
     stopped by BL1. Put it here, under the diagram. -->

## What this demonstrates

- Changes to upstream code the way a BSP team ships them: 9 patches
  ([TF-A 4, OP-TEE 1, Linux 4](bsp/patches/)) made with `git format-patch` on
  pinned tags, clean under `checkpatch.pl`, and applied to worktrees so the
  submodules in `third_party/` stay untouched. They add a SiP SMC service in
  BL31 with a documented [ABI](docs/SIP_SMC_ABI.md), the device tree node that
  describes it, a Linux driver with its DT binding, NV counters in secure flash
  and a per-device hardware unique key.
- A Trusted Application and its client stack: the [Key Vault TA](bsp/keyvault/ta/)
  (ECDSA P-256, no export command), `libkeyvault` with its own SHA-256 and DER
  encoding, and the `keyvault` command, all behind versioned
  [interfaces](docs/KEYVAULT_API.md).
- Verified boot with anti-rollback: TF-A Trusted Board Boot with a generated
  certificate chain, the ROTPK hash in BL1, and a security version that cannot
  go down ([design note](docs/design/secure-boot.md)).
- Key storage bound to the device: OP-TEE secure storage on a persistent disk,
  encrypted with keys derived from a per-device secret, so a copied disk is
  useless on another device ([design note](docs/design/device-binding.md)).
- Tests that attack the system instead of only checking that it boots (table
  below), a [threat model](docs/THREAT_MODEL.md) and a list of what is not
  protected.
- A product process: requirements R1 to R6 each traced to an automated test,
  CI on every change with a required status check, and a release gate of 10
  full runs with 10 boots each that passed 10 of 10 before the tag
  ([release notes](docs/releases/v0.3.1.md)).

## What the tests try to break

| Attack | Result | Test |
|--------|--------|------|
| Change one byte of BL2, BL31, BL32 or BL33 in flash | Boot stops with `<image> authentication failed` | `test_b5.sh` |
| Sign the firmware with another root key | Boot stops | `test_b5.sh` |
| Flash an older image after a newer one has booted | Boot stops on the NV counter | `test_b5.sh` |
| Copy the data disk to a device with another device secret | `keyvault sign` exits 3 (integrity error) | `test_b4.sh` |
| Flip bits in the stored key file | `keyvault sign` exits 3 | `test_b4.sh` |
| Cut the power while the key is being created | The key is either absent or complete, never half written | `test_b4.sh` |
| Call every TA command with every parameter type (at least 1000 calls) | Nothing comes out except the public key and signatures | `test_b4.sh` |
| Call an undefined SiP function ID | `SMC_UNK` | `test_b3.sh` |
| Stop `tee-supplicant` | `keyvault` exits 5 within 10 s instead of hanging | `test_b4.sh` |

Every signature made in the tests is verified on the host with
`openssl dgst -sha256 -verify`.

## Known limitations

The platform runs on QEMU, so some protections a real SoC gives are stand-ins.
The ones that matter most:

- The device secret behind the hardware unique key is built into the OP-TEE
  image on the build host; a real device would read it from fuses.
- TAs are signed with OP-TEE's public default key, so root on Linux could
  install a TA that reads the device key (threat T4).
- Rolling back the key storage or the whole flash image is not detected
  (T7, T15).
- The chain of trust ends at U-Boot (BL33); the kernel and root filesystem are
  not verified.

The full list is in the [threat model](docs/THREAT_MODEL.md) and the
[release notes](docs/releases/v0.3.1.md#known-limitations).

## Part B: Secure Key Vault

A secure platform for an ARMv8 device that gives Linux applications a
hardware-backed signing service. The device key is generated and kept in the
Secure world: an attacker with root on Linux can ask for signatures but cannot
read the key. The device boots only firmware signed by the vendor.

The boot chain is TF-A (BL1, BL2, BL31 at EL3), then OP-TEE (BL32, Secure EL1),
U-Boot (BL33) and Linux (Non-secure EL1). QEMU `virt` (Cortex-A53, `secure=on`)
stands in for the board.

<p align="center">
  <img src="docs/design/diagrams/part-b-sign-flow.svg" width="860"
       alt="Sequence of one keyvault sign call: the CLI sends a SHA-256 digest through the Linux OP-TEE driver and BL31 to OP-TEE OS and the Key Vault TA, OP-TEE loads the stored key, the TA signs, and r and s return the same way to libkeyvault, which encodes them as DER.">
  <br>
  <sub><b>Figure 2.</b> One <code>keyvault sign</code> call, end to end</sub>
</p>

<p align="center">
  <img src="docs/design/diagrams/part-b-rpc.svg" width="860"
       alt="Sequence of one OP-TEE file-system RPC: OP-TEE OS returns from the SMC with an RPC code through BL31 to the Linux OP-TEE driver, the driver wakes tee-supplicant, which reads the encrypted file into shared memory, and the driver resumes OP-TEE through BL31, which then checks and decrypts the data with the HUK.">
  <br>
  <sub><b>Figure 3.</b> How OP-TEE reads its storage through Linux</sub>
</p>

<p align="center">
  <img src="docs/design/diagrams/part-b-key-lifecycle.svg" width="860"
       alt="Four stages of the device key in plain terms: it is created inside the secure side of the CPU and only its public key leaves; apps get signatures but never the key; it is stored encrypted with a secret unique to the chip; a changed or copied key file fails, is reported once and wiped, and a new key must be provisioned.">
  <br>
  <sub><b>Figure 4.</b> Life of the device key</sub>
</p>

<p align="center">
  <img src="docs/design/diagrams/part-b-secure-boot.svg" width="860"
       alt="Flowchart of TF-A Trusted Board Boot in B5: BL1 checks BL2 against the ROTPK hash and the trusted NV counter, BL2 checks BL31, BL32 and BL33 certificates and counters, raises the NV counters, and hands off; any failed check stops the boot.">
  <br>
  <sub><b>Figure 5.</b> Secure boot chain of trust</sub>
</p>

| ID | Requirement |
|----|-------------|
| R1 | The full stack boots from pinned upstream sources, with a reproducible build |
| R2 | A Linux application can sign data with the device key through a client library; the private key never leaves the Secure world |
| R3 | The device key survives a reboot and is bound to the device |
| R4 | Platform firmware offers vendor (SiP) services to Linux through a documented SMC ABI |
| R5 | Only vendor-signed firmware boots; tampered or older images are rejected |
| R6 | Every change is built and boot-tested automatically; releases ship with their images and test logs |

| # | Release | Deliverables | Acceptance criteria | Covers | Status |
|---|---------|--------------|---------------------|--------|--------|
| B1 | Platform bring-up | Unmodified upstream stack, Docker build environment, Buildroot rootfs, boot test | Boots to a shell; `xtest` smoke set passes; boot test script; CI builds the stack | R1 | Done |
| B3 | Platform service API | SiP SMC service in BL31 (patch series), DT-probed Linux driver, SMC ABI document | User-space test passes; an unknown function ID returns `SMC_UNK`; `checkpatch.pl` clean | R4 | Done |
| B4 | Key Vault MVP | Key Vault Trusted Application, client library and CLI, threat model | Data signed in the TEE verifies on the host with `openssl`; no command exports the key; the key survives a reboot; `docs/THREAT_MODEL.md`; design note comparing with OP-TEE's PKCS#11 TA | R2, R3 | Done |
| B5 | Secure boot | Trusted Board Boot with a certificate chain (`cert_create`), ROTPK, anti-rollback NV counters, test-key provisioning script | A valid image boots; a tampered image and a rolled-back image are rejected | R5 | Done |
| B6 | Release readiness | Full test suite in CI with build caching, boot logs as artifacts, tagged release with images | Full suite passes in CI; `make test REPEAT=10` passes; a tagged release builds from a clean checkout | R6 | Done, released as [v0.3.1](docs/releases/v0.3.1.md) |

Out of scope: real hardware (Part C), RPMB-backed storage, remote
attestation, more than one key per device.

Engineering practices:

- Pinned upstream versions (no `master`), tracked as shallow git submodules
  under `third_party/`. Changes to upstream live as patch series in
  `bsp/patches/<component>/` (`git format-patch`), applied by a script.
- Own build system: `bsp/Makefile` builds each component with explicit flags,
  so every flag is visible and explained. The OP-TEE `build` repository
  (`qemu_v8.mk`) was used only as a reference for known-good flags.
- Reproducible build in a Docker image (`bsp/docker/`) with a pinned base
  image and toolchain; CI uses the same image.
- Upstream coding style for code that touches TF-A, OP-TEE and Linux
  (`checkpatch.pl`, SPDX headers).
- Interfaces are contracts: the SMC ABI, the TA command interface, the client
  library API and the CLI were documented before they were implemented, carry
  a version, and define their error behavior.
- Hardware addresses and QEMU behaviors are checked against a primary source
  before they are used, and the source is cited where they are used. The
  project rules are in the [constitution](.specify/memory/constitution.md).
- Releases are tagged with semantic versions and ship images, boot and test
  logs, release notes, and a design note for each significant decision.

| Component | Version | Role |
|-----------|---------|------|
| TF-A | `lts-v2.14.14` | BL1, BL2, BL31 (EL3 runtime, SPD `opteed`) |
| OP-TEE OS / client / test | `4.11.0` | BL32 (Secure EL1), `tee-supplicant` + `libteec`, `xtest` |
| U-Boot | `v2026.10` | BL33, loads Linux |
| Linux | `v6.18.63` (LTS) | Non-secure OS |
| Buildroot | `2026.02.3` (LTS) | Root filesystem (initramfs) |
| Mbed TLS | `3.6.7` (pinned by TF-A as its submodule `contrib/mbed-tls`) | Signature and hash checks of secure boot (B5); TF-A compiles it, nothing is installed |
| Arm GNU Toolchain | `14.3.rel1` (`aarch64-none-linux-gnu`) | Single cross compiler for every component |

## Build and run

Part B needs Docker. Every tool (toolchain, QEMU, Buildroot host dependencies)
lives in the Docker image, so nothing else is installed on the host. Plan for
about 15 GB of free disk space (sources, build output and the image). The
release page also has a prebuilt [flash image, kernel, rootfs and test
logs](https://github.com/sinbadincr/armv8-secure-fw-lab/releases/latest).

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

Single components can be rebuilt with the targets `optee-os`, `u-boot`,
`tf-a`, `buildroot` and `linux`. `JOBS=n` limits parallel jobs (the Linux build
needs about 0.5 GB of RAM per job).

Leave QEMU with `Ctrl-A` then `X` when using `-nographic`.

## Repository layout

```
armv8-secure-fw-lab/
├── README.md
├── LICENSE             # BSD-3-Clause
├── Makefile            # Part A build
├── docs/
│   ├── NOTES.md        # Part A learning log: what was done, bugs, how they were debugged
│   ├── KEYVAULT_API.md, SIP_SMC_ABI.md, THREAT_MODEL.md   # Part B interfaces and threat model
│   ├── design/         # Part B design notes and diagrams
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
└── .github/workflows/  # CI for Part A and Part B, release workflow
```

## Working with third-party code

- No upstream source is copied into this repository. TF-A, OP-TEE and Linux
  are tracked as git submodules, and our changes are a patch series
  (`git format-patch`) that a script applies on top. This keeps the repository
  small and the original licenses intact, and it matches how a BSP tracks
  upstream updates.
- When changing a TF-A or OP-TEE file, the original license header stays. A
  copyright line is added only for a significant change.
- Secure-boot keys here are test keys only. A script generates them under
  `bsp/out/test-keys/`, and no private key is ever committed.

## Code standards

- Embedded-style C: `volatile` for MMIO, no libc, fixed-width integer types
  (`uint32_t`, ...), register definitions in headers
- Code comments in English
- Small, plain commits prefixed with the milestone, release or area
  (`A6:`, `B3:`, `Docs:`, `CI:`)

## Part A: the bare-metal groundwork

Before Part B, I wrote EL3 firmware from scratch to learn what TF-A does: it
starts at CPU reset in EL3, with no TF-A and no external libraries, and each
milestone adds one layer. It is finished and kept as a reference and a
regression suite (`make test`).

| # | Milestone | What it teaches |
|---|-----------|-----------------|
| A1 | `start.S`, linker script, Makefile | Reset entry, stack setup, clearing BSS, jumping to C `main()` |
| A2 | PL011 UART driver (polling) | MMIO with `volatile`, `uart_putc` / `uart_puts`, a minimal `printf` |
| A3 | EL3 vector table and exception handler | Exception model; reading `ESR_EL3`, `ELR_EL3`, `FAR_EL3`; deliberate faults |
| A4 | EL3 → EL1 with `eret` (first Secure EL1, then Non-secure EL1 via `SCR_EL3.NS`), then `smc` back to EL3 | Exception levels, secure/non-secure world switch, SMCCC (function ID in `x0`, args in `x1`–`x3`), returning a result |
| A5 | MMU at Non-secure EL1 with hand-written translation tables | Page tables, Device vs. Normal memory attributes |
| A6 | GICv3 and generic timer (one PPI) | Interrupt routing, periodic timer interrupts |

Design decisions for Part A:

- The final payload runs in Non-secure EL1, like BL31 handing over to
  BL33/Linux in Part B. The EL3 firmware lives in Secure RAM and the payload in
  Non-secure RAM, so the A1 linker script reserves both regions.
- The interrupt controller is GICv3 (`-M virt,secure=on,gic-version=3`),
  using the `ICC_*` system registers, not the GICv2 MMIO CPU interface.
- Every milestone has an automated check: a GDB batch script for A1, and
  UART-output pattern checks for A2–A6 (no word-for-word diffs).
  The first GDB session of each milestone is still done by hand.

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

```sh
make            # build the firmware ELF/binary
make run        # run on QEMU, serial output on the terminal
make debug      # run on QEMU paused, waiting for GDB (-s -S)
make test       # run the checks of all finished milestones (regression check)
make docker-test  # the same checks in the Debian 13 container (needs Docker)
make clean
```

Debugging with GDB:

```sh
# terminal 1
make debug

# terminal 2
gdb-multiarch build/firmware.elf
(gdb) target remote :1234
(gdb) break _start
(gdb) continue
```

`docs/NOTES.md` is the learning log: each milestone records what was built,
the bugs hit and how they were debugged, with knowledge and lab documents in
`docs/`.

## Next: Part C on real hardware

BeagleBone Black (TI AM335x, Cortex-A8, ARMv7-A 32-bit) for U-Boot, a Linux
driver, device tree and Yocto. It is not used for Parts A and B because it is
not ARMv8 and gives no usable TrustZone for custom code.

## Documentation

- Interfaces: [Key Vault](docs/KEYVAULT_API.md), [SMC ABI](docs/SIP_SMC_ABI.md)
- [Threat model](docs/THREAT_MODEL.md)
- [Design notes](docs/design/): Key Vault TA, device binding, secure boot, NV
  counters, PKCS#11 comparison
- [Release notes](docs/releases/) and the release checklist
- Part A learning log: [docs/NOTES.md](docs/NOTES.md)

Reference material:

- [Arm Architecture Reference Manual for A-profile (Arm ARM)](https://developer.arm.com/documentation/ddi0487/latest)
- [Arm SMC Calling Convention (SMCCC)](https://developer.arm.com/documentation/den0028/latest)
- [Trusted Firmware-A documentation](https://trustedfirmware-a.readthedocs.io/)
- [OP-TEE documentation](https://optee.readthedocs.io/)
- [QEMU `virt` machine documentation](https://www.qemu.org/docs/master/system/arm/virt.html)

## License

This project is licensed under the [BSD 3-Clause License](LICENSE).
