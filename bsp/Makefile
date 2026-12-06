# SPDX-License-Identifier: BSD-3-Clause
# Part B: build and run the secure stack on QEMU virt.
#
#   TF-A BL1 -> BL2 -> BL31 (EL3) -> OP-TEE (BL32, S-EL1) -> U-Boot (BL33) -> Linux
#
# Run inside the build container:   ./bsp/dock make -C bsp [target]
#
# Every component is built out of tree into out/, so third_party/ (the pinned
# upstream submodules) stays clean. TF-A, OP-TEE OS and Linux are built from
# patched git worktrees in out/src/ (see patches/README.md). Flags follow the
# OP-TEE reference build (OP-TEE/build qemu_v8.mk, tag 4.11.0); each one is
# explained where it is set.

ifndef BSP_CONTAINER
$(error Run this inside the build container: ./bsp/dock make -C bsp $(MAKECMDGOALS))
endif

ROOT   := $(abspath $(CURDIR)/..)
TP     := $(ROOT)/third_party
OUT    := $(CURDIR)/out
BIN    := $(OUT)/bin
SRC    := $(OUT)/src
JOBS   ?= $(shell nproc)
ifeq ($(JOBS),)
JOBS   := $(shell nproc)
endif
DEBUG  ?= 1
# OP-TEE is built with optimization by default, apart from DEBUG above:
# DEBUG=1 would make OP-TEE use -O0, and a signature then takes 1.2 s or more on
# QEMU, over the 1 s of spec SC-006 (docs/design/keyvault-ta.md, "Signing time").
# Use OPTEE_DEBUG=1 to debug OP-TEE with gdb.
OPTEE_DEBUG ?= 0
SMP    ?= 2

# One toolchain for everything (installed in the container, see docker/Dockerfile).
CROSS_COMPILE := aarch64-none-linux-gnu-

# Version strings must not depend on how the sources were checked out.
# Upstream builds call "git describe", which needs tags; CI fetches submodules
# by commit (depth 1, no tags), so the same source gave "4.11.0" locally but
# "f54190f" in CI. Instead use the version each project declares in its own
# makefiles plus the pinned submodule commit, which is the same everywhere.
src_rev = $(shell git -C $(TP)/$(1) rev-parse --short=12 HEAD)
mk_var  = $(shell sed -n 's/^$(2)[[:space:]]*[:?]*=[[:space:]]*//p' $(TP)/$(1))

# Product version and security version (anti-rollback counter), from VERSION.
version_var = $(shell sed -n 's/^$(1)=//p' $(CURDIR)/VERSION)
PRODUCT_VERSION      := $(call version_var,PRODUCT_VERSION)
SKV_SECURITY_VERSION := $(call version_var,SECURITY_VERSION)
version_words        := $(subst ., ,$(PRODUCT_VERSION))
SKV_VER_MAJOR        := $(word 1,$(version_words))
SKV_VER_MINOR        := $(word 2,$(version_words))
SKV_VER_PATCH        := $(word 3,$(version_words))
ifneq ($(words $(version_words) $(SKV_SECURITY_VERSION)),4)
$(error VERSION must set PRODUCT_VERSION=MAJOR.MINOR.PATCH and SECURITY_VERSION=n)
endif

.PHONY: all optee-os optee-os-clone u-boot tf-a buildroot linux bin bin-clone run debug test data-img checkpatch keyvault-unit clean
all: bin

################################################################################
# Patched upstream sources
################################################################################
# scripts/apply-patches.sh keeps out/src/<component> equal to the pinned
# submodule commit plus patches/<component>/*.patch. It does nothing when
# neither changed, so these targets can run on every build.
TFA_SRC   := $(SRC)/tf-a
OPTEE_SRC := $(SRC)/optee_os
LINUX_SRC := $(SRC)/linux

.PHONY: patch-tf-a patch-optee-os patch-linux
patch-tf-a:
	./scripts/apply-patches.sh tf-a

patch-optee-os:
	./scripts/apply-patches.sh optee_os

patch-linux:
	./scripts/apply-patches.sh linux

