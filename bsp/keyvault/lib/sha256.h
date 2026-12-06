/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * SHA-256 as in FIPS 180-4, for libkeyvault. Only the digest goes to the TA,
 * so the data never enters the Secure world.
 *
 *	struct kv_sha256 c;
 *
 *	kv_sha256_init(&c);
 *	kv_sha256_update(&c, data, len);	any number of times, any len >= 0
 *	kv_sha256_final(&c, digest);
 *
 * The context is not usable after final until it is initialized again.
 */
#ifndef KV_SHA256_H
#define KV_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define KV_SHA256_DIGEST_SIZE 32

struct kv_sha256 {
	uint32_t h[8];
	uint64_t total;		/* bytes hashed so far */
	uint8_t block[64];
	size_t used;		/* bytes in block */
};

void kv_sha256_init(struct kv_sha256 *c);
void kv_sha256_update(struct kv_sha256 *c, const void *data, size_t len);
void kv_sha256_final(struct kv_sha256 *c, uint8_t digest[KV_SHA256_DIGEST_SIZE]);

#endif
