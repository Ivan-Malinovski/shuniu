#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Offline, source only. Never flash, sign, tag or publish.
set -euo pipefail
cd "$(dirname "$0")/.."
name=shuniu-v0.1.0
revision=$(git rev-parse --verify HEAD)
clean() {
    [[ $(git rev-parse --verify HEAD) == "$revision" && -z $(git status --porcelain --untracked-files=normal) ]] || {
        echo 'Commit and review the exact candidate before packaging.' >&2; exit 1;
    }
}
clean
export SHUNIU_DEPS=$(realpath -e "${SHUNIU_DEPS:-$PWD/work}")
export CARGO_NET_OFFLINE=true
unset SHUNIU_USB SHUNIU_SERIAL
scratch=$(mktemp -d "$PWD/work/package.XXXXXXXX")
export CARGO_TARGET_DIR="$scratch/target"
trap 'rm -rf -- "$scratch"' EXIT
# A detached checkout pins every check to the same commit, with no local
# profiles, artwork overrides or credentials inherited from the working tree.
git clone --quiet --local --no-checkout . "$scratch/source"
git -C "$scratch/source" checkout --quiet --detach "$revision"
mkdir "$scratch/output"
archive=$name-source.tar.gz
(
    cd "$scratch/source"
    bash tools/release-check.sh
    (cd host && cargo test --locked -j 3 && cargo build --locked --bins -j 3)
    "$CARGO_TARGET_DIR/debug/shuniu-desktop" --self-test
    git archive --prefix="$name/" "$revision" | gzip -n >"$scratch/output/$archive"
    python3 -B tools/verify-source.py "$scratch/output/$archive"
)
(
    cd "$scratch/output"
    printf '%s\n' "$revision" > REVISION
    sha256sum "$archive" > "$archive.sha256"
    sha256sum -c "$archive.sha256"
)
clean
out=$PWD/work/releases/$revision
mkdir -p work/releases
if [[ -e $out ]]; then
    diff -qr "$scratch/output" "$out" || { echo 'Existing release differs; not replacing it.' >&2; exit 1; }
else
    mv -T "$scratch/output" "$out"
fi
printf 'Verified source archive: %s/%s\n' "$out" "$archive"