################################################################################
# OP-TEE OS (BL32): the Secure EL1 trusted OS
################################################################################
# PLATFORM=vexpress-qemu_armv8a: QEMU virt is described in OP-TEE's plat-vexpress.
# CFG_ARM64_core=y:   the core runs in AArch64 S-EL1.
# CFG_USER_TA_TARGETS=ta_arm64: only build the 64-bit TA dev kit (no AArch32 compiler).
# CFG_ARM_GICV3=y:    QEMU runs with gic-version=3 (same as Part A).
# DEBUG/LOG_LEVEL:    optimized build (OPTEE_DEBUG=1 for -O0) with info logs on the secure UART.
OPTEE_OUT := $(OUT)/optee_os
OPTEE_COMMON := -C $(OPTEE_SRC) \
	PLATFORM=vexpress-qemu_armv8a \
	CFG_ARM64_core=y CFG_USER_TA_TARGETS=ta_arm64 CFG_ARM_GICV3=y \
	CROSS_COMPILE=$(CROSS_COMPILE) CROSS_COMPILE_core=$(CROSS_COMPILE) \
	CROSS_COMPILE_ta_arm64=$(CROSS_COMPILE) \
	DEBUG=$(OPTEE_DEBUG) CFG_TEE_CORE_LOG_LEVEL=3 \
	TEE_IMPL_VERSION=$(call mk_var,optee_os/mk/config.mk,CFG_OPTEE_REVISION_MAJOR).$(call mk_var,optee_os/mk/config.mk,CFG_OPTEE_REVISION_MINOR)-g$(call src_rev,optee_os)

# The device secret (patches/optee_os/0001-*) is the hardware unique key from
# which secure storage is encrypted: 16 random bytes in a file that is never
# committed (out/ is ignored). It is given to OP-TEE as 32 hex digits, read
# when the recipe runs (scripts/provision-device.sh makes the file). With another secret, the data disk of the old device is
# unreadable (data-model.md "Device secret").
PROVISION   := $(OUT)/provision
SKV_SECRET  := $(PROVISION)/device-secret
skv_hex      = $$(od -An -tx1 -v $(1) | tr -d ' \n')
OPTEE_FLAGS := $(OPTEE_COMMON) O=$(OPTEE_OUT) CFG_SKV_DEVICE_SECRET=$(call skv_hex,$(SKV_SECRET))

$(SKV_SECRET):
	./scripts/provision-device.sh --secret-only --out $(OUT)

# Mbed TLS for secure boot: the version TF-A pins as its own submodule
# (contrib/mbed-tls, 3.6.7; docs/design/secure-boot.md). TF-A compiles it from
# this path. The pinned checkout is used, not the patched worktree in out/src,
# which has no nested submodules. A clone needs
# "git submodule update --init --recursive third_party/trusted-firmware-a".
MBEDTLS_DIR := $(TP)/trusted-firmware-a/contrib/mbed-tls
MBEDTLS_HDR := $(MBEDTLS_DIR)/include/mbedtls/build_info.h

.PHONY: mbedtls-check
mbedtls-check:
	@test -f $(MBEDTLS_HDR) || { echo "Mbed TLS is missing in $(MBEDTLS_DIR)"; echo "run: git submodule update --init --recursive third_party/trusted-firmware-a"; exit 1; }
	@grep 'define MBEDTLS_VERSION_STRING ' $(MBEDTLS_HDR)

# TA dev kit: headers, libs and signing script that TAs (optee_test, B4) build against.
TA_DEV_KIT := $(OPTEE_OUT)/export-ta_arm64

optee-os: patch-optee-os $(SKV_SECRET)
	$(MAKE) $(OPTEE_FLAGS) -j$(JOBS)

# A second OP-TEE, same sources and another secret, for the clone test: storage
# written by the first one must not be readable by it (bin-clone, below).
OPTEE_CLONE_OUT    := $(OUT)/optee_os-clone
SKV_SECRET_CLONE   := $(PROVISION)/device-secret.clone

$(SKV_SECRET_CLONE): $(SKV_SECRET)
	head -c 16 /dev/urandom >$@
	chmod 0600 $@
	@if cmp -s $@ $(SKV_SECRET); then echo "clone secret equals the device secret, run again"; exit 1; fi

