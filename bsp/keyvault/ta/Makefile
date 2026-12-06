# SPDX-License-Identifier: BSD-2-Clause
# Built with the TA dev kit of the OP-TEE build:
#   make TA_DEV_KIT_DIR=<export-ta_arm64> CROSS_COMPILE=aarch64-none-linux-gnu- O=<out>
# The binary is <uuid>.ta, signed with the dev kit's key.
BINARY = d8628cca-672c-4e11-9231-2c03e5df2ae3

# Level 2 prints IMSG, which the TA uses for its only log line
# ("KV: cmd=<n> len=<n> res=0x<hex>"); test_b4.sh checks that nothing else
# appears. The dev kit default is 1 (errors only).
CFG_TEE_TA_LOG_LEVEL ?= 2

-include $(TA_DEV_KIT_DIR)/mk/ta_dev_kit.mk

ifeq ($(wildcard $(TA_DEV_KIT_DIR)/mk/ta_dev_kit.mk), )
clean:
	@echo 'TA_DEV_KIT_DIR is not set to an OP-TEE TA dev kit: cannot build or clean the TA'
endif
