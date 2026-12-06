/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef USER_TA_HEADER_DEFINES_H
#define USER_TA_HEADER_DEFINES_H

#include <keyvault_ta.h>

#define TA_UUID			TA_KEYVAULT_UUID

/*
 * One instance serves every session; commands are serialized because
 * TA_FLAG_CONCURRENT is not set (docs/design/keyvault-ta.md). The instance ends
 * with its last session. It is not kept alive: loading the TA needs
 * tee-supplicant, so a request fails when opening the session if the supplicant
 * is not running. A TA that stayed loaded would open the session and then panic
 * on its first storage access, which the caller sees as an internal error. The
 * key stays in secure storage; the TA keeps no key in memory between commands.
 */
#define TA_FLAGS		(TA_FLAG_SINGLE_INSTANCE | TA_FLAG_MULTI_SESSION)
#define TA_STACK_SIZE		(8 * 1024)
#define TA_DATA_SIZE		(64 * 1024)

#endif /* USER_TA_HEADER_DEFINES_H */
