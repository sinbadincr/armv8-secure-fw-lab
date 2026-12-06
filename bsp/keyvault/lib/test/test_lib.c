// SPDX-License-Identifier: BSD-3-Clause
/*
 * Unit tests for the parts of libkeyvault that need no TEE: SHA-256
 * (lib/sha256.c) and the DER and PEM encoders (lib/der.c). Run on the host, in
 * the build container, by "make -C bsp keyvault-unit".
 *
 * Fixed vectors come from FIPS 180-4 (SHA-256) and from the layouts in
 * docs/design/keyvault-ta.md. OpenSSL is the second opinion for the random
 * cases; the library itself does not use it.
 */
#include <openssl/bio.h>
#include <openssl/core_names.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../der.h"
#include "../sha256.h"

static int failures;
static int checks;

#define CHECK(cond) \
	do { \
		checks++; \
		if (!(cond)) { \
			failures++; \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* Decode HEX (no spaces) into out; returns the number of bytes. */
static size_t unhex(const char *hex, uint8_t *out)
{
	size_t n = strlen(hex) / 2, i;

	for (i = 0; i < n; i++) {
		unsigned int b;

		sscanf(hex + 2 * i, "%2x", &b);
		out[i] = (uint8_t)b;
	}
	return n;
}

/* True if the DER of length LEN equals the hex string. */
static int der_is(const uint8_t *der, size_t len, const char *hex)
{
	uint8_t want[128];

	return unhex(hex, want) == len && memcmp(der, want, len) == 0;
}

/* ---- SHA-256 ---------------------------------------------------------- */

static void sha256_all(const void *data, size_t len, uint8_t out[32])
{
	struct kv_sha256 c;

	kv_sha256_init(&c);
	kv_sha256_update(&c, data, len);
	kv_sha256_final(&c, out);
}

static void check_sha256_vector(const char *msg, size_t len, const char *hex)
{
	uint8_t got[32], want[32];

	sha256_all(msg, len, got);
	unhex(hex, want);
	CHECK(memcmp(got, want, 32) == 0);
}

static void test_sha256_fips(void)
{
	uint8_t *million = malloc(1000000);
	uint8_t got[32], want[32];
	struct kv_sha256 c;
	size_t i;

	/* FIPS 180-4 / NIST CAVP examples. */
	check_sha256_vector("", 0,
		"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	check_sha256_vector("abc", 3,
		"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	check_sha256_vector(
		"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56,
		"248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	check_sha256_vector(
		"abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
		"hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu", 112,
		"cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");

	/* One million 'a', in one call and in 1000-byte pieces. */
	memset(million, 'a', 1000000);
	unhex("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
	      want);
	sha256_all(million, 1000000, got);
	CHECK(memcmp(got, want, 32) == 0);
	kv_sha256_init(&c);
	for (i = 0; i < 1000; i++)
		kv_sha256_update(&c, million + i * 1000, 1000);
	kv_sha256_final(&c, got);
	CHECK(memcmp(got, want, 32) == 0);
	free(million);
}

/* Every length around the block and padding boundaries, and any split. */
static void test_sha256_boundaries(void)
{
	uint8_t data[300], got[32], want[32];
	size_t len, split;
	struct kv_sha256 c;

	RAND_bytes(data, sizeof(data));
	for (len = 0; len <= sizeof(data); len++) {
		SHA256(data, len, want);
		sha256_all(data, len, got);
		CHECK(memcmp(got, want, 32) == 0);

		for (split = 0; split <= len; split += 7) {
			kv_sha256_init(&c);
			kv_sha256_update(&c, data, split);
			kv_sha256_update(&c, data + split, len - split);
			kv_sha256_final(&c, got);
			CHECK(memcmp(got, want, 32) == 0);
		}
	}

	/* Byte by byte, and with empty updates in between. */
	kv_sha256_init(&c);
	for (len = 0; len < sizeof(data); len++) {
		kv_sha256_update(&c, data + len, 1);
		kv_sha256_update(&c, data, 0);
	}
	kv_sha256_final(&c, got);
	SHA256(data, sizeof(data), want);
	CHECK(memcmp(got, want, 32) == 0);
}

/* ---- ECDSA-Sig-Value -------------------------------------------------- */

/* r and s from the 64 raw bytes, as the TA returns them. */
static size_t enc(const uint8_t rs[64], uint8_t out[KV_DER_SIG_MAX])
{
	return kv_der_ecdsa_sig(rs, out);
}

static void fill(uint8_t rs[64], uint8_t r, uint8_t s)
{
	memset(rs, r, 32);
	memset(rs + 32, s, 32);
}

static void test_der_sig_fixed(void)
{
	uint8_t rs[64], out[KV_DER_SIG_MAX];
	size_t n;

	/* Both without top bit, no leading zeros: 70 bytes. */
	fill(rs, 0x11, 0x22);
	n = enc(rs, out);
	CHECK(n == 70);
	CHECK(out[0] == 0x30 && out[1] == 0x44);
	CHECK(out[2] == 0x02 && out[3] == 0x20 && out[4] == 0x11);
	CHECK(out[36] == 0x02 && out[37] == 0x20 && out[38] == 0x22);

	/* r has the top bit: a zero byte is put in front (71). */
	fill(rs, 0x80, 0x22);
	n = enc(rs, out);
	CHECK(n == 71);
	CHECK(out[1] == 0x45 && out[3] == 0x21 && out[4] == 0x00 &&
	      out[5] == 0x80);

	/* s has it. */
	fill(rs, 0x11, 0xff);
	n = enc(rs, out);
	CHECK(n == 71);
	CHECK(out[1] == 0x45 && out[3] == 0x20 && out[36] == 0x02 &&
	      out[37] == 0x21 && out[38] == 0x00);

	/* Both: the longest, 72 bytes. */
	fill(rs, 0xff, 0xff);
	n = enc(rs, out);
	CHECK(n == KV_DER_SIG_MAX);
	CHECK(out[1] == 0x46);

	/* One leading zero byte in r and in s. */
	fill(rs, 0x11, 0x22);
	rs[0] = 0x00;
	rs[32] = 0x00;
	n = enc(rs, out);
	CHECK(n == 68);
	CHECK(out[3] == 0x1f && out[4] == 0x11);

	/* A leading zero followed by a byte with the top bit: the zero stays
	 * as the sign byte, so the length is unchanged. */
	fill(rs, 0x11, 0x22);
	rs[0] = 0x00;
	rs[1] = 0x80;
	n = enc(rs, out);
	CHECK(n == 70);
	CHECK(out[3] == 0x20 && out[4] == 0x00 && out[5] == 0x80);

	/* Two leading zero bytes, the next one with the top bit. */
	fill(rs, 0x11, 0x22);
	rs[0] = 0x00;
	rs[1] = 0x00;
	rs[2] = 0xc0;
	n = enc(rs, out);
	CHECK(n == 69);
	CHECK(out[3] == 0x1f && out[4] == 0x00 && out[5] == 0xc0);

	/* Small values. */
	memset(rs, 0, 64);
	rs[31] = 1;
	rs[63] = 2;
	n = enc(rs, out);
	CHECK(der_is(out, n, "3006020101020102"));

	rs[31] = 0x7f;
	rs[63] = 0x80;
	n = enc(rs, out);
	CHECK(der_is(out, n, "300702017f02020080"));

	rs[31] = 0xff;
	rs[63] = 0xff;
	n = enc(rs, out);
	CHECK(der_is(out, n, "3008020200ff020200ff"));

	/* Zero: not a valid signature, but the encoding is still minimal. */
	memset(rs, 0, 64);
	n = enc(rs, out);
	CHECK(der_is(out, n, "3006020100020100"));
}

/* Same bytes as OpenSSL's encoder, for random r and s with leading zeros. */
static void test_der_sig_random(void)
{
	int i;

	for (i = 0; i < 20000; i++) {
		uint8_t rs[64], out[KV_DER_SIG_MAX], *ref = NULL;
		unsigned char z[2];
		ECDSA_SIG *sig = ECDSA_SIG_new();
		BIGNUM *r, *s;
		size_t n;
		int reflen, k;

		RAND_bytes(rs, 64);
		RAND_bytes(z, 2);
		/* Zero 0 to 4 leading bytes of each half (more often 0 or 1). */
		for (k = 0; k < (z[0] & 7) - 3 && k < 4; k++)
			rs[k] = 0;
		for (k = 0; k < (z[1] & 7) - 3 && k < 4; k++)
			rs[32 + k] = 0;

		r = BN_bin2bn(rs, 32, NULL);
		s = BN_bin2bn(rs + 32, 32, NULL);
		ECDSA_SIG_set0(sig, r, s);
		reflen = i2d_ECDSA_SIG(sig, &ref);
		n = enc(rs, out);
		CHECK(reflen > 0 && n == (size_t)reflen &&
		      memcmp(out, ref, n) == 0);
		CHECK(n <= KV_DER_SIG_MAX);
		OPENSSL_free(ref);
		ECDSA_SIG_free(sig);
	}
}

/* ---- SubjectPublicKeyInfo and PEM ------------------------------------- */

static void test_spki_fixed(void)
{
	uint8_t point[KV_POINT_SIZE], out[KV_DER_SPKI_LEN];
	static const char prefix[] =
		"3059301306072a8648ce3d020106082a8648ce3d030107034200";
	uint8_t want[26];
	size_t i;

	point[0] = 0x04;
	for (i = 1; i < sizeof(point); i++)
		point[i] = (uint8_t)i;
	kv_der_p256_spki(point, out);
	unhex(prefix, want);
	CHECK(memcmp(out, want, 26) == 0);
	CHECK(memcmp(out + 26, point, sizeof(point)) == 0);
}

/* A new P-256 key from OpenSSL: its point, DER and PEM. */
static void test_spki_random(void)
{
	int i;

	for (i = 0; i < 2000; i++) {
		EVP_PKEY *pkey = EVP_PKEY_Q_keygen(NULL, NULL, "EC", "P-256");
		uint8_t point[KV_POINT_SIZE], out[KV_DER_SPKI_LEN];
		uint8_t *ref = NULL;
		size_t plen = 0;
		BIO *bio;
		char *refpem, pem[KV_PEM_SPKI_MAX];
		size_t pemlen = sizeof(pem);
		long refpemlen;
		int reflen;

		CHECK(pkey != NULL);
		if (!pkey)
			return;
		CHECK(EVP_PKEY_get_octet_string_param(pkey,
			OSSL_PKEY_PARAM_PUB_KEY, point, sizeof(point), &plen) &&
		      plen == KV_POINT_SIZE);

		reflen = i2d_PUBKEY(pkey, &ref);
		kv_der_p256_spki(point, out);
		CHECK(reflen == KV_DER_SPKI_LEN &&
		      memcmp(out, ref, KV_DER_SPKI_LEN) == 0);

		bio = BIO_new(BIO_s_mem());
		PEM_write_bio_PUBKEY(bio, pkey);
		refpemlen = BIO_get_mem_data(bio, &refpem);
		CHECK(kv_pem_public_key(out, pem, &pemlen) == 0);
		CHECK(pemlen == (size_t)refpemlen + 1);
		CHECK(pemlen <= KV_PEM_SPKI_MAX);
		CHECK(memcmp(pem, refpem, refpemlen) == 0 &&
		      pem[refpemlen] == '\0');

		BIO_free(bio);
		OPENSSL_free(ref);
		EVP_PKEY_free(pkey);
	}
}

static void test_pem_sizes(void)
{
	uint8_t point[KV_POINT_SIZE], der[KV_DER_SPKI_LEN];
	char pem[KV_PEM_SPKI_MAX + 8];
	size_t len, need;

	memset(point, 0x5a, sizeof(point));
	point[0] = 0x04;
	kv_der_p256_spki(point, der);

	/* Too small: nothing written, the size needed comes back. */
	memset(pem, 'x', sizeof(pem));
	len = 10;
	CHECK(kv_pem_public_key(der, pem, &len) == -1);
	need = len;
	CHECK(need >= 100 && need <= KV_PEM_SPKI_MAX);
	CHECK(pem[0] == 'x' && pem[9] == 'x');

	/* One byte short, then exactly enough. */
	len = need - 1;
	CHECK(kv_pem_public_key(der, pem, &len) == -1 && len == need);
	len = need;
	CHECK(kv_pem_public_key(der, pem, &len) == 0 && len == need);
	CHECK(strlen(pem) == need - 1);
	CHECK(strncmp(pem, "-----BEGIN PUBLIC KEY-----\n", 27) == 0);
	CHECK(strcmp(pem + need - 1 - 25, "-----END PUBLIC KEY-----\n") == 0);

	/* Body lines: 64 characters, then the rest. */
	CHECK(pem[27 + 64] == '\n' && pem[27 + 64 + 61] == '\n');
}

int main(void)
{
	test_sha256_fips();
	test_sha256_boundaries();
	test_der_sig_fixed();
	test_der_sig_random();
	test_spki_fixed();
	test_spki_random();
	test_pem_sizes();

	if (failures) {
		printf("keyvault-unit: FAIL (%d of %d checks)\n", failures, checks);
		return 1;
	}
	printf("keyvault-unit: PASS (%d checks)\n", checks);
	return 0;
}
