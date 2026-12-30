#!/bin/bash
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Writes appcast.xml for a notarized dmg, signed with the Sparkle key from the
# keychain. Upload both to the release.
#
# packaging/macos/appcast.sh sparkle-folder qsatip-1.2.0-macos-apple-silicon.dmg [notes.md]
# The Sparkle folder is the unpacked release of Sparkle, with bin/generate_appcast.
# SPARKLE_KEY_FILE names a key file to use instead of the keychain.
set -euo pipefail

sparkle=$1
dmg=$2
notes=${3:-}
name=$(basename "$dmg" .dmg)
version=$(echo "$name" | sed -nE 's/^qsatip-([0-9.]+)-.*/\1/p')
if [ -z "$version" ]; then
    echo "No version in the name of $dmg" >&2
    exit 1
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cp "$dmg" "$work/"
if [ -n "$notes" ]; then
    cp "$notes" "$work/$name.md"
fi
"$sparkle/bin/generate_appcast" ${SPARKLE_KEY_FILE:+--ed-key-file "$SPARKLE_KEY_FILE"} \
    --embed-release-notes \
    --link https://github.com/issue/qsatip \
    --download-url-prefix "https://github.com/issue/qsatip/releases/download/v$version/" \
    "$work"
if ! grep -q "<sparkle:shortVersionString>$version<" "$work/appcast.xml" || ! grep -q edSignature "$work/appcast.xml"; then
    echo "The appcast has no signed entry for $version" >&2
    exit 1
fi
cp "$work/appcast.xml" "$(dirname "$dmg")/appcast.xml"
