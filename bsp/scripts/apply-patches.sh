#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Prepare the source tree of a patched upstream component (research R-02):
# a git worktree of the pinned submodule commit in bsp/out/src/<component>,
# with bsp/patches/<component>/*.patch applied by "git am". third_party/ is
# never modified. A stamp next to the worktree records the pinned commit and
# the patch set; the worktree is recreated only when that changes. Nested
# submodules of the component (TF-A has several in contrib/) become worktrees
# of the ones already checked out in third_party/, so nothing is downloaded.
#
# Usage: apply-patches.sh tf-a|optee_os|linux
set -euo pipefail

die() {
	echo "apply-patches: $*" >&2
	exit 1
}

[ $# -eq 1 ] || die "usage: $0 tf-a|optee_os|linux"
component=$1
case $component in
tf-a) submodule=trusted-firmware-a ;;
optee_os | linux) submodule=$component ;;
*) die "unknown component '$component'" ;;
esac

repo=$(cd "$(dirname "$0")/../.." && pwd)
upstream=$repo/third_party/$submodule
tree=$repo/bsp/out/src/$component
stamp=$tree.stamp

# An empty submodule directory would make git answer for this repository.
[ -e "$upstream/.git" ] || die "$upstream is empty: run" \
	"git submodule update --init --depth 1 third_party/$submodule"
base=$(git -C "$upstream" rev-parse HEAD)

# populate TREE UPSTREAM: check out in TREE every submodule it records that is
# also checked out in UPSTREAM (the others stay empty, as they are there).
populate() {
	local path commit
	while read -r commit path; do
		[ -e "$2/$path/.git" ] || continue
		git -C "$2/$path" worktree prune
		git -C "$2/$path" worktree add --quiet --detach "$1/$path" "$commit"
		populate "$1/$path" "$2/$path"
	done < <(git -C "$1" ls-files -s |
		awk -F'[ \t]' '$1 == "160000" { print $2, $4 }')
}

shopt -s nullglob
patches=("$repo/bsp/patches/$component"/*.patch)

want=$({
	echo "base $base"
	# Which nested submodules exist, at which commit ("-": not checked out).
	git -C "$upstream" submodule status --recursive | awk '{ print $1, $2 }'
	for p in "${patches[@]}"; do
		echo "$(sha256sum <"$p") ${p##*/}"
	done
} | sha256sum | cut -d' ' -f1)

if [ -e "$tree/.git" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ] &&
	git -C "$tree" rev-parse -q --verify HEAD >/dev/null; then
	exit 0
fi

# Never throw away work that exists only as files in the old worktree.
if [ -e "$tree/.git" ] && git -C "$tree" rev-parse -q --verify HEAD >/dev/null; then
	changes=$(git -C "$tree" status --porcelain)
	[ -z "$changes" ] || die "$tree has uncommitted changes and the patch set" \
		"changed. Commit and export them, or delete the directory."
	echo "apply-patches: $component: replacing worktree" \
		"(old HEAD $(git -C "$tree" rev-parse --short=12 HEAD))"
fi

echo "apply-patches: $component: ${#patches[@]} patch(es) on ${base:0:12}"
rm -rf "$tree" "$stamp"
# Forget the registration of the directory just removed.
git -C "$upstream" worktree prune
mkdir -p "${tree%/*}"
git -C "$upstream" worktree add --quiet --detach "$tree" "$base"

if [ ${#patches[@]} -gt 0 ]; then
	# A fixed committer identity and date give the same commit IDs on every
	# machine; the build container has no git configuration of its own, and
	# "git am --abort" needs an identity too.
	export GIT_COMMITTER_NAME="bsp build" GIT_COMMITTER_EMAIL="build@localhost"
	if ! git -C "$tree" -c commit.gpgsign=false am --quiet \
		--committer-date-is-author-date "${patches[@]}"; then
		git -C "$tree" am --abort || true
		die "$component: the patch series does not apply"
	fi
fi
populate "$tree" "$upstream"

echo "$want" >"$stamp"
