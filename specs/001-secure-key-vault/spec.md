# Feature Specification: Secure Key Vault (Part B)

**Feature Branch**: `001-secure-key-vault`

**Created**: 2026-12-03

**Status**: Draft

**Input**: User description: "part B"

## Overview

Secure Key Vault is a secure platform for an ARMv8 device that gives applications running in
the device's main operating system (Linux) a hardware-backed signing service. Each device
holds one device key that is created and kept inside the protected (Secure) world. Linux
applications, including an attacker with full administrator (root) access, can ask for
signatures but can never read the key. The device only starts firmware signed by the vendor.

This specification covers the whole of Part B, product requirements R1–R6 in the README.
Release B1 (platform bring-up, R1) is already delivered; the remaining releases (B3–B6)
deliver the stories below.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Sign data with the device key (Priority: P1)

An application developer on the device wants to prove that data came from this specific
device. Their application passes data to the Key Vault through a client library or a
command-line tool and gets back a signature. A remote party verifies the signature with the
device's public key using standard, widely available tools. The private key is never
visible to the application or to anyone on the Linux side.

**Why this priority**: this is the product's core value (R2). Without it there is no
product; every other story protects or supports it.

**Independent Test**: on a booted device, provision a key, sign a sample file with the
command-line tool, export the public key, and verify the signature on a separate host with a
standard tool. Then try every available command and confirm none returns private key
material.

**Acceptance Scenarios**:

1. **Given** a device with a provisioned key, **When** an application signs a file,
   **Then** it receives a signature that verifies on a separate host against the device's
   public key.
2. **Given** a device with a provisioned key, **When** the signed data is changed by one
   byte, **Then** verification of the original signature fails.
3. **Given** a device with a provisioned key, **When** a user with root access uses every
   documented command and interface, **Then** none of them returns the private key.
4. **Given** a device with no key yet, **When** an application asks for a signature,
   **Then** it receives a clear "no key provisioned" error and no signature.
5. **Given** a device with no key yet, **When** the provisioning command is run,
   **Then** a key is created inside the Secure world and its public key can be read.

---

### User Story 2 - Key survives reboot and stays bound to the device (Priority: P2)

The device owner expects the device identity to be stable: after a power cycle the device
signs with the same key, so remote parties do not need to re-enroll it. Copying the
device's stored key data to another device must not let that other device sign as the
first one.

**Why this priority**: a key that disappears or can be cloned makes the signing service
worthless as a device identity (R3). It depends on Story 1.

**Independent Test**: provision a key, record its public key, reboot, and confirm the same
public key is reported and new signatures verify against it. Then move the stored key data
to a second device instance and confirm it cannot sign with it.

**Acceptance Scenarios**:

1. **Given** a provisioned device, **When** it reboots, **Then** it reports the same public
   key and its new signatures verify against that key.
2. **Given** a provisioned device, **When** the provisioning command is run again,
   **Then** the existing key is kept and the command reports that a key already exists.
3. **Given** the stored key data of device A copied onto device B, **When** device B is
   asked to sign, **Then** it does not produce signatures that verify against device A's
   public key.
4. **Given** stored key data that has been altered, **When** the device is asked to sign,
   **Then** it reports an integrity error and does not sign.

---

### User Story 3 - Only vendor-signed firmware boots (Priority: P3)

The device vendor wants to be sure that the device only runs firmware they signed, and that
an attacker cannot install an older, vulnerable firmware version even if it was once
signed. A test-key provisioning script lets the vendor (and CI) set up a device with test
keys.

**Why this priority**: secure boot (R5) protects the whole chain the Key Vault depends on.
It can be built and tested independently of the signing service.

**Independent Test**: build a correctly signed image and confirm it boots; build a tampered
image and an older-version image, and confirm each one stops the boot with a clear message.

**Acceptance Scenarios**:

1. **Given** a device provisioned with the vendor's test root key, **When** it starts a
   correctly signed firmware image, **Then** it boots to a Linux shell.
2. **Given** the same device, **When** any firmware stage in the image is modified after
   signing, **Then** the boot stops at that stage and reports an authentication failure.
3. **Given** a device that has booted firmware version N, **When** an image signed with a
   lower version is started, **Then** the boot stops and reports a rollback.
4. **Given** an image signed with a key other than the vendor's, **When** it is started,
   **Then** the boot stops and reports an authentication failure.

---

### User Story 4 - Platform services for Linux through a documented interface (Priority: P4)

A platform integrator writing Linux software wants to query vendor-specific platform
services provided by the firmware, using a documented, versioned interface and a Linux
driver that finds the service automatically from the platform description.

