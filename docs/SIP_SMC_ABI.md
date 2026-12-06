# SKV SiP SMC ABI

The vendor service that BL31 offers to Linux. **The interface itself (functions,
results, device tree node, sysfs files) is added to this document by task T048**, from
[the contract](../specs/001-secure-key-vault/contracts/sip-smc-abi.md), once the values
below are used by working code. This version holds the facts that the contract relies
on, checked before any code was written (constitution Principles I and II).

## Sources and verification

Checked against `third_party/trusted-firmware-a` at `b3367b5` (`lts-v2.14.14`). The Arm
SMC Calling Convention (DEN0028) itself was not downloaded: TF-A declares support for
**SMCCC 1.5** (`SMCCC_MAJOR_VERSION` 1, `SMCCC_MINOR_VERSION` 5, `include/lib/smccc.h:22`)
and implements the convention, so the values below are those of TF-A's headers and of
the services TF-A itself ships.

### Function ID layout

`include/lib/smccc.h:28-50`:

| Bits | Field | Value for this service |
|------|-------|------------------------|
| 31 | call type: fast = 1 (`SMC_TYPE_FAST`, line 110), yield = 0 | 1 |
| 30 | calling convention: SMC64 = 1, SMC32 = 0 (`SMC_64`, `SMC_32`, lines 107-108) | 0 (SMC32) |
| 29:24 | owning entity number (OEN) | 2 |
| 23:17 | reserved, zero | 0 |
| 16 | SVE hint | 0 |
| 15:0 | function number | see the contract |

`OEN_SIP_START` and `OEN_SIP_END` are both 2 (`smccc.h:88-89`), so a fast SMC32 call to
the SiP range has an ID of the form `0x82nnnnnn`; `0x8200FF01` and `0x8200FF03` follow.
Results come back in `x0..x3`; an SMC32 call returns 32-bit values in `w0..w3`.

### Standard queries

Function numbers `0xFF00` (call count), `0xFF01` (UID) and `0xFF03` (revision) are the
ones TF-A uses for its own services, for the standard range in
`include/services/std_svc.h:12-15` (`0x8400ff00`, `0x8400ff01`, `0x8400ff03`, OEN 4) and for
the SiP range of Arm platforms in `include/plat/arm/common/arm_sip_svc.h:14-17`
(`0x8200ff00`, `0x8200ff01`, `0x8200ff03`, OEN 2). So our UID and revision IDs
`0x8200FF01` and `0x8200FF03` are the same numbers in the same range. The call count
(`0xFF00`) is not offered by this service in v1.0.

A UUID is returned as four 32-bit words in `w0..w3`, byte 0 of the UUID in the low-order
bits of `w0` (`smc_uuid_word` and `SMC_UUID_RET`, `smccc.h:205-232`), and
`DEFINE_SVC_UUID2` (`smccc.h:189`) builds the `uuid_t` from the canonical fields; it
rejects a first field equal to `SMC_UNK`.

### Errors

`SMC_UNK` is `-1` (`smccc.h:114`) and `SMC_ARCH_CALL_NOT_SUPPORTED` is `-1` as well
(line 121): both are `0xFFFFFFFF` in `w0`, the SMCCC "NOT_SUPPORTED" result. Every TF-A
service ends its handler with `SMC_RET1(handle, SMC_UNK)` for an ID it does not know
(for example `services/cpu/cpu_svc.c:65`, `services/std_svc/std_svc_setup.c:255`). A
function ID whose OEN has no registered service is answered with `SMC_UNK` by BL31's
dispatcher before any handler runs (`bl31/aarch64/runtime_exceptions.S:497`).

### Registering a service

`include/common/runtime_svc.h:73`:

```c
DECLARE_RT_SVC(_name, _start, _end, _type, _setup, _smch)
```

with the handler type `rt_svc_handle_t` (line 53): `uintptr_t (*)(uint32_t smc_fid,
u_register_t x1, x2, x3, x4, void *cookie, void *handle, u_register_t flags)`. The
descriptor goes into the `.rt_svc_descs` section; the source file must be in
`BL31_SOURCES` (`plat/qemu/qemu/platform.mk`).

A handler receives the **whole** function ID, including the SMC64 bit. The OEN range
alone does not tell SMC32 from SMC64, so the handler must compare the full ID: any ID
that is not one of ours, including the SMC64 form of one of ours, returns `SMC_UNK`
(this is what the contract requires).

### No existing SiP service for this platform

`plat/qemu/qemu_sbsa/sbsa_sip_svc.c:128` registers a SiP service with the same OEN, but
only `plat/qemu/qemu_sbsa/platform.mk:58` builds it, for the `qemu_sbsa` platform. Our
platform is `PLAT=qemu` (`plat/qemu/qemu/platform.mk`), which has no
`DECLARE_RT_SVC`; its BL31 answers a SiP call with `SMC_UNK` today. There is no conflict.
The `qemu_sbsa` handler is a model: a `switch` on the ID, `SMC_RET*` macros, and a
`default` that returns `SMC_UNK`.

## What this changes in the plan

| Plan item | Result |
|-----------|--------|
| R-03 values (OEN 2, fast bit 31, SMC32 bit 30 = 0, UID 0xFF01, revision 0xFF03, NOT_SUPPORTED -1) | Confirmed against TF-A's headers and services; DEN0028 not read directly |
| IDs of the contract | `0x8200FF01`, `0x8200FF03`, `0x82000001`, `0x82000002` are well formed (fast, SMC32, OEN 2) |
| T050 handler | Compare the full 32-bit ID, so the SMC64 forms fall to `SMC_UNK` |
| Conflict with another SiP service | None for `PLAT=qemu` |
