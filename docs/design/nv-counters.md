# Design note: anti-rollback counters on QEMU virt

Facts that research R-10 and User Story 3 rely on, checked against
`third_party/trusted-firmware-a` at `b3367b5` (`lts-v2.14.14`), the QEMU of the build
container (10.0.13, Debian) and QEMU's `hw/block/pflash_cfi01.c` at tag v10.0.0
(read from its public source; QEMU is not in this repository). Constitution
Principle I. The design sections are after the facts.

## 1. What the QEMU platform does today

`plat/qemu/common/qemu_trusted_boot.c`: `plat_get_nv_ctr()` stores 0 and returns 0;
`plat_set_nv_ctr()` does nothing and returns **1** (failure). So every counter reads
0, a certificate with counter 0 passes, a certificate with a higher counter would pass
the comparison but the update fails (see section 2), and a counter cannot be raised.

## 2. When TF-A reads and writes a counter

`drivers/auth/auth_mod.c`, `auth_nvctr()` and `auth_img()`:

- The certificate's counter is an ASN.1 integer of the extension with the counter's OID
  (`TRUSTED_FW_NVCOUNTER_OID` `1.3.6.1.4.1.4128.2100.1`, `NON_TRUSTED_FW_NVCOUNTER_OID`
  `...2100.2`, `include/tools_share/tbbr_oid.h`), read big-endian into an unsigned
  integer (`auth_mod.c:375`).
- `plat_get_nv_ctr(cookie, &value)` gives the platform's value; the **cookie is the OID
  string**, so the platform keeps two counters, trusted and non-trusted.
- Certificate value **lower** than the platform's: authentication fails
  (`auth_mod.c:388`, "Invalid NV-counter"), the image is not run. **Equal**: nothing to
  do. **Higher**: `need_nv_ctr_upgrade` is set.
- The upgrade is made only after the certificate's signature was verified
  (`need_nv_ctr_upgrade && sig_auth_done`, line 535), by `plat_set_nv_ctr2()`, which
  calls `plat_set_nv_ctr()`. `plat/common/tbbr/plat_tbbr.c:29` (built for QEMU with
  `TRUSTED_BOARD_BOOT`) lets the **trusted** counter be raised only by a certificate
  signed with the root of trust key (no parent); the non-trusted counter is raised
  unconditionally. A failed set (non-zero) fails the authentication.
- The trusted counter is in the trusted key certificate and in the BL2, BL31 and BL32
  content certificates; the non-trusted counter is in the non-trusted key certificate
  and the BL33 content certificate (`tbbr_cot_common.c`, `tbbr_cot_bl2.c`). BL1
  authenticates what it loads (BL2 chain), BL2 the rest, so both stages read and may
  write counters.
- `cert_create` takes the values from the build variables `TFW_NVCTR_VAL` and
  `NTFW_NVCTR_VAL` (`make_helpers/tbbr/tbbr_tools.mk:44-51`), both defaulting to **0** for
  platforms that do not set them (QEMU does not).

So after an image with counter N boots, the platform's counter is N, and an older
image (counter below N) is refused. The test needs that: boot a version, then a lower
one.

## 3. Flash that can hold the counters

- With `secure=on`, `virt.flash0` is in the secure address space only (see
  [secure-boot.md](secure-boot.md)). QEMU reports two CFI parts of 16 bits in parallel
  (`width = 4`, `device-width = 2`), **sector length 262144 (256 KiB)**, 256 sectors, 64
  MiB (`info qtree`).
- QEMU writes the backing file immediately after each program, erase or buffer flush
  (`pflash_update`, from the source), so a counter written by BL1/BL2 survives QEMU
  being killed.
- Commands QEMU handles (source, by `switch` on the command): read array `0xff`,
  single word program `0x40` (and `0x10`), block erase `0x20` then confirm `0xd0` (erase
  runs on the first cycle), clear status `0x50`, read status `0x70`, read ID `0x90`,
  CFI query `0x98`, buffered write `0xe8`, lock setup `0x60` with `0x01`/`0xd0`. Any
  other command is logged as unimplemented and returns to read-array mode; no error
  is reported to the guest. Erase clears exactly one 256 KiB sector; a write to flash
  does nothing when the backing drive is read-only (error bits in the status register).
- TF-A's NOR driver for this kind of flash is `drivers/cfi/v2m/v2m_flash.c`
  (`include/drivers/cfi/v2m_flash.h`): it uses read array `0xFF`, read status `0x70`,
  clear status `0x50`, word program `0x40`, block erase `0x20` + `0xD0`, and lock/unlock
  `0x60` + `0x01`/`0xD0`, and sends each command twice, one per 16-bit part
  (`NOR_2X16`). These are all in the set QEMU handles, and the doubling matches
  `device-width = 2` in a 32-bit bank. The QEMU platform does not use the driver today
  (`platform.mk` does not build it). **This match is from the sources: running the
  driver against QEMU's flash is the first thing the counter patch must prove.**

