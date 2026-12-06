# Design note: device binding and persistent storage

Why the Key Vault's stored key belongs to one device, how that is built, and what it
does not protect against. The first part ("Facts") is what research R-08 and User
Story 2 rely on, checked against the pinned sources (constitution Principle I):
`third_party/optee_os` 4.11.0 (`f54190f22611`), `third_party/optee_client` 4.11.0
(`da81fb7b3078`), Linux 6.18.63 with `bsp/configs/linux.config`. The second part
("Design") describes what was built.

# Facts

## 1. Where the storage key comes from

Secure storage files are encrypted and authenticated with keys that end in the
hardware unique key (HUK).

- `tee_fs_init_key_manager` derives the storage key `tee_fs_ssk` at start-up with
  `huk_subkey_derive(HUK_SUBKEY_SSK, ...)` (`core/tee/tee_fs_key_manager.c:138`).
- `__huk_subkey_derive` is HMAC-SHA-256 keyed with the HUK
  (`core/kernel/huk_subkey.c:61`). With `CFG_CORE_HUK_SUBKEY_COMPAT=y` (the
  default, `mk/config.mk:853`) and `CFG_CORE_HUK_SUBKEY_COMPAT_USE_OTP_DIE_ID=n`
  (default, line 857), the other inputs for the storage key are the fixed bytes
  `BEEF` repeated and the string `ONLY_FOR_tee_fs_ssk` (`huk_subkey.c:19`, `:37`).
  **The HUK is the only secret input**, so two instances with different HUKs cannot
  read each other's storage.
- Each TA's files use a further key made per file from `tee_fs_ssk` and the TA UUID
  (`tee_fs_generate_fek`, `tee_fs_key_manager.c:158`).

## 2. Where the HUK comes from on `vexpress-qemu_armv8a`

`tee_otp_get_hw_unique_key` is a weak function. The default, compiled only when
`CFG_INSECURE=y`, fills the key with zeros (`core/kernel/otp_stubs.c:18`). Its own
comment says it "cannot be used in a secure environment".

- Our build has `CFG_INSECURE=y` (`bsp/out/optee_os/conf.mk`; the option defaults
  to `y`, `mk/config.mk:1076`) and `CFG_HW_UNIQUE_KEY_LENGTH=16`.
- No file under `core/arch/arm/plat-vexpress/` defines the function, so the zero
  stub is what runs. A search of `core/` finds overrides only in drivers for other
  hardware (`stm32mp15_huk.c`, `zynqmp_huk.c`, `imx_ocotp.c`, `sunxi_sid.c`,
  `nvmem_huk.c`, `widevine_huk.c`).

So today every instance has the same, publicly known HUK. A patch for this platform
(T031) overrides the function; the override must be in the platform code, as the stub's
comment says.

## 3. Where tee-supplicant keeps secure storage

- The directory is set at build time: `CFG_TEE_FS_PARENT_PATH`
  (`optee_client/config.mk:26`, default `/var/lib/tee`;
  `tee-supplicant/CMakeLists.txt:17`, default
  `${CMAKE_INSTALL_LOCALSTATEDIR}/lib/tee`).
- Our Buildroot package sets it to `/var/lib/tee` explicitly
  (`bsp/br-ext/package/optee-client-lab/optee-client-lab.mk`).
- The supplicant runs as user `teesuppl`, not root (same file, user table). A disk
  mounted on `/var/lib/tee` has a root-owned top directory, so **T030 must give
  `teesuppl` write access** to the mount point after mounting.

## 4. The disk in Linux (observed)

A 64 MiB ext4 image made with `mke2fs -t ext4` was attached to the QEMU command line
of `bsp/Makefile` with `-drive if=none,file=<img>,format=raw,id=data -device
virtio-blk-device,drive=data`, and the unmodified B4 root filesystem booted:

- the kernel log shows `virtio_blk virtio0: [vda] 131072 512-byte logical blocks`;
- `/proc/partitions` lists `vda` (major 254) and `mtdblock0` (the flash);
- `/dev/vda` exists, mode `0600`, owner root;
- `mount /dev/vda /mnt` works and shows `lost+found` (`EXT4-fs (vda): mounted
  filesystem ... r/w`).

