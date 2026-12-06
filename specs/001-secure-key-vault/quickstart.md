# Quickstart: validating the Secure Key Vault

Validation guide for each release. Commands run on the host from the repository root;
`dev#` lines run in the QEMU Linux shell. Interface details are in [contracts/](contracts/).

## Prerequisites

- Docker, ~15 GB free disk.
- `git submodule update --init --recursive --depth 1`
- Build: `./bsp/dock make -C bsp`
- First device: `./bsp/dock ./bsp/scripts/provision-device.sh` (device secret, data disk,
  NV counter sector; B4/B5).

Automated version of everything below: `./bsp/dock make -C bsp test` (all releases) or
`REPEAT=10` for the release gate (SC-007).

## B3: platform services (R4)

```sh
./bsp/dock make -C bsp run
dev# cat /sys/bus/platform/devices/firmware:skv-platform/abi_version       # 1.0
dev# cat /sys/bus/platform/devices/firmware:skv-platform/firmware_version  # matches bsp/VERSION
dev# cat /sys/bus/platform/devices/firmware:skv-platform/platform_id       # QEMU rev 1
dev# echo 0x82000099 > /sys/kernel/debug/skv_platform/raw_call
dev# cat /sys/kernel/debug/skv_platform/raw_call                            # w0=0xffffffff
```

Expected: values match [sip-smc-abi.md](contracts/sip-smc-abi.md); system keeps running.

## B4: sign and verify (R2)

```sh
dev# keyvault sign -i /etc/hostname -o /tmp/s.der      # exit 2: no key provisioned
dev# keyvault provision                                # created
dev# keyvault provision                                # exists
dev# keyvault pubkey -o /tmp/pub.pem
dev# echo "hello" > /tmp/data && keyvault sign -i /tmp/data -o /tmp/data.sig
```

Copy `/tmp/pub.pem`, `/tmp/data`, `/tmp/data.sig` to the host (the test harness prints them
as base64 on the console), then on the host:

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
./bsp/dock ./bsp/scripts/gen-test-keys.sh           # bsp/out/test-keys/ (git-ignored)
./bsp/dock make -C bsp TBB=1 run                     # boots to shell
./bsp/dock make -C bsp TBB=1 test-tamper             # BL2/BL31/BL32/BL33 each modified -> boot stops
./bsp/dock make -C bsp TBB=1 test-rollback           # lower security version after newer -> boot stops
```

Expected console patterns: authentication failure messages from BL1/BL2 naming the image;
no `Linux version` line in failing runs.

## B6: release (R6)

- Push a change → CI builds and runs the full suite; a failing check blocks the merge.
- Tag `vX.Y.Z` → release with flash image, kernel, rootfs, logs, and `docs/releases/vX.Y.Z.md`.
- From a clean checkout of the tag, the Prerequisites commands rebuild it and `make -C bsp
  test` passes.