## 4. A trap in the current memory map

`plat/qemu/common/qemu_common.c:52-56`: `MAP_FLASH0` and `MAP_FLASH1` are mapped
`MT_MEMORY | MT_RO` in BL1 and BL2. That is cacheable normal memory, read-only:

- a CFI command is a **write**, so it faults on the read-only mapping;
- status reads must come from the device, not the data cache, so cacheable memory
  gives stale answers.

The counter code therefore needs its own mapping for the counter sector:
`MT_DEVICE | MT_RW`, in BL1 and BL2, with the rest of flash0 left read-only. Mapping
the same addresses twice is not an option; the flash must be split into two regions
(everything below the last sector, and the last sector).

## What this changes in the plan

| Plan item | Result |
|-----------|--------|
| R-10: sector at the end of secure flash | The last 256 KiB sector of flash0 (`0x03FC0000`-`0x03FFFFFF`); one sector is the erase unit, so one counter update erases and rewrites all of it |
| Two counters | Needed: the cookie selects trusted or non-trusted |
| `plat_set_nv_ctr` | Must succeed with 0; today it fails |
| T042 patch | Also changes the BL1 and BL2 memory maps (device, read-write, last sector) |
| `TFW_NVCTR_VAL`, `NTFW_NVCTR_VAL` | Set from `bsp/VERSION` (default 0 in TF-A) |
| Update in a power loss | A sector erase and program is not atomic: store the value twice (two copies with a check value) so that one copy is always valid |

# Design

Patch `bsp/patches/tf-a/0003-plat-qemu-keep-the-NV-counters-in-secure-flash.patch`
(`plat/qemu/common/qemu_nv_ctr.c`).

## Storage

The last 256 KiB sector of flash 0 (`0x03FC0000`) is a log of 16-byte entries that is
only appended to:

| Word | Content |
|------|---------|
| 0 | magic `0x4e564354` ("NVCT") |
| 1 | trusted firmware counter |
| 2 | non-trusted firmware counter |
| 3 | commit word: `(magic ^ word1 ^ word2 ^ 0x5cc5a55a) & 0x7fffffff` |

The current values are those of the last entry whose commit word is right. The
commit word is written last and always has its top bit clear, so it is never the
`0xFFFFFFFF` of erased flash: an update cut short by a power loss leaves an entry that
is not valid, and the previous one still counts. Programming only clears bits, so
adding an entry needs no erase. An erased sector reads as both counters at 0, which is
the state of a new device (`scripts/provision-device.sh --counters` returns to it).

Measured on a boot with security version 1: the sector held two entries,
`(1, 0)` and `(1, 1)`, one per counter raised, and the rest erased.

## Rules

- `plat_get_nv_ctr` reads the log; the cookie (the OID of the extension) selects the
  trusted or the non-trusted counter.
- `plat_set_nv_ctr` **in BL2 only** appends an entry. It refuses a value below the
  current one and does nothing for an equal one: **monotonic**. BL1 runs from this
  flash, which cannot be read as code while a program command is active, so BL1 only
  reads; BL2 authenticates the same certificates again and stores the value.
- The trusted counter is raised only by a certificate signed with the root key
  (`plat/common/tbbr/plat_tbbr.c`, upstream).
- The flash sector is mapped device memory, read-write, in BL1 and BL2; the rest of
  flash 0 stays read-only (section 4 of the facts).

## Limits

- **Maximum.** A counter is 32 bits, so the highest security version is 4294967295.
  A certificate with a value above it cannot be made for this platform
  (`cert_create` takes a 32-bit number, and a larger ASN.1 integer is read with its
  top bits lost). Once the counter is at the maximum, only images with that same
  value are accepted and no newer image can be: the platform cannot be rolled forward
  any more. `SECURITY_VERSION` in `bsp/VERSION` is a small number that is raised by
  hand, so this is not reached in practice.
- **Capacity.** 16384 entries. When the log is full the sector is erased and the
  entry is written first; a power loss in that erase loses both counters. At two
  entries per release this is thousands of releases away.
- **Rollback of the whole flash.** The counters are in `flash.bin`. Whoever can write
  that file can put an older copy of the counter sector back, or a whole older flash
  image with older counters. The counters protect against an older firmware being
  installed on a device whose flash they keep, not against a copy of the flash
  (`THREAT_MODEL.md`).
