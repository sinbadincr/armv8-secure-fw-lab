# SPDX-License-Identifier: BSD-2-Clause
# Normal-world part of the Key Vault: libkeyvault, the keyvault command and the
# test helper kv-probe. Built by the Buildroot package (br-ext/package/keyvault),
# which passes the cross compiler and DESTDIR. The TA has its own makefile (ta/).
#
#   make [CC=...] [CFLAGS=...]
#   make DESTDIR=<root> install

CC      ?= gcc
CFLAGS  ?= -O2
WARN    := -Wall -Wextra -Werror
INCS    := -Ita/include -Ilib -Ilib/include
LIBVER  := 1.0
LIBNAME := libkeyvault.so

LIB_SRCS := lib/keyvault.c lib/sha256.c lib/der.c

all: keyvault kv-probe

# Only the kv_* functions are exported.
$(LIBNAME).$(LIBVER): $(LIB_SRCS) lib/include/keyvault.h lib/der.h lib/sha256.h
	$(CC) $(CFLAGS) $(WARN) $(INCS) -fPIC -fvisibility=hidden -shared \
		-Wl,-soname,$(LIBNAME).1 $(LDFLAGS) -o $@ $(LIB_SRCS) -lteec

$(LIBNAME): $(LIBNAME).$(LIBVER)
	ln -sf $< $@

# The command links its own copy of SHA-256 to hash the input in chunks.
keyvault: cli/keyvault.c lib/sha256.c $(LIBNAME)
	$(CC) $(CFLAGS) $(WARN) $(INCS) $(LDFLAGS) -o $@ cli/keyvault.c \
		lib/sha256.c -L. -lkeyvault -Wl,-rpath-link,.

# Test helper (T015): talks to the TA directly, so it needs libteec only.
kv-probe: cli/kv-probe.c
	$(CC) $(CFLAGS) $(WARN) $(INCS) $(LDFLAGS) -o $@ cli/kv-probe.c -lteec

install: all
	install -d $(DESTDIR)/usr/lib $(DESTDIR)/usr/bin \
		$(DESTDIR)/usr/libexec/keyvault
	install -m 0755 $(LIBNAME).$(LIBVER) $(DESTDIR)/usr/lib/
	ln -sf $(LIBNAME).$(LIBVER) $(DESTDIR)/usr/lib/$(LIBNAME).1
	install -m 0755 keyvault $(DESTDIR)/usr/bin/
	install -m 0755 kv-probe $(DESTDIR)/usr/libexec/keyvault/

clean:
	rm -f $(LIBNAME) $(LIBNAME).$(LIBVER) keyvault kv-probe

.PHONY: all install clean
