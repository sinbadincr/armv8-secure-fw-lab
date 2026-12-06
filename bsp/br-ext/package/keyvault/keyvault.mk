# SPDX-License-Identifier: BSD-3-Clause
################################################################################
#
# keyvault: Key Vault TA, libkeyvault and the keyvault command (bsp/keyvault/)
#
################################################################################

KEYVAULT_VERSION = 1.0.0
KEYVAULT_SITE = $(BR2_EXTERNAL_LAB_PATH)/../keyvault
KEYVAULT_SITE_METHOD = local
KEYVAULT_LICENSE = BSD-2-Clause
KEYVAULT_DEPENDENCIES = optee-client-lab

# TA UUID, also in ta/include/keyvault_ta.h and docs/KEYVAULT_API.md.
KEYVAULT_TA_UUID = d8628cca-672c-4e11-9231-2c03e5df2ae3

# The TA is built with the TA dev kit of the optee_os build (see optee-test-lab
# for why) and signed with its key; the rest is an ordinary cross build.
define KEYVAULT_BUILD_CMDS
	@test -d "$(LAB_TA_DEV_KIT_DIR)" || \
		{ echo "LAB_TA_DEV_KIT_DIR not set or missing: build optee-os first"; exit 1; }
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(TARGET_CONFIGURE_OPTS) \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)" all
	$(MAKE) -C $(@D)/ta O=$(@D)/ta-out CROSS_COMPILE=$(TARGET_CROSS) \
		TA_DEV_KIT_DIR=$(LAB_TA_DEV_KIT_DIR) PYTHON3=python3 all
endef

define KEYVAULT_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(TARGET_CONFIGURE_OPTS) \
		DESTDIR=$(TARGET_DIR) install
	$(INSTALL) -d $(TARGET_DIR)/lib/optee_armtz
	$(INSTALL) -m 0444 $(@D)/ta-out/$(KEYVAULT_TA_UUID).ta \
		$(TARGET_DIR)/lib/optee_armtz/
endef

$(eval $(generic-package))