optee-os-clone: patch-optee-os $(SKV_SECRET_CLONE)
	$(MAKE) $(OPTEE_COMMON) O=$(OPTEE_CLONE_OUT) CFG_SKV_DEVICE_SECRET=$(call skv_hex,$(SKV_SECRET_CLONE)) -j$(JOBS)

################################################################################
# U-Boot (BL33): the Non-secure bootloader that loads Linux
################################################################################
UBOOT_OUT   := $(OUT)/u-boot
# LOCALVERSION= (set but empty) + LOCALVERSION_AUTO off (u-boot.config):
# the version is exactly the one in U-Boot's Makefile, with no git suffix.
UBOOT_FLAGS := -C $(TP)/u-boot O=$(UBOOT_OUT) CROSS_COMPILE=$(CROSS_COMPILE) LOCALVERSION=

# qemu_arm64_defconfig + our fragment (configs/u-boot.config), merged with the
# kernel-style merge_config.sh, which warns when a requested value is dropped.
$(UBOOT_OUT)/.config: configs/u-boot.config
	mkdir -p $(UBOOT_OUT)
	cd $(TP)/u-boot && ARCH=arm CROSS_COMPILE=$(CROSS_COMPILE) \
		scripts/kconfig/merge_config.sh -O $(UBOOT_OUT) \
		configs/qemu_arm64_defconfig $(CURDIR)/configs/u-boot.config

u-boot: $(UBOOT_OUT)/.config
	$(MAKE) $(UBOOT_FLAGS) -j$(JOBS)

################################################################################
# TF-A: BL1 (ROM), BL2 (loader), BL31 (EL3 runtime firmware)
################################################################################
# PLAT=qemu:          QEMU virt port (plat/qemu/qemu).
# SPD=opteed:         the Secure Payload Dispatcher in BL31 that switches between
#                     Linux and OP-TEE on SMC (the industrial version of A4's dispatcher).
# BL32*:              OP-TEE "v2" images: header + pager + pageable parts.
# BL32_RAM_LOCATION=tdram: OP-TEE runs from secure DRAM 0x0e100000 (SEC_DRAM_BASE).
# BL33:               U-Boot, loaded at NS_IMAGE_OFFSET = 0x60000000.
# QEMU_USE_GIC_DRIVER=QEMU_GICV3: matches gic-version=3.
# BUILD_STRING:      shown after the version ("v2.14.14(debug):<commit>").
# SKV_VER_*:         the product version of bsp/VERSION, which the SiP platform service
#                     (patches/tf-a/0001) returns to Linux.
# "all fip": also build the FIP container (used for Trusted Board Boot in B5).
#
# TBB=1 (default): Trusted Board Boot (secure boot, B5). Every image in the FIP gets a
# certificate and BL1/BL2 check the chain before they run an image. It is built
# in its own directory (out/tf-a-tbb) so that both kinds of build can exist.
# TRUSTED_BOARD_BOOT=1:   BL1 and BL2 authenticate what they load (Mbed TLS).
# GENERATE_COT=1:         "fip" also runs cert_create to make the certificates.
# Keys:                   cert_create makes a key that is not given (default
#                         CREATE_KEYS=1); with all of ours given below, the only one
#                         it makes is the SCP firmware key, for an SCP image QEMU
#                         does not have. The given keys must exist first: the
#                         rule below makes them with scripts/gen-test-keys.sh.
# MBEDTLS_DIR:            the Mbed TLS that TF-A pins (see above).
# ROT_KEY, *_KEY:         root of trust, trusted and non-trusted world keys, and
#                         the content keys of BL31, BL32 and BL33. The hash of
#                         the ROT public key is compiled into BL1 and BL2.
# TFW_NVCTR_VAL, NTFW_NVCTR_VAL: the security version (bsp/VERSION) written
#                         into the certificates; the platform refuses lower ones.
# Secure boot is the default; TBB=0 builds without it (what B1-B4 were before B5).
TBB       ?= 1
TEST_KEYS := $(OUT)/test-keys
TFA_BUILD := $(OUT)/tf-a$(if $(filter 1,$(TBB)),-tbb)
TFA_OUT   := $(TFA_BUILD)/qemu/$(if $(filter 1,$(DEBUG)),debug,release)
TFA_FLAGS := -C $(TFA_SRC) BUILD_BASE=$(TFA_BUILD) \
	CROSS_COMPILE=$(CROSS_COMPILE) PLAT=qemu DEBUG=$(DEBUG) LOG_LEVEL=40 \
	SPD=opteed \
	BL32=$(OPTEE_OUT)/core/tee-header_v2.bin \
	BL32_EXTRA1=$(OPTEE_OUT)/core/tee-pager_v2.bin \
	BL32_EXTRA2=$(OPTEE_OUT)/core/tee-pageable_v2.bin \
	BL32_RAM_LOCATION=tdram \
	BL33=$(UBOOT_OUT)/u-boot.bin \
	QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
	BUILD_STRING=$(call src_rev,trusted-firmware-a) \
	SKV_VER_MAJOR=$(SKV_VER_MAJOR) SKV_VER_MINOR=$(SKV_VER_MINOR) \
	SKV_VER_PATCH=$(SKV_VER_PATCH)
