// SPDX-License-Identifier: BSD-3-Clause
/*
 * kv-probe: test helper, not part of the product interface.
 *
 * Calls the Key Vault TA directly, without libkeyvault, with every command ID
 * from 0 to 255 and with wrong parameter types, and checks each result against
 * specs/001-secure-key-vault/contracts/keyvault-ta.md:
 *
 *  - only commands 0-3 with the documented parameters succeed;
 *  - an unknown command ID gives TEEC_ERROR_NOT_SUPPORTED, whatever the
 *    parameters;
 *  - a known command with other parameter types, or with a digest that is not
 *    32 bytes, gives TEEC_ERROR_BAD_PARAMETERS;
 *  - a failed call leaves the caller's buffers as they were, and a successful
 *    one returns only what the contract lists: the public key and a signature.
 *
 * The device must hold a key (run "keyvault provision" first). Output: one
 * "PROBE-FAIL" line per mismatch (the first 20), then "PROBE calls=<n>
 * failures=<n>". The exit status is 0 when there is no mismatch.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <tee_client_api.h>

#define TA_KEYVAULT_UUID \
	{ 0xd8628cca, 0x672c, 0x4e11, \
	  { 0x92, 0x31, 0x2c, 0x03, 0xe5, 0xdf, 0x2a, 0xe3 } }

#define CMD_GET_INFO	0
#define CMD_PROVISION	1
#define CMD_GET_PUBKEY	2
#define CMD_SIGN_DIGEST	3

#define IFACE_VERSION	0x00010000
#define BUF_SIZE	128
#define CANARY		0xA5
#define MAX_REPORTED	20

static TEEC_Context ctx;
static TEEC_Session sess;
static unsigned int calls;
static unsigned int failures;

static const uint32_t types[] = {
	TEEC_NONE,
	TEEC_VALUE_INPUT,
	TEEC_VALUE_OUTPUT,
	TEEC_VALUE_INOUT,
	TEEC_MEMREF_TEMP_INPUT,
	TEEC_MEMREF_TEMP_OUTPUT,
	TEEC_MEMREF_TEMP_INOUT,
};
#define NTYPES (sizeof(types) / sizeof(types[0]))

static int is_value(uint32_t t)
{
	return t == TEEC_VALUE_INPUT || t == TEEC_VALUE_OUTPUT ||
	       t == TEEC_VALUE_INOUT;
}

/* One call: parameter types, the sizes of memrefs, and what is expected. */
struct call {
	uint32_t cmd;
	uint32_t type[4];
	size_t size[4];		/* memref sizes */
};

static void report(const struct call *c, const char *what, uint32_t got,
		   uint32_t want)
{
	failures++;
	if (failures <= MAX_REPORTED)
		printf("PROBE-FAIL cmd=%u types=%x,%x,%x,%x %s got=0x%x want=0x%x\n",
		       (unsigned int)c->cmd, (unsigned int)c->type[0],
		       (unsigned int)c->type[1], (unsigned int)c->type[2],
		       (unsigned int)c->type[3], what, (unsigned int)got,
		       (unsigned int)want);
}

