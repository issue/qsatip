#!/bin/bash
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Writes windows.feed and windows.feed.sig for an installer, signed with the
# Sparkle key from the keychain. Upload them to the release with the installer.
#
# packaging/windows/feed.sh sparkle-folder qsatip-1.2.0-windows-x64.exe
# SPARKLE_KEY_FILE names a key file to use instead of the keychain.
set -euo pipefail

sign=$1/bin/sign_update
installer=$2
name=$(basename "$installer")
version=$(echo "$name" | sed -nE 's/^qsatip-([0-9.]+)-windows-x64\.exe$/\1/p')
if [ -z "$version" ]; then
    echo "No version in the name of $installer" >&2
    exit 1
fi
key=(${SPARKLE_KEY_FILE:+--ed-key-file "$SPARKLE_KEY_FILE"})
feed=$(dirname "$installer")/windows.feed

cat > "$feed" <<END
sigupdate 1
app qsatip
version $version
file $name
size $(wc -c < "$installer" | tr -d ' ')
sha512 $(shasum -a 512 "$installer" | cut -d' ' -f1)
END
"$sign" ${key[@]+"${key[@]}"} -p "$feed" > "$feed.sig"
"$sign" ${key[@]+"${key[@]}"} --verify "$feed" "$(cat "$feed.sig")"
