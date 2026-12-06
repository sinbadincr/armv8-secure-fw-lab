# Design note: PKCS#11 TA or a Key Vault TA

Spec FR-022 asks why this project has its own Trusted Application when OP-TEE ships
one for PKCS#11. Facts below are from `third_party/optee_os` and
`third_party/optee_client` at 4.11.0; none was exercised on the running system.

## What OP-TEE already has

- A PKCS#11 TA, UUID `fd02c9da-306c-48c7-a49c-bbd827ae86ee`
  (`ta/pkcs11/include/pkcs11_ta.h:12`). It is enabled for this platform
  (`CFG_PKCS11_TA ?= y`, `core/arch/arm/plat-vexpress/conf.mk:201`), so it is built
  into our OP-TEE image.
- A client library `libckteec` (`optee_client/libckteec`), which Buildroot installs in
  our root filesystem (`/usr/lib/libckteec.so.0`).
- Tokens with slots, sessions, PIN login and a persistent token database
  (`ta/pkcs11/src/pkcs11_token.c`, `persistent_token.c`), generic objects with
  attributes, and many mechanisms (the source has `processing_ec.c`, `processing_rsa.c`,
  `processing_symm.c`).

## What the Key Vault is

One ECDSA P-256 key per device, four TA commands (info, provision, public key, sign a
digest), a small C library and a command that prints PEM and DER. See
[../KEYVAULT_API.md](../KEYVAULT_API.md).

## Comparison

| | PKCS#11 TA | Key Vault TA |
|---|-----------|--------------|
| Interface | Cryptoki: tokens, slots, sessions, objects, attributes, mechanisms; the client side is `libckteec` plus a PKCS#11 module loaded by the application | Four commands, one library, one command line tool |
| Keys | Any number, of several types, created, found and destroyed by the client | Exactly one, created once (FR-009) |
| Access control | PIN and session login. Anyone who can reach the TA can use it as the PIN allows | None beyond who can open `/dev/tee0` (spec assumption), documented in the threat model |
| What a caller can ask | A large surface, including attribute handling and object import | Nothing except the public key and a signature |
| Code size to review | Large; written to implement the standard | Hundreds of lines in the TA |
| Fit for a lab | Standard API, works with existing PKCS#11 tools | Easy to read, test fully and document, which is the aim of Part B |

## Decision

Build the Key Vault as a separate TA, as the spec requires.

- **Why:** the lab teaches the whole path (storage, TA interface, library, CLI, tests,
  threat model). A four-command TA can be read in one sitting, tested for every
  request it accepts and rejects (the export sweep of T015 covers all command IDs),
  and its interface can be written down and versioned before the code (constitution
  Principle II). The PKCS#11 interface is large, and the project would document and
  test the standard rather than its own design.
- **Rejected: use the PKCS#11 TA directly.** It would work for a signing key and gives
  PKCS#11 tools for free, but the surface to document and test is much larger than
  one signing key needs, and the exactly-one-key rule (FR-009) would be a convention
  of the client, not something the TA enforces.
- **Cost:** no standard interface. An application written for PKCS#11 cannot use the
  Key Vault unless someone writes an adapter. Both TAs run side by side; they use
  different UUIDs and separate storage.

## What this does not claim

- That the PKCS#11 TA is less secure. It is not assessed here.
- That the Key Vault is more secure: both depend on the same OP-TEE storage, the same
  hardware unique key and the same TA signing key (threat model T4, T5).