**Why this priority**: R4. It proves the firmware extension path that Story 1 also relies on,
but it delivers less end-user value on its own.

**Independent Test**: on a booted device, run the user-space test that calls each
documented service and compares the results with the interface document; call an undefined
function and confirm the documented "unknown function" error.

**Acceptance Scenarios**:

1. **Given** a booted device, **When** Linux queries the platform service interface version,
   **Then** it receives the version stated in the interface document.
2. **Given** a booted device, **When** Linux queries the firmware version and the platform
   identifier, **Then** each matches the values of the running image and the interface
   document.
3. **Given** a booted device, **When** Linux calls an undefined function, **Then** it
   receives the documented "unknown function" error and the system keeps running.
4. **Given** a platform description without the service, **When** Linux starts,
   **Then** the driver does not load and boot continues normally.

---

### User Story 5 - Reproducible builds and release evidence (Priority: P5)

A maintainer wants every change built and boot-tested automatically, and each release to
ship with its images and test logs so that anyone can rebuild it from a clean checkout and
check the result.

**Why this priority**: R1 and R6. Most of R1 is already delivered by B1; release readiness
completes it once the features above exist.

**Independent Test**: from a clean checkout of a release tag, run the documented build and
test commands and compare the results with the release's published logs.

**Acceptance Scenarios**:

1. **Given** a clean checkout of a release tag, **When** the maintainer runs the documented
   build, **Then** it completes without network access beyond fetching pinned sources and
   the build environment.
2. **Given** any proposed change, **When** it is submitted, **Then** the full build and
   boot test run automatically and the change is blocked if any test fails.
3. **Given** a tagged release, **When** someone opens it, **Then** they find the images,
   boot logs, test logs, and release notes for that release.
4. **Given** the full test suite, **When** it is run 10 times in a row, **Then** it passes
   every time.

---

### Edge Cases

- Signing requested for empty data or very large data: the service signs any size,
  including empty data; only the fixed-size digest crosses into the Secure world, so there
  is no size limit for applications. A malformed request at the Secure-world boundary
  (wrong digest size) is rejected with a documented error.
- Many applications sign at the same time: every request gets a correct signature or a
  documented "busy" error; none receives another request's signature.
- Power loss during key provisioning: after reboot the device has either no key or one
  complete key, never a partial key.
- The Secure-world storage is full or unavailable: provisioning fails with a clear error and
  the device keeps booting.
- The Linux helper that gives the Secure world access to storage is not running: requests
  fail with a clear error instead of hanging.
- An application passes malformed requests (wrong sizes, invalid references): the Secure
  world rejects them and remains stable.
- The anti-rollback counter is already at its maximum: the device keeps booting the current
  version and the limit is documented.

## Requirements *(mandatory)*

### Functional Requirements

**Signing service (R2)**

- **FR-001**: The system MUST let a Linux application request a signature over arbitrary
  data with the device key through a client library.
- **FR-002**: The system MUST provide a command-line tool that provisions the key, signs a
  file, and exports the public key.
- **FR-003**: Signatures MUST use a standard algorithm and encoding that common,
  independent tools can verify with the exported public key.
- **FR-004**: The private key MUST be created inside the Secure world and MUST NOT be
  returned, printed, or logged by any command, interface, or log at any privilege level
  available to Linux.
- **FR-005**: The system MUST return a documented error, and no signature, when no key has
  been provisioned.

**Key lifecycle (R3)**

- **FR-006**: The device key MUST persist across reboots and power cycles.
- **FR-007**: Stored key data MUST be protected so that it cannot be used on another device
  and any modification is detected.
- **FR-008**: Provisioning MUST be idempotent: running it on a device that already has a key
  keeps that key and reports that it exists.
- **FR-009**: Each device MUST hold exactly one device key.
- **FR-009a**: Each device MUST have a device-unique secret, set during provisioning and
  readable only by the Secure world, to which the stored key data is bound.

**Platform services (R4)**

- **FR-010**: Firmware MUST offer vendor platform services to Linux through an interface
  that is documented and versioned before it is implemented.
- **FR-011**: Every undefined service request MUST return the documented "unknown function"
  error without affecting system stability.
- **FR-010a**: The first interface version MUST offer exactly these services: interface
  version, firmware version, and platform identifier. The standard identification query
  (service UID) defined by the calling convention is also answered and is not counted as a
  vendor service.
- **FR-012**: The Linux driver for the platform services MUST load only when the platform
  description declares the service.

**Secure boot (R5)**

- **FR-013**: Each firmware stage MUST be verified against a chain of trust rooted in the
  vendor's root key before it runs.