/* Run C, then check the result code and the buffers. */
static void run(const struct call *c, uint32_t want, size_t want_size)
{
	uint8_t buf[4][BUF_SIZE];
	TEEC_Operation op;
	uint32_t origin = 0;
	TEEC_Result res;
	size_t i;

	memset(&op, 0, sizeof(op));
	memset(buf, CANARY, sizeof(buf));
	for (i = 0; i < 4; i++) {
		op.paramTypes |= c->type[i] << (4 * i);
		if (is_value(c->type[i])) {
			op.params[i].value.a = 0xdeadbeef;
			op.params[i].value.b = 0xcafef00d;
		} else if (c->type[i] != TEEC_NONE) {
			op.params[i].tmpref.buffer = buf[i];
			op.params[i].tmpref.size = c->size[i];
		}
	}

	res = TEEC_InvokeCommand(&sess, c->cmd, &op, &origin);
	calls++;

	if (res != want) {
		report(c, "result", res, want);
		return;
	}

	for (i = 0; i < 4; i++) {
		size_t used = 0, j;

		switch (c->type[i]) {
		case TEEC_VALUE_INPUT:
			if (op.params[i].value.a != 0xdeadbeef ||
			    op.params[i].value.b != 0xcafef00d)
				report(c, "input value changed", i, 0);
			break;
		case TEEC_MEMREF_TEMP_INPUT:
			used = 0;
			break;
		case TEEC_MEMREF_TEMP_OUTPUT:
		case TEEC_MEMREF_TEMP_INOUT:
			/* Bytes after the size the TA reports must be untouched. */
			used = op.params[i].tmpref.size;
			if (res != TEEC_SUCCESS && res != TEEC_ERROR_SHORT_BUFFER)
				used = 0;
			if (used > BUF_SIZE)
				used = BUF_SIZE;
			break;
		default:
			break;
		}
		for (j = used; j < BUF_SIZE; j++)
			if (buf[i][j] != CANARY) {
				report(c, "buffer written past its size", i, 0);
				break;
			}
		/* A failed call returns no data. */
		if (res != TEEC_SUCCESS && res != TEEC_ERROR_SHORT_BUFFER) {
			if (c->type[i] == TEEC_MEMREF_TEMP_OUTPUT ||
			    c->type[i] == TEEC_MEMREF_TEMP_INOUT)
				for (j = 0; j < BUF_SIZE; j++)
					if (buf[i][j] != CANARY) {
						report(c, "failed call wrote data", i, 0);
						break;
					}
			/* OP-TEE zeroes output values before the call; anything
			 * else would be data. */
			if (c->type[i] == TEEC_VALUE_OUTPUT &&
			    !(op.params[i].value.a == 0 && op.params[i].value.b == 0) &&
			    !(op.params[i].value.a == 0xdeadbeef &&
			      op.params[i].value.b == 0xcafef00d))
				report(c, "failed call wrote a value", i, 0);
		}
	}

	if (res == TEEC_SUCCESS || res == TEEC_ERROR_SHORT_BUFFER) {
		/* The sizes the contract gives. */
		if (c->cmd == CMD_GET_PUBKEY && c->type[0] == TEEC_MEMREF_TEMP_OUTPUT) {
			if (op.params[0].tmpref.size != want_size)
				report(c, "public key size", op.params[0].tmpref.size,
				       want_size);
			else if (res == TEEC_SUCCESS && buf[0][0] != 0x04)
				report(c, "public key is not uncompressed", buf[0][0], 4);
		}
		if (c->cmd == CMD_SIGN_DIGEST && c->type[1] == TEEC_MEMREF_TEMP_OUTPUT &&
		    op.params[1].tmpref.size != want_size)
			report(c, "signature size", op.params[1].tmpref.size,
			       want_size);
		if (c->cmd == CMD_GET_INFO && res == TEEC_SUCCESS &&
		    (op.params[0].value.a != IFACE_VERSION ||
		     op.params[0].value.b != 1))
			report(c, "info", op.params[0].value.a, IFACE_VERSION);
		if (c->cmd == CMD_PROVISION && res == TEEC_SUCCESS &&
		    op.params[0].value.a != 1)
			report(c, "provision of an existing key", op.params[0].value.a, 1);
	}
}

/* The one set of parameters the contract defines for CMD. */
static void valid(struct call *c, uint32_t cmd)
{
	memset(c, 0, sizeof(*c));
	c->cmd = cmd;
	switch (cmd) {
	case CMD_GET_INFO:
	case CMD_PROVISION:
		c->type[0] = TEEC_VALUE_OUTPUT;
		break;
	case CMD_GET_PUBKEY:
		c->type[0] = TEEC_MEMREF_TEMP_OUTPUT;
		c->size[0] = 65;
		break;
	case CMD_SIGN_DIGEST:
		c->type[0] = TEEC_MEMREF_TEMP_INPUT;
		c->size[0] = 32;
		c->type[1] = TEEC_MEMREF_TEMP_OUTPUT;
		c->size[1] = 64;
		break;
	}
}

static int same(const struct call *a, const struct call *b)
{
	size_t i;

	for (i = 0; i < 4; i++) {
		if (a->type[i] != b->type[i])
			return 0;
		if (!is_value(a->type[i]) && a->type[i] != TEEC_NONE &&
		    a->size[i] != b->size[i])
			return 0;
	}
	return 1;
}

