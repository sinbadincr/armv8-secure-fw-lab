# Quickstart: validating the Secure Key Vault

Validation guide for each release. Commands run on the host from the repository root;
`dev#` lines run in the QEMU Linux shell. Interface details are in [contracts/](contracts/).

## Prerequisites

- Docker, ~15 GB free disk.
- `git submodule update --init --recursive --depth 1`
- Build: `./bsp/dock make -C bsp` (secure boot is on by default). The build makes, once,
  the test keys (`bsp/out/test-keys/`), the device secret (`bsp/out/provision/`) and the
  empty data disk (`bsp/out/bin/data.img`); nothing has to be provisioned by hand.
- A **new device** (new secret, empty disk; the old key is gone):
  `./bsp/dock ./bsp/scripts/provision-device.sh --force`. The counters of secure boot go
  back to 0 with `./bsp/dock ./bsp/scripts/provision-device.sh --counters --force`.

Automated version of everything below: `./bsp/dock make -C bsp test` (B1, B3, B4, B5) or
`REPEAT=10 BOOTS=10` for the release gate (SC-007). `make test` replaces the content of the
data disk.

## B3: platform services (R4)

```sh
./bsp/dock make -C bsp run                          # login: root
dev# mount -t debugfs none /sys/kernel/debug                                # once; only the raw_call file needs it
dev# cat /sys/bus/platform/devices/firmware:skv-platform/abi_version       # 1.0
dev# cat /sys/bus/platform/devices/firmware:skv-platform/firmware_version  # matches bsp/VERSION
dev# cat /sys/bus/platform/devices/firmware:skv-platform/platform_id       # QEMU rev 1
dev# echo 82000099 > /sys/kernel/debug/skv_platform/raw_call
dev# cat /sys/kernel/debug/skv_platform/raw_call                            # w0=0xffffffff w1=...
```

Expected: values match [sip-smc-abi.md](contracts/sip-smc-abi.md); system keeps running.

## B4: sign and verify (R2)

```sh
dev# keyvault sign -i /etc/hostname -o /tmp/s.der      # exit 2: no key provisioned (a new device)
dev# keyvault provision                                # created
dev# keyvault provision                                # exists
dev# keyvault pubkey -o /tmp/pub.pem
dev# echo "hello" > /tmp/data && keyvault sign -i /tmp/data -o /tmp/data.sig
```

Copy `/tmp/pub.pem`, `/tmp/data`, `/tmp/data.sig` to the host. By hand, print each with
`base64 /tmp/pub.pem` (and the other two), paste the text into a file on the host and decode
it with `base64 -d`; the test harness does the same automatically. Then on the host:

```sh
openssl dgst -sha256 -verify pub.pem -signature data.sig data   # Verified OK
printf 'x' >> data
openssl dgst -sha256 -verify pub.pem -signature data.sig data   # Verification failure
```

Key export sweep (automated): the test runs every CLI command and option, every TA command
ID 0–255, and wrong parameter types, and checks that each either fails with the documented
error or returns only public data (pubkey, signature, info). No interface can print the
private scalar, so the test checks the outputs against the contracts rather than against the
key itself.

## B4: persistence and binding (R3)

```sh
dev# keyvault pubkey          # note the PEM, then: poweroff
./bsp/dock make -C bsp run
dev# keyvault pubkey          # identical PEM (key read back from the data disk)
```

Clone test (automated in `test_b4.sh`): copy `data.img` to an instance built with another
device secret → `keyvault sign` exits 3 (integrity). Alter data that is read from a TA
storage file → exit 3. In both cases the next `keyvault sign` exits 2: the corrupt data has
been deleted. Run `sign` as the first `keyvault` command of that boot.

## B5: secure boot (R5)

```sh
./bsp/dock make -C bsp run                          # boots to a shell (the test keys are made by the build)
./bsp/dock make -C bsp test TEST_SCRIPTS=$PWD/bsp/scripts/test_b5.sh
```

`test_b5.sh` boots a valid image, then images with one byte changed in BL2, BL31, BL32 and
BL33, an image signed by another root key, and security version N after N+1 (the images
are made by the target `b5-images`, in `bsp/out/b5/`).

Expected console patterns, for example for a changed BL31:
`ERROR:   BL2: BL31 authentication failed`, and for a rollback
`ERROR:   BL1: rollback: security version 1 is lower than the platform's 2`; no
`Linux version` line in failing runs.

## B6: release (R6)

- Push a change → CI builds and runs the full suite; a failing check blocks the merge.
- Tag `vX.Y.Z` → release with flash image, kernel, rootfs, logs, and `docs/releases/vX.Y.Z.md`.
- From a clean checkout of the tag, the Prerequisites commands rebuild it and `make -C bsp
  test` passes.

## Checked

- `make -C bsp test` on the secure boot build: B1, B3, B4 and B5 pass (run by hand from a
  terminal, 2026-12-06).
- SC-005, measured: from powering on a new device to the first verified-able signature
  (boot, `keyvault provision`, `keyvault pubkey`, `keyvault sign`) took 9 seconds of wall
  time, against the 5 minutes allowed; the build is not in that figure.
