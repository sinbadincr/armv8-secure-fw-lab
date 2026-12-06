# Design note: device binding and persistent storage

Facts that research R-08 and User Story 2 rely on, checked against the pinned
sources (constitution Principle I): `third_party/optee_os` 4.11.0 (`f54190f22611`),
`third_party/optee_client` 4.11.0 (`da81fb7b3078`), Linux 6.18.63 with
`bsp/configs/linux.config`. The design sections (HUK stand-in and its limits) are
added by task T034 after the implementation.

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
