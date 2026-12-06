// SPDX-License-Identifier: BSD-3-Clause
/* DER and PEM encoders. Interface: der.h. */
#include <string.h>

#include "der.h"

#define HALF 32		/* bytes of r and of s */

/* INTEGER from a 32-byte big-endian unsigned value, minimal DER form. */
static size_t der_integer(const uint8_t *v, uint8_t *out)
{
	size_t n = HALF, k = 0;

	while (n > 1 && *v == 0) {
		v++;
		n--;
	}
	out[k++] = 0x02;
	if (v[0] & 0x80) {
		out[k++] = (uint8_t)(n + 1);
		out[k++] = 0x00;
	} else {
		out[k++] = (uint8_t)n;
	}
	memcpy(out + k, v, n);
	return k + n;
}

size_t kv_der_ecdsa_sig(const uint8_t rs[KV_RAWSIG_SIZE],
			uint8_t out[KV_DER_SIG_MAX])
{
	/* Content is at most 2 * 35 bytes, so the length fits in one byte. */
	uint8_t body[KV_DER_SIG_MAX - 2];
	size_t n;

	n = der_integer(rs, body);
	n += der_integer(rs + HALF, body + n);
	out[0] = 0x30;
	out[1] = (uint8_t)n;
	memcpy(out + 2, body, n);
	return n + 2;
}

void kv_der_p256_spki(const uint8_t point[KV_POINT_SIZE],
		      uint8_t out[KV_DER_SPKI_LEN])
{
	/*
	 * SEQUENCE { SEQUENCE { OID id-ecPublicKey, OID prime256v1 },
	 *            BIT STRING { 0 unused bits, point } } (RFC 5480).
	 */
	static const uint8_t prefix[26] = {
		0x30, 0x59, 0x30, 0x13,
		0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
		0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07,
		0x03, 0x42, 0x00,
	};

	memcpy(out, prefix, sizeof(prefix));
	memcpy(out + sizeof(prefix), point, KV_POINT_SIZE);
}

int kv_pem_public_key(const uint8_t der[KV_DER_SPKI_LEN], char *out,
		      size_t *len)
{
	static const char b64[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	static const char begin[] = "-----BEGIN PUBLIC KEY-----\n";
	static const char end[] = "-----END PUBLIC KEY-----\n";
	char text[KV_PEM_SPKI_MAX];
	size_t n = 0, col = 0, i;

	memcpy(text, begin, sizeof(begin) - 1);
	n = sizeof(begin) - 1;
	for (i = 0; i < KV_DER_SPKI_LEN; i += 3) {
		size_t left = KV_DER_SPKI_LEN - i;
		uint32_t v = (uint32_t)der[i] << 16 |
			     (left > 1 ? (uint32_t)der[i + 1] << 8 : 0) |
			     (left > 2 ? der[i + 2] : 0);
		char q[4] = { b64[v >> 18], b64[(v >> 12) & 63],
			      left > 1 ? b64[(v >> 6) & 63] : '=',
			      left > 2 ? b64[v & 63] : '=' };
		size_t j;

		for (j = 0; j < 4; j++) {
			text[n++] = q[j];
			if (++col == 64) {
				text[n++] = '\n';
				col = 0;
			}
		}
	}
	if (col)
		text[n++] = '\n';
	memcpy(text + n, end, sizeof(end) - 1);
	n += sizeof(end) - 1;
	text[n++] = '\0';

	if (*len < n) {
		*len = n;
		return -1;
	}
	memcpy(out, text, n);
	*len = n;
	return 0;
}