ifeq ($(TBB),1)
TFA_FLAGS += TRUSTED_BOARD_BOOT=1 GENERATE_COT=1 \
	MBEDTLS_DIR=$(MBEDTLS_DIR) \
	ROT_KEY=$(TEST_KEYS)/rot_key.pem \
	TRUSTED_WORLD_KEY=$(TEST_KEYS)/trusted_world_key.pem \
	NON_TRUSTED_WORLD_KEY=$(TEST_KEYS)/non_trusted_world_key.pem \
	BL31_KEY=$(TEST_KEYS)/bl31_key.pem \
	BL32_KEY=$(TEST_KEYS)/bl32_key.pem \
	BL33_KEY=$(TEST_KEYS)/bl33_key.pem \
	TFW_NVCTR_VAL=$(SKV_SECURITY_VERSION) NTFW_NVCTR_VAL=$(SKV_SECURITY_VERSION)
endif

# The test keys, made once (scripts/gen-test-keys.sh never replaces them).
$(TEST_KEYS)/rot_key.pem:
	./scripts/gen-test-keys.sh --out $(TEST_KEYS)

tf-a: optee-os u-boot patch-tf-a $(if $(filter 1,$(TBB)),$(TEST_KEYS)/rot_key.pem mbedtls-check)
	$(MAKE) $(TFA_FLAGS) -j$(JOBS) all fip

################################################################################
# Buildroot: root filesystem (initramfs) with tee-supplicant, libteec, xtest
################################################################################
# br-ext/ is our BR2_EXTERNAL tree: it builds optee_client and optee_test from
# the third_party/ submodules (same version as optee_os), and the TAs against
# the TA dev kit exported by our optee_os build.
# BR2_DL_DIR: keep downloaded tarballs in out/ (cached in CI).
BR_OUT  := $(OUT)/buildroot
BR_ENV  := BR2_DL_DIR=$(OUT)/dl
BR_MAKE := $(BR_ENV) $(MAKE) -C $(TP)/buildroot O=$(BR_OUT) \
	BR2_EXTERNAL=$(CURDIR)/br-ext LAB_TA_DEV_KIT_DIR=$(TA_DEV_KIT)

$(BR_OUT)/.config: configs/buildroot_defconfig
	$(BR_MAKE) BR2_DEFCONFIG=$(CURDIR)/configs/buildroot_defconfig defconfig

buildroot: $(BR_OUT)/.config optee-os
	# optee_* and keyvault are local (source) packages: forget their stamps so source
	# changes in third_party/ are always picked up.
	rm -rf $(BR_OUT)/build/optee-client-lab-* $(BR_OUT)/build/optee-test-lab-* \
		$(BR_OUT)/build/keyvault-*
	$(BR_MAKE)

