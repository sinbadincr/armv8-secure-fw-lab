// SPDX-License-Identifier: BSD-2-Clause
/*
 * keyvault: command line tool of the Key Vault (contracts/keyvault-cli.md,
 * docs/KEYVAULT_API.md). A thin layer over libkeyvault.
 *
 * The file to sign is hashed here, in chunks, with the library's SHA-256 code
 * (built into this program), and only the digest goes to kv_sign_digest(), so
 * the input can be any size.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <keyvault.h>

#include "../lib/der.h"
#include "../lib/sha256.h"

#define CLI_VERSION "1.0.0"

enum {
	EXIT_USAGE = 1,
	EXIT_NO_KEY = 2,
	EXIT_INTEGRITY = 3,
	EXIT_STORAGE = 4,
	EXIT_TEE = 5,
	EXIT_IO = 6,
	EXIT_INTERNAL = 70,
};

static void usage(FILE *out)
{
	fputs("usage: keyvault provision\n"
	      "       keyvault status\n"
	      "       keyvault pubkey [-o FILE] [--der]\n"
	      "       keyvault sign -i FILE -o SIGFILE   (FILE - is stdin)\n"
	      "       keyvault --version\n", out);
}

static int usage_error(void)
{
	usage(stderr);
	return EXIT_USAGE;
}

/* Report a library status and return the exit code. */
static int fail_status(int status)
{
	fprintf(stderr, "keyvault: %s\n", kv_strerror(status));
	switch (status) {
	case KV_ERR_NO_KEY:
		return EXIT_NO_KEY;
	case KV_ERR_INTEGRITY:
		return EXIT_INTEGRITY;
	case KV_ERR_STORAGE:
		return EXIT_STORAGE;
	case KV_ERR_TEE:
	case KV_ERR_BUSY:
		return EXIT_TEE;
	default:
		return EXIT_INTERNAL;
	}
}

static int fail_io(const char *what, const char *name)
{
	fprintf(stderr, "keyvault: cannot %s %s: %s\n", what, name,
		strerror(errno));
	return EXIT_IO;
}

/* Write LEN bytes to the file NAME, or to stdout when NAME is NULL. */
static int write_output(const char *name, const void *data, size_t len)
{
	FILE *f = name ? fopen(name, "wb") : stdout;

	if (!f)
		return fail_io("write", name);
	if (fwrite(data, 1, len, f) != len || fflush(f) != 0 ||
	    (name && fclose(f) != 0))
		return fail_io("write", name ? name : "standard output");
	return 0;
}

static int cmd_provision(int argc)
{
	kv_ctx *ctx;
	int st;

	if (argc != 0)
		return usage_error();
	st = kv_open(&ctx);
	if (st != KV_OK)
		return fail_status(st);
	st = kv_provision(ctx);
	kv_close(ctx);
	if (st != KV_OK && st != KV_EXISTS)
		return fail_status(st);
	puts(st == KV_OK ? "created" : "exists");
	return 0;
}

static int cmd_status(int argc)
{
	kv_ctx *ctx;
	int st, present;

	if (argc != 0)
		return usage_error();
	st = kv_open(&ctx);
	if (st != KV_OK)
		return fail_status(st);
	st = kv_key_present(ctx, &present);
	kv_close(ctx);
	if (st != KV_OK)
		return fail_status(st);
	/* kv_open checked that the TA's major version is the library's. */
	printf("key: %s\nta-interface: %d.%d\ncli: %s\n",
	       present ? "present" : "absent", KV_API_VERSION_MAJOR,
	       KV_API_VERSION_MINOR, CLI_VERSION);
	return 0;
}

static int cmd_pubkey(int argc, char **argv)
{
	const char *out = NULL;
	int der = 0, i, st;
	unsigned char buf[KV_PEM_SPKI_MAX];
	size_t len = sizeof(buf);
	kv_ctx *ctx;

	for (i = 0; i < argc; i++) {
		if (!strcmp(argv[i], "--der"))
			der = 1;
		else if (!strcmp(argv[i], "-o") && i + 1 < argc)
			out = argv[++i];
		else
			return usage_error();
	}

	st = kv_open(&ctx);
	if (st != KV_OK)
		return fail_status(st);
	if (der)
		st = kv_pubkey_der(ctx, buf, &len);
	else
		st = kv_pubkey_pem(ctx, (char *)buf, &len);
	kv_close(ctx);
	if (st != KV_OK)
		return fail_status(st);
	/* PEM is text: the final NUL is not part of the file. */
	return write_output(out, buf, der ? len : len - 1);
}

/* SHA-256 of the file NAME ("-" is stdin). */
static int hash_input(const char *name, uint8_t digest[KV_SHA256_DIGEST_SIZE])
{
	static unsigned char chunk[64 * 1024];
	FILE *f = strcmp(name, "-") ? fopen(name, "rb") : stdin;
	struct kv_sha256 h;
	size_t n;

	if (!f)
		return fail_io("read", name);
	kv_sha256_init(&h);
	while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
		kv_sha256_update(&h, chunk, n);
	if (ferror(f)) {
		int rc = fail_io("read", name);

		if (f != stdin)
			fclose(f);
		return rc;
	}
	if (f != stdin)
		fclose(f);
	kv_sha256_final(&h, digest);
	return 0;
}

static int cmd_sign(int argc, char **argv)
{
	const char *in = NULL, *out = NULL;
	uint8_t digest[KV_SHA256_DIGEST_SIZE];
	unsigned char sig[KV_DER_SIG_MAX];
	size_t sig_len = sizeof(sig);
	kv_ctx *ctx;
	int i, st, rc;

	for (i = 0; i < argc; i++) {
		if (!strcmp(argv[i], "-i") && i + 1 < argc)
			in = argv[++i];
		else if (!strcmp(argv[i], "-o") && i + 1 < argc)
			out = argv[++i];
		else
			return usage_error();
	}
	if (!in || !out)
		return usage_error();

	rc = hash_input(in, digest);
	if (rc)
		return rc;
	st = kv_open(&ctx);
	if (st != KV_OK)
		return fail_status(st);
	st = kv_sign_digest(ctx, digest, sig, &sig_len);
	kv_close(ctx);
	if (st != KV_OK)
		return fail_status(st);
	return write_output(out, sig, sig_len);
}

int main(int argc, char **argv)
{
	const char *cmd;

	if (argc < 2)
		return usage_error();
	cmd = argv[1];

	if (!strcmp(cmd, "--version") && argc == 2) {
		puts("keyvault " CLI_VERSION);
		return 0;
	}
	if (!strcmp(cmd, "--help") && argc == 2) {
		usage(stdout);
		return 0;
	}
	if (!strcmp(cmd, "provision"))
		return cmd_provision(argc - 2);
	if (!strcmp(cmd, "status"))
		return cmd_status(argc - 2);
	if (!strcmp(cmd, "pubkey"))
		return cmd_pubkey(argc - 2, argv + 2);
	if (!strcmp(cmd, "sign"))
		return cmd_sign(argc - 2, argv + 2);
	return usage_error();
}