`CONFIG_VIRTIO_BLK=y`, `CONFIG_VIRTIO_MMIO=y` and `CONFIG_EXT4_FS=y` are already set
in the merged kernel configuration (arm64 defconfig), so `configs/linux.config` needs
no new options and T029 does not change it. With `-nic none` the disk is the only
virtio device, so it is `vda`; the name depends on that, and the init script should
fail with a clear message if `/dev/vda` is missing (T030).

## What this changes in the plan

| Plan item | Result of the check |
|-----------|---------------------|
| R-08 default HUK is the zero stub | Confirmed |
| HUK is the root of the storage key | Confirmed: the only secret input |
| tee-supplicant path | Confirmed: `/var/lib/tee` |
| `/dev/vda` on QEMU virt | Confirmed by booting |
| Kernel options for the disk | Already present: no change to `linux.config` in T029 |
| New: supplicant cannot write a root-owned mount | T030 sets the owner of the mount point |

# Design

## The device secret stands in for fuses

A real device derives its hardware unique key (HUK) from fuses or a secure element.
QEMU has none, and the default (all zeros) gives every instance the same key. So each
instance gets a **device secret**: 16 random bytes made by
`bsp/scripts/provision-device.sh` into `bsp/out/provision/device-secret` (mode 0600,
in the ignored `out/` directory, never committed).

- `bsp/Makefile` reads the file and gives OP-TEE its 32 hex digits as
  `CFG_SKV_DEVICE_SECRET`.
- The OP-TEE patch `bsp/patches/optee_os/0001-*` implements
  `tee_otp_get_hw_unique_key` for `vexpress-qemu_armv8a` from that value. The build
  fails when the value is missing, and a `static_assert` checks its length.
- OP-TEE derives the secure storage key from the HUK (section 1), so storage written
  by an instance cannot be read by an instance with another secret.
- `data.img` (`make data-img`, or `provision-device.sh`) is the disk that holds the
  storage. `S30optee` mounts it on `/var/lib/tee` before it starts `tee-supplicant`,
  and unmounts it when the supplicant stops.

The script never replaces an existing secret or disk without `--force`: a new secret
makes the old disk unreadable, and a new disk loses the device key.

## What `make test` checks (`bsp/scripts/test_b4.sh`)

| Check | Result |
|-------|--------|
| Reboot | the public key is the same after every boot (`BOOTS`, default 2) |
| Clone | the disk copied to a second OP-TEE with another secret (`make bin-clone`): `keyvault sign` exits 3, the next one exits 2 |
| Tamper | the key object file altered on the disk: exit 3, then 2, then `provision` makes a new key with another public key |

On the clone, the error does not come from a TA command. OP-TEE reads its TA
database from storage before it starts any TA, that read fails, and **opening the
session** fails with `TEE_ERROR_CORRUPT_OBJECT`. `libkeyvault` reports it as an
integrity error ([keyvault-ta.md](keyvault-ta.md), "Where the integrity error
appears").

## Limitations

1. **The secret is in the OP-TEE image on the host.** Measured: the 32 hex digits are
   in `bsp/out/optee_os/core/tee.elf`, in `tee-pager_v2.bin` (the image QEMU loads)
   and in `conf.mk`; they are not in `data.img` or the root filesystem. Anyone who
   can read the build output can derive the storage key of that instance and read its
   `data.img`. A real device keeps the secret in fuses, where it cannot be read after
   manufacture.
2. **The secret is on the `make` command line** while OP-TEE builds, so other users of
   the build machine can see it in the process list.
3. **No rollback protection.** An older copy of `data.img` from the same instance
   decrypts and is accepted (`THREAT_MODEL.md`, T7).
4. **Cloning needs the secret, not the disk.** A clone with the same secret reads the
   storage: the binding is to the secret, not to hardware.
5. **Tamper test scope.** `test_b4.sh` alters the key object file only. Altering
   `dirf.db` or the TA database files has the same first-error behaviour (any
   `CORRUPT_OBJECT`) but also removes other TAs' data (keyvault-ta.md).

## Alternatives not taken

- **Secret in a secure-only flash sector** read at boot: closer to fuses, more patch
  code; a candidate for a later release (research R-08).
- **RPMB:** out of scope.
