# Contract: SKV SiP SMC ABI v1.0

Provider: TF-A BL31 runtime service. Consumer: Linux `skv-platform` driver (or any
Non-secure EL1 caller). Calling convention: SMCCC fast calls, SMC32, conduit `smc`.

The values below were checked against TF-A (research R-03, `docs/SIP_SMC_ABI.md`, "Sources and verification").

## Functions

| Function ID | Name | Arguments | Returns |
|-------------|------|-----------|---------|
| `0x8200FF01` | `SKV_SIP_UID` | none | `w0..w3` = UUID `a92102cb-3729-4f10-848e-bba7162e3694` (words in `docs/SIP_SMC_ABI.md`) |
| `0x8200FF03` | `SKV_SIP_REVISION` | none | `w0` = major (1), `w1` = minor (0) |
| `0x82000001` | `SKV_SIP_FW_VERSION` | none | `w0` = 0 (`SMC_OK`), `w1` = major, `w2` = minor, `w3` = patch (from `bsp/VERSION`) |
| `0x82000002` | `SKV_SIP_PLATFORM_ID` | none | `w0` = 0, `w1` = `0x51454D55` (`'QEMU'`), `w2` = board revision (1) |

## Errors

| Case | Result |
|------|--------|
| Any other function ID in the SiP range | `w0` = `0xFFFFFFFF` (`SMC_UNK`, SMCCC `NOT_SUPPORTED`) |
| SMC64 variant of the IDs above | `SMC_UNK` |
| Call from Secure world | same results (no secret data is returned) |

Calls never change state and are safe to call any number of times on any CPU.

## Versioning

- `SKV_SIP_REVISION` is the ABI version. New functions → minor bump. Changing or removing a
  function → major bump and a release-notes entry.
- Callers MUST check `major == 1` before using other functions.

## Device tree binding

```dts
firmware {
	skv-platform {
		compatible = "skv,platform-services";
		method = "smc";
	};
};
```

- Added by TF-A BL2 (research R-04). Without the node, the Linux driver does not probe.
- `method` is required; only `"smc"` is valid in v1.0.

## Linux user-space view (driver)

| Path | Content |
|------|---------|
| `/sys/bus/platform/devices/firmware:skv-platform/abi_version` | `1.0\n` |
| `.../firmware_version` | `MAJOR.MINOR.PATCH\n` |
| `.../platform_id` | `QEMU rev 1\n` |
| `/sys/kernel/debug/skv_platform/raw_call` (test only) | write a hex function ID; read back `w0=0x%08x w1=0x%08x w2=0x%08x w3=0x%08x`. Only IDs of the SiP range (OEN 2, fast) are accepted: others, and input that is not a hex 32-bit number, fail the write |

The sysfs device name depends on how the DT node is populated; the exact path is fixed in
`docs/SIP_SMC_ABI.md` once verified on the running system.
