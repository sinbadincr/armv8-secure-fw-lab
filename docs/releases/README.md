# Releases

A release is a tag `vMAJOR.MINOR.PATCH` that equals `PRODUCT_VERSION` in `bsp/VERSION`.
The notes of a release are `docs/releases/<tag>.md`; the workflow
[`release.yml`](../../.github/workflows/release.yml) builds the tag from a clean checkout,
runs the gate, and publishes the flash image, `Image`, `rootfs.cpio.gz`, the logs and the
notes.

## Release checklist

1. `bsp/VERSION`: raise `PRODUCT_VERSION`, and `SECURITY_VERSION` when the release must
   not be replaceable by an older one (the counters of secure boot refuse lower
   values and a device never goes back).
2. `docs/releases/<tag>.md`: requirements covered, interface versions, known limitations,
   result of the gate.
3. Interface documents: a changed interface has its version raised
   (`docs/KEYVAULT_API.md`, `docs/SIP_SMC_ABI.md`).
4. `./bsp/dock make -C bsp checkpatch test` passes on the commit to tag.
5. The gate: `./bsp/dock make -C bsp clean test REPEAT=10 BOOTS=10` from a fresh clone
   (`git submodule update --init --recursive --depth 1`), with no failure in the 10 runs.
6. Tag and push: `git tag vX.Y.Z && git push origin vX.Y.Z`. The workflow checks the
   tag against `bsp/VERSION` and that the notes file exists, builds, runs the gate and
   publishes. Check the release page for the images, the logs and the notes.

## The gate and the 6 hours of a hosted runner

One full run of the tests takes about 25 to 35 minutes on a development machine
(`REPEAT=1`, `BOOTS=2`, 20 power cuts), and the gate is ten runs with ten boots in
the persistence check. A GitHub-hosted runner stops a job after 6 hours, and its two
CPUs run the emulator more slowly. If the job does not finish, run the gate locally
(step 5, whose result goes in the notes) and publish from the logs with
`workflow_dispatch` and a lower `repeat`, or use a self-hosted runner. This has not been
tried on a hosted runner.

## Required status check (FR-018)

A failing check must block a change. The job that runs the suite is **`part-b`** of
`.github/workflows/ci.yml`. Making it required is a setting of the repository that only
its owner can change:

1. GitHub, the repository, Settings, Branches (or Rules, Rulesets).
2. Add a rule for `master`: "Require status checks to pass before merging", and select
   `part-b` (it appears after the job has run once). Select `part-a` as well.
3. Record the date here when it is done.

Status: **done**, 2026-12-06, by the repository owner (`part-b` and `part-a` on `master`).
