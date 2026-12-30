#!/bin/bash
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Signs the app in a dmg from the release build and has Apple notarize it.
# Needs a "Developer ID Application" certificate in the keychain and a profile
# from "xcrun notarytool store-credentials".
#
# packaging/macos/notarize.sh in.dmg out.dmg [profile]
# Without a profile it only signs.
set -euo pipefail

in=$1
out=$2
profile=${3:-}
identity=${CODESIGN_IDENTITY:-Developer ID Application}
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'hdiutil detach "$work/in" -quiet 2>/dev/null || true; rm -rf "$work"' EXIT

mkdir "$work/in" "$work/dmg"
hdiutil attach "$in" -nobrowse -readonly -quiet -mountpoint "$work/in"
ditto "$work/in/qsatip.app" "$work/dmg/qsatip.app"
cp "$work/in/LICENSE" "$work/dmg/"
ln -s /Applications "$work/dmg/Applications"
hdiutil detach "$work/in" -quiet

app=$work/dmg/qsatip.app
sign() { codesign --force --timestamp --options runtime --sign "$identity" "$@"; }

# From the inside out: libraries and plugins, Sparkle's helpers, frameworks, then the app.
find "$app" -type f \( -name '*.dylib' -o -name '*.so' \) -print0 | while IFS= read -r -d '' lib; do
    sign "$lib"
done
sparkle=$app/Contents/Frameworks/Sparkle.framework/Versions/B
if [ -d "$sparkle" ]; then
    for helper in "$sparkle"/XPCServices/*.xpc "$sparkle/Autoupdate" "$sparkle/Updater.app"; do
        sign --preserve-metadata=entitlements "$helper"
    done
fi
find "$app/Contents/Frameworks" -maxdepth 1 -name '*.framework' -print0 | while IFS= read -r -d '' framework; do
    sign "$framework"
done
sign --entitlements "$here/entitlements.plist" "$app"
codesign --verify --deep --strict "$app"

rm -f "$out"
hdiutil create -quiet -volname QSatIP -srcfolder "$work/dmg" -format UDBZ "$out"
codesign --timestamp --sign "$identity" "$out"

if [ -n "$profile" ]; then
    xcrun notarytool submit "$out" --keychain-profile "$profile" --wait
    xcrun stapler staple "$out"
    spctl --assess --type open --context context:primary-signature --verbose "$out"
fi
