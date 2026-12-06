# Upstream patches

Changes to upstream components live here as `git format-patch` series. The
submodules under `third_party/` stay at their pinned commits and are never
edited (research R-02).

| Directory   | Upstream                           |
|-------------|------------------------------------|
| `tf-a/`     | `third_party/trusted-firmware-a`   |
| `optee_os/` | `third_party/optee_os`             |
| `linux/`    | `third_party/linux`                |

`bsp/scripts/apply-patches.sh <component>` creates a git worktree of the pinned
commit in `bsp/out/src/<component>`, applies `<component>/*.patch` with
`git am` in file name order, and the build compiles from that worktree. When
the patches or the pinned commit change, the worktree is recreated.

## Adding or changing a patch

1. Build once (or run the script) so that the worktree exists.
2. Edit and commit in `bsp/out/src/<component>`. Follow the upstream coding
   style and commit message format, and sign off (`git commit -s`).
3. Regenerate the whole series from the pinned commit:

   ```sh
   base=$(git -C third_party/<submodule> rev-parse HEAD)
   rm -f bsp/patches/<component>/*.patch
   git -C bsp/out/src/<component> format-patch --zero-commit \
       -o "$PWD/bsp/patches/<component>" "$base"
   ```

4. `./bsp/dock make -C bsp checkpatch test`

The script will not recreate a worktree that has uncommitted or untracked
files. It does discard commits that were not exported with `format-patch` when
the series changes underneath them (it prints the old HEAD so they can be
recovered).