################################################################################
# Linux (Non-secure EL1)
################################################################################
# arm64 defconfig + configs/linux.config (OP-TEE driver, GDB scripts).
# Only the Image target is built; no modules are needed in B1.
LINUX_OUT   := $(OUT)/linux
# LOCALVERSION= + LOCALVERSION_AUTO off (linux.config): release is exactly 6.18.63.
LINUX_FLAGS := -C $(LINUX_SRC) O=$(LINUX_OUT) ARCH=arm64 CROSS_COMPILE=$(CROSS_COMPILE) \
	LOCALVERSION=

$(LINUX_OUT)/.config: configs/linux.config | patch-linux
	mkdir -p $(LINUX_OUT)
	cd $(LINUX_SRC) && ARCH=arm64 CROSS_COMPILE=$(CROSS_COMPILE) \
		scripts/kconfig/merge_config.sh -O $(LINUX_OUT) \
		arch/arm64/configs/defconfig $(CURDIR)/configs/linux.config

linux: $(LINUX_OUT)/.config patch-linux
	$(MAKE) $(LINUX_FLAGS) -j$(JOBS) Image

################################################################################
# out/bin: everything QEMU needs, under the names the loaders expect
################################################################################
# Only bl1.bin is in flash (-bios). BL1 and BL2 load the other BL images, and
# U-Boot loads Image and rootfs.cpio.gz, from QEMU's working directory via
# semihosting. That is QEMU-only: a real board would read eMMC/SPI flash.
#
# TBB=1 (secure boot): there are no separate BL images. Everything TF-A loads
# comes from the FIP in secure flash, so bin makes flash.bin (see "flash").
# U-Boot still takes Image and rootfs.cpio.gz from this directory.
bin: tf-a buildroot linux $(if $(filter 1,$(TBB)),flash)
	mkdir -p $(BIN)
ifneq ($(TBB),1)
	ln -sf $(TFA_OUT)/bl1.bin  $(BIN)/bl1.bin
	ln -sf $(TFA_OUT)/bl2.bin  $(BIN)/bl2.bin
	ln -sf $(TFA_OUT)/bl31.bin $(BIN)/bl31.bin
	ln -sf $(OPTEE_OUT)/core/tee-header_v2.bin   $(BIN)/bl32.bin
	ln -sf $(OPTEE_OUT)/core/tee-pager_v2.bin    $(BIN)/bl32_extra1.bin
	ln -sf $(OPTEE_OUT)/core/tee-pageable_v2.bin $(BIN)/bl32_extra2.bin
	ln -sf $(UBOOT_OUT)/u-boot.bin $(BIN)/bl33.bin
endif
	ln -sf $(LINUX_OUT)/arch/arm64/boot/Image $(BIN)/Image
	ln -sf $(BR_OUT)/images/rootfs.cpio.gz $(BIN)/rootfs.cpio.gz

# The secure flash image (QEMU pflash unit 0, 64 MiB, the 0xFF of erased NOR):
#   0x00000000  BL1
#   0x00040000  the FIP (PLAT_QEMU_FIP_BASE: BL2, BL31, BL32, BL33 and certificates)
#   last 256 KiB sector: the anti-rollback counters, erased, which reads as 0
#               (patch tf-a/0003; scripts/provision-device.sh --counters)
# Making it again starts the counters from erased, so the "rollback" state of a
# device is lost: it is a new device. scripts/mkflash.sh puts it together.
FLASH       := $(BIN)/flash.bin

.PHONY: flash
flash: tf-a
	mkdir -p $(BIN)
	./scripts/mkflash.sh $(TFA_OUT)/bl1.bin $(TFA_OUT)/fip.bin $(FLASH)

# Flash images for the secure boot test (scripts/test_b5.sh), in out/b5/. They
# share BL1 with the build above and differ in the FIP, whose certificates carry
# the security version and are signed by a root key:
#   flash.bin          the build as it is (security version N)
#   flash-next.bin     security version N+1, same keys
#   flash-foreign.bin  version N, certificates signed by another root key; BL1
#                      holds the hash of ours, so it must refuse them
# Each variant makes new certificates and a FIP with scripts/mkfip-variant.sh,
# which runs the cert_create and fiptool calls of the TF-A build with another
# security version or root key, so BL1, BL2 and BL31 are not built again.
B5_DIR      := $(OUT)/b5
B5_NEXT     := $(shell expr $(SKV_SECURITY_VERSION) + 1)
FIPTOOL     := $(TFA_OUT)/tools/fiptool/fiptool