- **FR-014**: The device MUST refuse to boot an image with a firmware version lower than
  the version it has already accepted.
- **FR-015**: A script MUST generate test keys and provision a device with them; no private
  key MAY be stored in the repository.
- **FR-016**: Boot failures due to authentication or rollback MUST be reported with a
  message that identifies the stage and the reason.

**Build, test, and release (R1, R6)**

- **FR-017**: The full stack MUST build from pinned upstream sources inside a pinned build
  environment, from a clean checkout.
- **FR-018**: Every change MUST be built and boot-tested automatically, and a failing test
  MUST block the change.
- **FR-019**: Each release MUST publish its images, boot logs, test logs, and release notes.

**Documentation (constitution Principles II and VII)**

- **FR-020**: The project MUST publish a threat model that names the attacker (root on
  Linux, physical access to storage), the assets (device key, firmware integrity), and the
  mitigations for each threat.
- **FR-021**: The project MUST publish interface documents for the platform service
  interface, the Key Vault command interface, the client library, and the command-line tool.
- **FR-022**: The project MUST publish a design note comparing the Key Vault with OP-TEE's
  existing PKCS#11 Trusted Application and explaining the choice.

### Key Entities

- **Device key**: the device's private signing key. Created inside the Secure world, one per
  device, never leaves it. Attributes: algorithm, creation time, public half.
- **Public key**: the exportable half of the device key, used by remote parties to verify
  signatures.
- **Signature request**: data (or its digest) sent by a Linux application; result is a
  signature or a documented error.
- **Stored key data**: the persistent, protected form of the device key, bound to the device.
- **Firmware image**: the set of signed firmware stages with their certificates and version.
- **Root of trust key**: the vendor key whose hash the device trusts; test keys only in this
  project.
- **Anti-rollback counter**: the persistent minimum firmware version the device accepts.
- **Platform service**: a vendor function exposed by firmware to Linux, identified by a
  function number and described in the interface document.
- **Release**: a tagged version with images, logs, and release notes.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: 100% of signatures produced by the device verify on a separate host with a
  standard, independent tool.
- **SC-002**: 0 documented commands or interfaces return private key material, confirmed by
  an automated test that exercises every one of them.
- **SC-003**: After 10 consecutive reboots, the device reports the same public key every
  time and every new signature verifies.
- **SC-004**: 100% of tampered, wrongly signed, and rolled-back test images are rejected
  before Linux starts; 100% of correctly signed images boot.
- **SC-005**: A user can provision a device and sign their first file within 5 minutes of
  first boot, following only the published documentation.
- **SC-006**: A single signature request completes in under 1 second on the reference
  platform.
- **SC-007**: The full test suite passes 10 times in a row with no failures.
- **SC-008**: A release rebuilds from a clean checkout of its tag using only the documented
  commands, and its boot test passes.
- **SC-009**: Every requirement R1–R6 maps to at least one automated test or named
  deliverable, with no unmapped requirement at release time.

## Assumptions

- The reference platform is the emulated ARMv8 board described in the README (QEMU `virt`,
  Cortex-A53, Secure world enabled). Real hardware is out of scope.
- Signatures use ECDSA on the NIST P-256 curve with SHA-256, a common choice that standard
  tools verify. The algorithm is fixed per release and named in the interface document.
- Any Linux process allowed by the operating system to reach the Secure-world client
  interface may request signatures. The product protects the key, not who may use it: the
  stated attacker (root) is allowed to request signatures.
- Key generation happens through an explicit provisioning step, not automatically at boot.
  Key rotation, deletion, and backup are out of scope (one key per device, for the device's
  life).
- Device binding relies on a device-unique secret available only to the Secure world. On the
  emulated platform each device instance is given its own secret during provisioning (or at
  build time); it stands in for the hardware-unique key of a real device. The cloning test
  (Story 2, scenario 3) uses two instances with different secrets.
- The first platform service interface version offers platform information only: interface
  version, firmware version, and platform identifier. Other services (for example random
  numbers or Key Vault status) are out of scope for this version.
- The chain of trust covers firmware up to and including the Normal-world bootloader. The
  Linux kernel and root filesystem are not verified in this product version; this is listed
  as a limitation in the threat model.
- Secure storage uses the Secure world's standard file-backed storage through the Linux
  helper. Replay-protected storage, remote attestation, and more than one key per device are
  out of scope.
- Secure-boot keys are test keys generated by a script; production key management is out of
  scope.
- Build environment and CI follow the constitution (pinned Docker image, `bsp/Makefile`).
