# Threat model

Scope: the Key Vault signing path as built in release B4 (Part B). Parts that later
releases add (the TA signing key, T4) are marked **planned**
and are not counted as mitigations yet. Facts about OP-TEE come from reading its
source at tag 4.11.0 ([design/keyvault-ta.md](design/keyvault-ta.md)); items marked
*tested* have an automatic check, the others are from the source only.

The reference platform is QEMU. It is a teaching and test platform: no hardware
protects the Secure world from the host that runs the emulator.

## Assets

| Asset | Why it matters |
|-------|----------------|
| Device key (ECDSA P-256 private value) | Whoever has it can sign as the device |
| Signing service | A signature made by the device must come only from the key it was made with |
| Public key | Verifiers trust it; it must not change without notice |
| Firmware integrity (TF-A, OP-TEE, TA binary) | A modified Secure world can read the key |

## Attackers

| Attacker | Capability |
|----------|------------|
| **A. Root on Linux** | Runs any code in the Normal world, reads and writes every file the kernel can reach, including `/lib/optee_armtz` and the storage under `/var/lib/tee`, can stop `tee-supplicant`, can call the TA through `/dev/tee0` |
| **B. Physical access to storage** | Reads and writes the data disk image offline, can restore an older copy |
| **C. Firmware tamperer** | Changes the images that boot (planned: B5) |

Out of scope: attackers who control the Secure world or EL3 at run time, side
channels (timing, power, fault injection; the cryptography is OP-TEE's libtomcrypt
and was not assessed for them), and the host running QEMU.

## Threats and mitigations

