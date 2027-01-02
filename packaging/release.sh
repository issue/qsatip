#!/bin/bash
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Finishes the draft release that the release workflow made, and publishes it:
# notarizes the dmg, writes the update feeds for macOS and Windows and the
# checksums, uploads them and checks what is on GitHub. It asks before it
# publishes, and can be run again at any point before that.
# Write the release notes in the draft first; the macOS feed has them too.
#
# packaging/release.sh [--dry-run] 1.2.0
# --dry-run uploads and publishes nothing, and takes a published release too.
#
# Needs gh, what macos/notarize.sh needs, and the Sparkle key in the keychain.
# NOTARY_PROFILE names the notarytool profile (qsatip).
# SPARKLE_KEY_FILE names a key file to use instead of the keychain.
set -euo pipefail

dry=
if [ "${1:-}" = --dry-run ]; then
    dry=1
    shift
fi
version=${1:-}
if ! [[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "usage: packaging/release.sh [--dry-run] 1.2.0" >&2
    exit 1
fi
tag=v$version
repo=issue/qsatip
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

say() { printf '\n== %s\n' "$*"; }
fail() { echo "$*" >&2; exit 1; }
sha256() { shasum -a 256 "$1" | cut -d' ' -f1; }

dmg=qsatip-$version-macos-apple-silicon.dmg
exe=qsatip-$version-windows-x64.exe
packages=("qsatip-$version-android-arm32.apk" "qsatip-$version-android-arm64.apk"
    "qsatip-$version-linux-x86_64.AppImage" "$dmg" "$exe")

say "Downloading $tag"
draft=$(gh release view "$tag" --repo "$repo" --json isDraft --jq .isDraft)
if [ "$draft" != true ] && [ -z "$dry" ]; then
    fail "$tag is published already"
fi
mkdir "$work/files"
cd "$work/files"
gh release download "$tag" --repo "$repo" --pattern 'qsatip-*' --pattern SHA256SUMS.txt
for file in "${packages[@]}"; do
    [ -f "$file" ] || fail "$file is missing in the release"
    if grep -qxF "$(sha256 "$file")  $file" SHA256SUMS.txt; then
        echo "ok: $file"
    # From an earlier run that stopped before the checksums.
    elif [ "$file" = "$dmg" ] && xcrun stapler validate -q "$file"; then
        echo "ok: $file, notarized already"
    else
        fail "$file does not match SHA256SUMS.txt"
    fi
done

# The warning from the workflow goes, and the empty lines after it.
gh release view "$tag" --repo "$repo" --json body --jq .body | tr -d '\r' \
    | grep -v '^> \*\*Not ready' | sed '/./,$!d' > "$work/notes.md" || true
[ -s "$work/notes.md" ] || fail "The draft has no release notes"

say "Getting Sparkle's tools"
# The version the app is built with.
url=$(grep -o 'https://github.com/sparkle-project/[^ )]*' "$root/app/CMakeLists.txt")
hash=$(grep -A1 -F "$url" "$root/app/CMakeLists.txt" | sed -nE 's/.*SHA256=([0-9a-f]{64}).*/\1/p')
curl -fsSL -o "$work/sparkle.tar.xz" "$url"
[ "$(sha256 "$work/sparkle.tar.xz")" = "$hash" ] || fail "Wrong checksum: $url"
sparkle=$work/sparkle
mkdir "$sparkle"
tar -xf "$work/sparkle.tar.xz" -C "$sparkle"

# Feeds signed with another key would be refused by every installed app.
if [ -z "${SPARKLE_KEY_FILE:-}" ]; then
    public=$("$sparkle/bin/generate_keys" -p)
    for name in QSATIP_SPARKLE_KEY QSATIP_SIGUPDATE_KEY; do
        built=$(sed -nE "s/.*-D$name=([A-Za-z0-9+\/=]+).*/\1/p" "$root/.github/workflows/release.yml")
        [ "$public" = "$built" ] || fail "The key in the keychain is not the $name of the release build"
    done
fi

say "Signing and notarizing the dmg"
if xcrun stapler validate -q "$dmg"; then
    echo "done already"
else
    "$here/macos/notarize.sh" "$dmg" "$work/$dmg" "${NOTARY_PROFILE:-qsatip}"
    mv "$work/$dmg" "$dmg"
fi
xcrun stapler validate -q "$dmg" || fail "$dmg is not notarized"

say "Writing the update feeds"
"$here/macos/appcast.sh" "$sparkle" "$dmg" "$work/notes.md"
signature=$(sed -nE 's/.*sparkle:edSignature="([^"]+)".*/\1/p' appcast.xml)
"$sparkle/bin/sign_update" ${SPARKLE_KEY_FILE:+--ed-key-file "$SPARKLE_KEY_FILE"} --verify "$dmg" "$signature"
grep -qF "releases/download/$tag/$dmg\"" appcast.xml || fail "appcast.xml has another address for the dmg"
"$here/windows/feed.sh" "$sparkle" "$exe"
shasum -a 256 "${packages[@]}" > SHA256SUMS.txt
cat SHA256SUMS.txt

if [ -n "$dry" ]; then
    say "Dry run: nothing uploaded"
    exit 0
fi

say "Uploading"
# The checksums last, so that they never name a file that isn't there.
gh release upload "$tag" --repo "$repo" --clobber "$dmg" appcast.xml windows.feed windows.feed.sig
gh release upload "$tag" --repo "$repo" --clobber SHA256SUMS.txt

say "Checking the files on GitHub"
gh release view "$tag" --repo "$repo" --json assets --jq '.assets[] | "\(.digest) \(.name)"' > "$work/assets"
for file in "${packages[@]}" appcast.xml windows.feed windows.feed.sig SHA256SUMS.txt; do
    grep -qxF "sha256:$(sha256 "$file") $file" "$work/assets" || fail "$file on GitHub is missing or not the one made here"
    echo "ok: $file"
done

say "Release notes"
cat "$work/notes.md"
echo
read -r -p "Publish QSatIP $version now? [y/N] " answer
if [ "$answer" != y ] && [ "$answer" != Y ]; then
    echo "Still a draft. Run this again to publish it."
    exit 0
fi
gh release edit "$tag" --repo "$repo" --notes-file "$work/notes.md" --draft=false --latest
