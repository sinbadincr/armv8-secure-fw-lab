# Contract: `keyvault` CLI v1

Runs on the device (Linux). The user must be allowed to open `/dev/tee0` (group `tee`, or
root).

| Command | Effect | Output | Exit code |
|---------|--------|--------|-----------|
| `keyvault provision` | create the device key if absent | `created` or `exists` on stdout | 0 |
| `keyvault status` | report key state and versions | `key: present\|absent`, `ta-interface: 1.0`, `cli: 1.0.0` | 0 |
| `keyvault pubkey [-o FILE] [--der]` | export public key | PEM (default) or DER to FILE/stdout | 0 |
| `keyvault sign -i FILE -o SIGFILE` | sign FILE (`-` = stdin) | DER signature to SIGFILE | 0 |
| `keyvault --version` | print CLI version | `keyvault 1.0.0` | 0 |

## Errors

Messages go to stderr as `keyvault: <kv_strerror text>`.

| Exit | Meaning |
|------|---------|
| 1 | usage error |
| 2 | no key provisioned |
| 3 | integrity error (stored key altered or from another device) |
| 4 | storage unavailable |
| 5 | TEE unavailable or busy |
| 6 | I/O error on input/output file |
| 70 | internal error |

Exit 3 can come from any command that reaches the TA, and only once: the corrupt key data
is deleted, so the next command behaves as on a device without a key (`sign` and `pubkey`
exit 2). `provision` then creates a new key with a different public key.

## Host verification (documented in quickstart)

```sh
openssl dgst -sha256 -verify pub.pem -signature data.sig data
```

## Versioning

Commands, options, exit codes, and output formats above are the interface. Adding a command
or option → minor; changing an existing one → major.