| # | Threat | Attacker | Mitigation | Residual risk |
|---|--------|----------|------------|---------------|
| T1 | Read the private key through the TA interface | A | The TA has no command that returns it; unknown commands, wrong parameter types and wrong sizes are rejected. The key object is restricted to sign and verify (`TEE_RestrictObjectUsage1`), so even code inside the TA cannot read the private value back. *Tested*: export sweep over command IDs 0-255 and parameter types (`kv-probe`) | None known for the TA interface |
| T2 | Read the key from TA memory or logs | A | The key is never copied into a TA buffer. The only TA log line is `KV: cmd=<n> len=<n> res=0x<hex>`; *tested*: no other Key Vault line and no long hex string in the secure log | Debug builds print OP-TEE core messages on the secure UART (`secure.log`); none carry key data, but a release build should lower the log level |
| T3 | Use the device as a signing oracle | A | **Not mitigated by design.** Any process that may open `/dev/tee0` can sign any digest (spec assumption: the product protects the key, not who may use it). Device node permissions (group `tee`) limit who reaches the TA | Root, or any member of group `tee`, can obtain signatures for any data |
| T4 | Replace the TA binary with one that exports the key | A | OP-TEE loads a TA only if its signature verifies against the public key built into the OP-TEE image (`TA_PUBLIC_KEY`). The key object is bound to the TA UUID, so a TA with another UUID cannot open it | **The build uses OP-TEE's default TA signing key `keys/default_ta.pem`, which is in the public OP-TEE repository (`mk/config.mk`: `TA_SIGN_KEY ?= keys/default_ta.pem`).** Root can sign a TA with our UUID that reads the private value and install it in `/lib/optee_armtz`. Closing this needs a private `TA_SIGN_KEY` per product, kept out of the repository (planned: B5 key handling) |
| T5 | Read the stored key offline | B | The key is stored in OP-TEE secure storage, encrypted and authenticated with keys derived from the hardware unique key (HUK) and the TA UUID. The HUK comes from a per-device secret (`CFG_SKV_DEVICE_SECRET`, [design/device-binding.md](design/device-binding.md)), so storage copied to another instance is refused. *Tested*: clone test | **The secret is part of the OP-TEE image on the host** (found in `tee.elf` and `tee-pager_v2.bin`). Whoever has the build output and the disk can decrypt the storage. A device with fuses would not have this weakness. An instance built with the same secret reads the storage |
| T6 | Alter the stored key | A, B | Storage is authenticated. A changed object or directory file gives `TEE_ERROR_CORRUPT_OBJECT`, and no signature is made from corrupt data (`KV_ERR_INTEGRITY`, exit 3). *Tested*: tamper test (`test_b4.sh`) | After the first error OP-TEE **deletes the corrupt data**. The device then looks unprovisioned, and `provision` creates a **new** key. A verifier sees the public key change. If the damage is in the directory file, other TAs' objects in the same store are lost too |
| T7 | Restore an older copy of the storage | A, B | None. This build has no anti-rollback counter for secure storage (`core/kernel/nv_counter.c` stubs), so an older consistent copy is accepted | A deleted or replaced key can be brought back. Restoring an old copy before `provision` undoes the new key |
| T8 | Make the device sign with a different key | A, B | A key can be created only if none exists (`PROVISION` does not overwrite). Replacing it needs T4, T6 plus `provision`, or T7 | See T4, T6, T7 |
| T9 | Stop the service | A | Not prevented: root can stop `tee-supplicant`, fill the disk, or delete storage. With the supplicant stopped, requests fail at once with `KV_ERR_TEE` instead of hanging (our Linux patch; *tested*). A TA crash (unexpected storage failure) is reported as `KV_ERR_INTERNAL` | Availability is not a goal |
| T10 | Malformed or oversized requests | A | The TA checks parameter types and sizes before use and copies inputs into its own memory. *Tested*: export sweep and the size cases of `kv-probe` | None known |
| T11 | Concurrent requests corrupt state | A | The TA is single instance and serializes commands. *Tested*: four parallel signatures all verify (T068) | None known |
| T12 | Modified or foreign firmware reads the key | C | Authenticated boot chain: BL1 holds the hash of the root key and checks BL2; BL2 checks BL31, OP-TEE and U-Boot against certificates (`TBB=1`, [design/secure-boot.md](design/secure-boot.md)). *Tested* (`test_b5.sh`): one byte changed in each of BL2, BL31, BL32, BL33, and a FIP signed by another root key, do not boot, and the message names the stage and the image | The root of trust is the content of `flash.bin`: whoever can write that file replaces BL1 and the hash (T13). The test keys are on the build host (T16). Without `TBB=1`, nothing is checked |
| T13 | Replace BL1 or the root key hash | A, B | None on QEMU. BL1 is in secure flash, which Linux cannot reach (`info mtree`); a real device has BL1 in mask ROM | Anyone with write access to `flash.bin` on the host |
| T14 | Boot a changed kernel or root filesystem | C | None: the chain ends at BL33. U-Boot loads `Image` and `rootfs.cpio.gz` from the host directory by semihosting without a check | A changed kernel boots; root there is attacker A of this model. A signed FIT image would close it |
| T15 | Install older, validly signed firmware | C | Anti-rollback counters in secure flash, raised after an image of a higher security version boots ([design/nv-counters.md](design/nv-counters.md)). *Tested*: version N is refused after N+1, with the message `rollback` | The counters are in `flash.bin`: an older copy of the file, or of its last sector, brings the old state back (as T7 for the key storage) |
| T16 | Sign firmware with the test keys | B | None: the keys are files in `bsp/out/test-keys/`, mode 0600, outside the repository | Whoever reads them can sign firmware that boots. A product keeps the root key in an HSM, and its public hash in fuses |

## What a verifier must know

- The public key identifies the device only until T4, T5 or T7 is used against it.
- A changed public key is the visible sign of T6 or of re-provisioning.
- Signatures are ordinary ECDSA P-256 over SHA-256 and verify with `openssl dgst
  -sha256 -verify` (`docs/KEYVAULT_API.md`).

## Status by release

| Release | Covers |
|---------|--------|
| B4, this document | T1-T3, T9-T11 in place; T4-T8 open, with their mitigations named |
| B4 User Story 2 | per-device secret: T5 is mitigated for storage taken to another instance and open for whoever holds the image; T6 is tested |
| B5 | secure boot and counters (T12, T15 in place; T13, T14, T16 open and named); TA signing key handling (T4) |