.PHONY: b5-images
b5-images: tf-a
	@test '$(TBB)' = 1 || { echo "b5-images needs TBB=1"; exit 1; }
	mkdir -p $(B5_DIR)
	./scripts/mkflash.sh $(TFA_OUT)/bl1.bin $(TFA_OUT)/fip.bin $(B5_DIR)/flash.bin
	$(b5_env) ./scripts/mkfip-variant.sh $(B5_DIR)/next $(B5_NEXT) $(TEST_KEYS)/rot_key.pem
	./scripts/mkflash.sh $(TFA_OUT)/bl1.bin $(B5_DIR)/next/fip.bin $(B5_DIR)/flash-next.bin
	$(b5_env) ./scripts/mkfip-variant.sh $(B5_DIR)/foreign $(SKV_SECURITY_VERSION) $(TEST_KEYS)/foreign_rot_key.pem
	./scripts/mkflash.sh $(TFA_OUT)/bl1.bin $(B5_DIR)/foreign/fip.bin $(B5_DIR)/flash-foreign.bin

b5_env = TFA_OUT=$(TFA_OUT) OPTEE_OUT=$(OPTEE_OUT) UBOOT_OUT=$(UBOOT_OUT) TEST_KEYS=$(TEST_KEYS)

# The second instance of the clone test (test_b4.sh): the same images, except
# OP-TEE, which has another device secret. It has its own directory, and so
# its own data.img, which the test fills with a copy of the first one.
BIN_CLONE := $(OUT)/bin-clone
#
# TBB=1: OP-TEE is in the FIP, and the certificate of BL32 holds its hash, so the
# clone gets a FIP of its own (same BL2, BL31, U-Boot and keys, the clone OP-TEE)
# in its own flash.bin.
bin-clone: bin optee-os-clone
	mkdir -p $(BIN_CLONE)
	for f in Image rootfs.cpio.gz; do \
		ln -sf $(BIN)/$$f $(BIN_CLONE)/$$f; \
	done
ifeq ($(TBB),1)
	TFA_OUT=$(TFA_OUT) OPTEE_OUT=$(OPTEE_CLONE_OUT) UBOOT_OUT=$(UBOOT_OUT) TEST_KEYS=$(TEST_KEYS) \
		./scripts/mkfip-variant.sh $(BIN_CLONE)/fip $(SKV_SECURITY_VERSION) $(TEST_KEYS)/rot_key.pem
	./scripts/mkflash.sh $(TFA_OUT)/bl1.bin $(BIN_CLONE)/fip/fip.bin $(BIN_CLONE)/flash.bin
else
	for f in bl1.bin bl2.bin bl31.bin bl33.bin; do \
		ln -sf $(BIN)/$$f $(BIN_CLONE)/$$f; \
	done
	ln -sf $(OPTEE_CLONE_OUT)/core/tee-header_v2.bin   $(BIN_CLONE)/bl32.bin
	ln -sf $(OPTEE_CLONE_OUT)/core/tee-pager_v2.bin    $(BIN_CLONE)/bl32_extra1.bin
	ln -sf $(OPTEE_CLONE_OUT)/core/tee-pageable_v2.bin $(BIN_CLONE)/bl32_extra2.bin
endif

# A build for the negative test of the platform service (test_b3.sh): the same
# images, but BL2 does not add the firmware/skv-platform node (SKV_DT_NODE=0), so
# the Linux driver must not probe. Only BL2 is built again, in its own directory.
# With TBB=1 the FIP gets BL2 and new certificates, in a flash.bin of its own.
BIN_NONODE   := $(OUT)/bin-nonode
TFA_NONODE   := $(OUT)/tf-a-nonode$(if $(filter 1,$(TBB)),-tbb)
BL2_NONODE   := $(TFA_NONODE)/qemu/$(if $(filter 1,$(DEBUG)),debug,release)/bl2.bin