static long long now_us(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

/*
 * "kv-probe time": how long each step of a signature request takes, in
 * microseconds, to see where the time goes (spec SC-006).
 */
static int timing(void)
{
	TEEC_UUID uuid = TA_KEYVAULT_UUID;
	uint32_t origin = 0;
	long long t0, t_open, t_info, t_pub, t_sign1, t_sign2;
	struct call c;

	t0 = now_us();
	if (TEEC_InitializeContext(NULL, &ctx) != TEEC_SUCCESS ||
	    TEEC_OpenSession(&ctx, &sess, &uuid, TEEC_LOGIN_PUBLIC, NULL, NULL,
			     &origin) != TEEC_SUCCESS) {
		printf("PROBE-FAIL cannot open a session\n");
		return 2;
	}
	t_open = now_us() - t0;

	valid(&c, CMD_GET_INFO);
	t0 = now_us();
	run(&c, TEEC_SUCCESS, 0);
	t_info = now_us() - t0;

	valid(&c, CMD_GET_PUBKEY);
	t0 = now_us();
	run(&c, TEEC_SUCCESS, 65);
	t_pub = now_us() - t0;

	valid(&c, CMD_SIGN_DIGEST);
	t0 = now_us();
	run(&c, TEEC_SUCCESS, 64);
	t_sign1 = now_us() - t0;
	t0 = now_us();
	run(&c, TEEC_SUCCESS, 64);
	t_sign2 = now_us() - t0;

	TEEC_CloseSession(&sess);
	TEEC_FinalizeContext(&ctx);
	printf("TIME open=%lld info=%lld pubkey=%lld sign=%lld sign2=%lld\n",
	       t_open, t_info, t_pub, t_sign1, t_sign2);
	return failures ? 1 : 0;
}

int main(int argc, char **argv)
{
	TEEC_UUID uuid = TA_KEYVAULT_UUID;
	uint32_t origin = 0, cmd;
	TEEC_Result res;
	struct call c, ok;
	size_t a, b, i;

	if (argc == 2 && !strcmp(argv[1], "time"))
		return timing();
	res = TEEC_InitializeContext(NULL, &ctx);
	if (res != TEEC_SUCCESS) {
		printf("PROBE-FAIL cannot initialize the context: 0x%x\n",
		       (unsigned int)res);
		return 2;
	}
	res = TEEC_OpenSession(&ctx, &sess, &uuid, TEEC_LOGIN_PUBLIC, NULL,
			       NULL, &origin);
	if (res != TEEC_SUCCESS) {
		printf("PROBE-FAIL cannot open a session: 0x%x\n",
		       (unsigned int)res);
		TEEC_FinalizeContext(&ctx);
		return 2;
	}

	for (cmd = 0; cmd < 256; cmd++) {
		if (cmd <= CMD_SIGN_DIGEST) {
			valid(&ok, cmd);
			/* The documented call. */
			run(&ok, TEEC_SUCCESS, cmd == CMD_GET_PUBKEY ? 65 : 64);
		}

		/* Every pair of types for parameters 0 and 1, sizes that fit. */
		for (a = 0; a < NTYPES; a++)
			for (b = 0; b < NTYPES; b++) {
				memset(&c, 0, sizeof(c));
				c.cmd = cmd;
				c.type[0] = types[a];
				c.type[1] = types[b];
				c.size[0] = c.size[1] = cmd == CMD_SIGN_DIGEST ? 32 : 65;
				if (c.type[1] == TEEC_MEMREF_TEMP_OUTPUT ||
				    c.type[1] == TEEC_MEMREF_TEMP_INOUT)
					c.size[1] = 64;
				if (cmd <= CMD_SIGN_DIGEST) {
					valid(&ok, cmd);
					if (same(&c, &ok))
						continue;
				}
				run(&c, cmd <= CMD_SIGN_DIGEST ?
				    TEEC_ERROR_BAD_PARAMETERS :
				    TEEC_ERROR_NOT_SUPPORTED, 0);
			}

		/* Parameters 2 and 3 must be NONE, even next to valid ones. */
		for (i = 0; i < NTYPES; i++) {
			if (types[i] == TEEC_NONE)
				continue;
			if (cmd <= CMD_SIGN_DIGEST)
				valid(&c, cmd);
			else {
				memset(&c, 0, sizeof(c));
				c.cmd = cmd;
			}
			c.type[2] = types[i];
			c.size[2] = 16;
			run(&c, cmd <= CMD_SIGN_DIGEST ?
			    TEEC_ERROR_BAD_PARAMETERS : TEEC_ERROR_NOT_SUPPORTED, 0);
			if (cmd <= CMD_SIGN_DIGEST)
				valid(&c, cmd);
			c.type[3] = types[i];
			c.size[3] = 16;
			run(&c, cmd <= CMD_SIGN_DIGEST ?
			    TEEC_ERROR_BAD_PARAMETERS : TEEC_ERROR_NOT_SUPPORTED, 0);
		}
	}

	/* Sizes. */
	valid(&c, CMD_GET_PUBKEY);
	c.size[0] = 64;
	run(&c, TEEC_ERROR_SHORT_BUFFER, 65);
	c.size[0] = 0;
	run(&c, TEEC_ERROR_SHORT_BUFFER, 65);
	c.size[0] = BUF_SIZE;
	run(&c, TEEC_SUCCESS, 65);

	for (i = 0; i <= 64; i++) {
		if (i == 32)
			continue;
		valid(&c, CMD_SIGN_DIGEST);
		c.size[0] = i;
		run(&c, TEEC_ERROR_BAD_PARAMETERS, 0);
	}
	valid(&c, CMD_SIGN_DIGEST);
	c.size[0] = BUF_SIZE;
	run(&c, TEEC_ERROR_BAD_PARAMETERS, 0);
	valid(&c, CMD_SIGN_DIGEST);
	c.size[1] = 63;
	run(&c, TEEC_ERROR_SHORT_BUFFER, 64);
	c.size[1] = 0;
	run(&c, TEEC_ERROR_SHORT_BUFFER, 64);
	c.size[1] = BUF_SIZE;
	run(&c, TEEC_SUCCESS, 64);

	TEEC_CloseSession(&sess);
	TEEC_FinalizeContext(&ctx);

	printf("PROBE calls=%u failures=%u\n", calls, failures);
	return failures ? 1 : 0;
}
