#!/bin/bash
# release.sh <notes.md> [--publish]: a release of the program in halo3/out/lto. It makes a draft with halo3.nro and pushes the
# tag v<version>; .github/workflows/release.yml then checks it, adds the other files and publishes it.
# Without --publish it only checks. The version is HALO3_VERSION in halo3/CMakeLists.txt: raise it, build and push `switch`
# first.
set -euo pipefail
cd "$(dirname "$0")/.."
repo=nx-mod/halo3-nx
notes=${1:?usage: tools/release.sh <notes.md> [--publish]}
version=$(sed -n 's/^set(HALO3_VERSION "\(.*\)")$/\1/p' halo3/CMakeLists.txt)
tag=v$version
nro=halo3/out/lto/halo3.nro
fail() { echo "release: $*" >&2; exit 1; }

[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "no version in halo3/CMakeLists.txt"
[ -s "$notes" ] || fail "no notes in $notes"
# The updater shows the "## New" section: 1 to 20 items of one line each.
new=$(sed -n '/^## New/,/^## /{/^## /d;/^$/d;p}' "$notes")
[ -n "$new" ] && [ "$(wc -l <<< "$new")" -le 20 ] && ! grep -qvE '^- .{1,74}$' <<< "$new" ||
    fail "the \"## New\" section of $notes must be 1 to 20 items of up to 74 characters"
[ -s "$nro" ] || fail "$nro is not built"
grep -qaF "You have v$version." "$nro" || fail "$nro is not version $version: build it again"
git diff --quiet HEAD -- . ':!sdk' || fail "there are changes that are not committed"
commit=$(git rev-parse HEAD)
[ "$(git ls-remote "https://github.com/$repo" refs/heads/switch | cut -f1)" = "$commit" ] || fail "switch on GitHub is not $commit: push first"
[ -z "$(git ls-remote "https://github.com/$repo" "refs/tags/$tag")" ] || fail "$tag is already on GitHub"

if [ "${2:-}" != --publish ]; then
    echo "$tag is ready: $(sha256sum "$nro" | cut -c1-16)... at $commit. Nothing was published."
    exit 0
fi
gh release create "$tag" -R "$repo" --target "$commit" --title "Halo 3 $version" --notes-file "$notes" --draft "$nro"
gh api "repos/$repo/git/refs" -f ref="refs/tags/$tag" -f sha="$commit" --silent
echo "$tag pushed: https://github.com/$repo/actions"