.PHONY: bin-nonode
bin-nonode: bin
	$(MAKE) $(TFA_FLAGS) BUILD_BASE=$(TFA_NONODE) SKV_DT_NODE=0 bl2
	mkdir -p $(BIN_NONODE)
	for f in Image rootfs.cpio.gz; do \
		ln -sf $(BIN)/$$f $(BIN_NONODE)/$$f; \
	done
ifeq ($(TBB),1)
	TFA_OUT=$(TFA_OUT) OPTEE_OUT=$(OPTEE_OUT) UBOOT_OUT=$(UBOOT_OUT) TEST_KEYS=$(TEST_KEYS) BL2_BIN=$(BL2_NONODE) \
		./scripts/mkfip-variant.sh $(BIN_NONODE)/fip $(SKV_SECURITY_VERSION) $(TEST_KEYS)/rot_key.pem
	./scripts/mkflash.sh $(TFA_OUT)/bl1.bin $(BIN_NONODE)/fip/fip.bin $(BIN_NONODE)/flash.bin
else
	for f in bl1.bin bl31.bin bl32.bin bl32_extra1.bin bl32_extra2.bin bl33.bin; do \
		ln -sf $(BIN)/$$f $(BIN_NONODE)/$$f; \
	done
	ln -sf $(BL2_NONODE) $(BIN_NONODE)/bl2.bin
endif

################################################################################
# Run
################################################################################
# secure=on:    EL3 + Secure world exist (TF-A, OP-TEE).
# virtualization=off: no EL2, so BL33 (U-Boot) and Linux run at NS-EL1.
# cortex-a53:   same CPU as Part A (ARMv8.0).
# -semihosting-config target=native: semihosting file I/O on the host (out/bin).
# -nic none:    no network card (not needed; the default virtio NIC also needs
#               an option ROM that is not in the container).
# Serial 0 (UART0 0x09000000): TF-A, U-Boot, Linux -> terminal.
# Serial 1 (UART1 0x09040000, secure-only with secure=on): OP-TEE -> secure.log.
# -drive/-device: the persistent data disk (virtio-mmio block device, /dev/vda in
#               Linux), where tee-supplicant keeps secure storage. The file name
#               is relative because QEMU runs in the bin directory; the test also
#               boots a second instance from another directory.
# -bios bl1.bin: BL1 as the boot ROM, the other images by semihosting. With
#               TBB=1: -drive if=pflash,unit=0 is the secure flash with BL1 at 0
#               (the CPU starts there) and the FIP behind it; it is secure-only
#               and writable, for the anti-rollback counters (secure-boot.md).
ifeq ($(TBB),1)
QEMU_BOOT := -drive if=pflash,unit=0,format=raw,file=flash.bin
else
QEMU_BOOT := -bios bl1.bin
endif
QEMU_FLAGS := -M virt,secure=on,virtualization=off,gic-version=3,acpi=off \
	-cpu cortex-a53 -smp $(SMP) -m 1024 -nographic -nic none \
	$(QEMU_BOOT) -semihosting-config enable=on,target=native \
	-serial mon:stdio -serial file:secure.log \
	-drive if=none,file=data.img,format=raw,id=data \
	-device virtio-blk-device,drive=data

# The data disk: 64 MiB ext4, created when missing and then kept, so the secure
# storage on it survives reboots and rebuilds. Delete the file to start over.
DATA_IMG := $(BIN)/data.img
data-img: $(DATA_IMG)
$(DATA_IMG):
	mkdir -p $(BIN)
	mke2fs -q -t ext4 -F $@ 64M

run: bin data-img
	@echo "OP-TEE log: $(BIN)/secure.log   Quit QEMU: Ctrl-A then X"
	cd $(BIN) && qemu-system-aarch64 $(QEMU_FLAGS)

debug: bin data-img
	@echo "Waiting for GDB on :1234 (gdb-multiarch, target remote :1234)"
	cd $(BIN) && qemu-system-aarch64 $(QEMU_FLAGS) -s -S

