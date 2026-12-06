/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef USER_TA_HEADER_DEFINES_H
#define USER_TA_HEADER_DEFINES_H

#include <keyvault_ta.h>

#define TA_UUID			TA_KEYVAULT_UUID

/*
 * One instance serves every session; commands are serialized because
 * TA_FLAG_CONCURRENT is not set (docs/design/keyvault-ta.md). The instance is
 * kept after its last session closes, so that the next `keyvault` run does not
 * load the TA again (SC-006, "Signing time"). The key stays in secure storage;
 * the TA keeps no key in memory between commands.
 */
#define TA_FLAGS		(TA_FLAG_SINGLE_INSTANCE | \
				 TA_FLAG_MULTI_SESSION | \
				 TA_FLAG_INSTANCE_KEEP_ALIVE)
#define TA_STACK_SIZE		(8 * 1024)
#define TA_DATA_SIZE		(64 * 1024)

#endif /* USER_TA_HEADER_DEFINES_H */
