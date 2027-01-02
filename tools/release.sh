#!/bin/bash
# release.sh <halo3 | odst | mythic | essentials> <notes.md> [--publish]: a release of one game. It makes a draft with its program and pushes its
# tag; .github/workflows/release.yml then checks it, adds the other files and publishes it. Without --publish it only checks.
# Each game has its own version, <GAME>_VERSION in <game>/CMakeLists.txt, and its own tags: v<version> for Halo 3, odst-v<version>,
# mythic-v<version>, essentials-v<version>. Raise the version, build and push `switch` first.
set -euo pipefail
cd "$(dirname "$0")/.."
repo=nx-mod/halo3-nx
usage="usage: tools/release.sh <halo3 | odst | mythic | essentials> <notes.md> [--publish]"
game=${1:?$usage}
notes=${2:?$usage}
case $game in
    halo3) title="Halo 3" prefix=v nro=halo3/out/lto/halo3.nro ;;
    odst) title="Halo 3: ODST" prefix=odst-v nro=odst/out/nx/odst.nro ;;
    mythic) title="Halo 3: Mythic" prefix=mythic-v nro=mythic/out/nx/mythic.nro ;;
    essentials) title="Halo 3 Essentials" prefix=essentials-v nro=essentials/out/nx/essentials.nro ;;
    *) echo "$usage" >&2; exit 1 ;;
esac
version=$(sed -n "s/^set(${game^^}_VERSION \"\(.*\)\")\$/\1/p" "$game/CMakeLists.txt")
tag=$prefix$version
fail() { echo "release: $*" >&2; exit 1; }

[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "no version in $game/CMakeLists.txt"
[ -s "$notes" ] || fail "no notes in $notes"
# The updater shows the "## New" section: 1 to 20 items of one line each.
new=$(sed -n '/^## New/,/^## /{/^## /d;/^$/d;p}' "$notes")
[ -n "$new" ] && [ "$(wc -l <<< "$new")" -le 20 ] && ! grep -qvE '^- .{1,74}$' <<< "$new" ||
    fail "the \"## New\" section of $notes must be 1 to 20 items of up to 74 characters"
[ -s "$nro" ] || fail "$nro is not built"
grep -qaF "You have v$version." "$nro" || fail "$nro is not version $version: build it again"
# Halo 3's links go to the latest release; the other games' have the version in them.
[ "$game" = halo3 ] || ! grep -oE "releases/tag/$prefix[0-9.]+" README.md | grep -qvx "releases/tag/$tag" ||
    fail "README.md links to another version of $game: change it to $tag and push"
git diff --quiet HEAD -- . ':!sdk' || fail "there are changes that are not committed"
commit=$(git rev-parse HEAD)
[ "$(git ls-remote "https://github.com/$repo" refs/heads/switch | cut -f1)" = "$commit" ] || fail "switch on GitHub is not $commit: push first"
[ -z "$(git ls-remote "https://github.com/$repo" "refs/tags/$tag")" ] || fail "$tag is already on GitHub"

if [ "${3:-}" != --publish ]; then
    echo "$tag is ready: $(sha256sum "$nro" | cut -c1-16)... at $commit. Nothing was published."
    exit 0
fi
gh release create "$tag" -R "$repo" --target "$commit" --title "$title $version" --notes-file "$notes" --draft "$nro"
gh api "repos/$repo/git/refs" -f ref="refs/tags/$tag" -f sha="$commit" --silent
echo "$tag pushed: https://github.com/$repo/actions"