################################################################################
# Tests
################################################################################
# Runs every scripts/test_b*.sh, one per release, in order; fails if any fails.
# REPEAT=n: run the full set n times and stop at the first failure, so its logs
#           are kept (release gate).
# BOOTS=n:  number of consecutive boots in the persistence check of test_b4.sh
#           (the script has its own default when unset).
TEST_SCRIPTS ?= $(sort $(wildcard $(CURDIR)/scripts/test_b*.sh))
REPEAT       ?= 1
BOOTS        ?=

test: bin bin-clone bin-nonode data-img $(if $(filter 1,$(TBB)),b5-images)
	@case '$(REPEAT)' in ''|*[!0-9]*) n=0 ;; *) n='$(REPEAT)' ;; esac; \
	[ "$$n" -ge 1 ] || { echo "test: REPEAT must be a positive number"; exit 1; }; \
	[ -n '$(strip $(TEST_SCRIPTS))' ] || { echo "test: no test scripts"; exit 1; }; \
	export BIN='$(BIN)' CLONE_BIN='$(BIN_CLONE)' NONODE_BIN='$(BIN_NONODE)' QEMU_FLAGS='$(QEMU_FLAGS)' BOOTS='$(BOOTS)' TBB='$(TBB)' B5_DIR='$(B5_DIR)' FIPTOOL='$(FIPTOOL)'; \
	i=1; while [ $$i -le $$n ]; do \
		[ $$n -eq 1 ] || echo "test: run $$i/$$n"; \
		failed=; \
		for t in $(TEST_SCRIPTS); do \
			$$t && continue; \
			failed="$$failed $${t##*/}"; \
			[ $$n -eq 1 ] || break; \
		done; \
		[ -z "$$failed" ] || { echo "test: FAILED (run $$i/$$n):$$failed"; exit 1; }; \
		i=$$((i + 1)); \
	done; \
	echo "test: all passed ($$n run(s))"

################################################################################
# Key Vault unit tests (host)
################################################################################
# SHA-256 and DER/PEM encoders of libkeyvault, built for the container's own
# CPU. OpenSSL is only the reference for the random cases.
HOSTCC ?= gcc
KV_LIB := $(CURDIR)/keyvault/lib

keyvault-unit:
	mkdir -p $(OUT)/unit
	$(HOSTCC) -Wall -Wextra -Werror -O1 -o $(OUT)/unit/test_lib \
		$(KV_LIB)/test/test_lib.c $(KV_LIB)/sha256.c $(KV_LIB)/der.c -lcrypto
	$(OUT)/unit/test_lib

################################################################################
# Style check of our upstream patches
################################################################################
# Both use checkpatch.pl from the pinned Linux tree. It reads .checkpatch.conf
# from the current directory, so running it from the TF-A tree applies TF-A's
# own configuration.
CHECKPATCH    := $(TP)/linux/scripts/checkpatch.pl
LINUX_PATCHES := $(sort $(wildcard $(CURDIR)/patches/linux/*.patch))
TFA_PATCHES   := $(sort $(wildcard $(CURDIR)/patches/tf-a/*.patch))
OPTEE_PATCHES := $(sort $(wildcard $(CURDIR)/patches/optee_os/*.patch))

# The Linux patches are checked in the patched worktree: checkpatch looks for the
# bindings of a compatible string in the tree, and ours come with the patches.
checkpatch: patch-linux
ifneq ($(LINUX_PATCHES),)
	cd $(LINUX_SRC) && $(CHECKPATCH) $(LINUX_PATCHES)
else
	@echo "checkpatch: no Linux patches"
endif
ifneq ($(TFA_PATCHES),)
	cd $(TP)/trusted-firmware-a && $(CHECKPATCH) $(TFA_PATCHES)
else
	@echo "checkpatch: no TF-A patches"
endif
ifneq ($(OPTEE_PATCHES),)
	cd $(TP)/optee_os && $(CHECKPATCH) $(OPTEE_PATCHES)
else
	@echo "checkpatch: no OP-TEE patches"
endif

# out/src/ is kept: it may hold patch work in progress, and apply-patches.sh
# refreshes it whenever the pinned commit or the patches change.
clean:
	rm -rf $(OPTEE_OUT) $(UBOOT_OUT) $(OUT)/tf-a $(BR_OUT) $(LINUX_OUT) $(BIN)
