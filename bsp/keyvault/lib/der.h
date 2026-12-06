/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * DER and PEM encoders for libkeyvault (docs/design/keyvault-ta.md, "Public key
 * and signature encoding"). The TA returns raw bytes; these build what other
 * software expects.
 */
#ifndef KV_DER_H
#define KV_DER_H

#include <stddef.h>
#include <stdint.h>

#define KV_POINT_SIZE	65	/* 0x04 || X || Y, P-256 */
#define KV_RAWSIG_SIZE	64	/* r || s, 32 bytes each */
#define KV_DER_SIG_MAX	72
#define KV_DER_SPKI_LEN	91
/* PEM of a 91-byte SubjectPublicKeyInfo, with the final newline and a NUL. */
#define KV_PEM_SPKI_MAX	179

/*
 * ECDSA-Sig-Value (RFC 3279 2.2.3): SEQUENCE { r INTEGER, s INTEGER }, each
 * integer in minimal DER form. Writes at most KV_DER_SIG_MAX bytes to out and
 * returns the length.
 */
size_t kv_der_ecdsa_sig(const uint8_t rs[KV_RAWSIG_SIZE],
			uint8_t out[KV_DER_SIG_MAX]);

/*
 * SubjectPublicKeyInfo (RFC 5480) of an uncompressed P-256 point: always
 * KV_DER_SPKI_LEN bytes.
 */
void kv_der_p256_spki(const uint8_t point[KV_POINT_SIZE],
		      uint8_t out[KV_DER_SPKI_LEN]);

/*
 * PEM "PUBLIC KEY" (RFC 7468) of a SubjectPublicKeyInfo of KV_DER_SPKI_LEN
 * bytes: 64 characters per line, LF line ends, NUL-terminated. *len is the
 * size of out on entry and the size used on return, NUL included. When out is
 * too small it returns -1, writes nothing and sets *len to the size needed.
 */
int kv_pem_public_key(const uint8_t der[KV_DER_SPKI_LEN], char *out,
		      size_t *len);

#endif
