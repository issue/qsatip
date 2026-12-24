#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Takes the App Store screenshots in the simulators, with the app's invented
# demo content. Run build-core.sh first. Usage:
#   ios/screenshots.sh [output folder]
# APPEARANCE=dark takes them in dark mode.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$here/../build-ios-screenshots}
build=$here/../build-ios-sim
devices="iPhone 16 Pro Max|iPad Pro 13-inch (M4)"
screens="channels player guide recordings scan"
app_id=io.github.issue.qsatip

(cd "$here" && xcodegen generate -q)
xcodebuild -project "$here/qsatip.xcodeproj" -scheme qsatip -configuration Debug \
    -destination 'generic/platform=iOS Simulator' -derivedDataPath "$build" -quiet build
app=$build/Build/Products/Debug-iphonesimulator/qsatip.app

echo "$devices" | tr '|' '\n' | while read -r name; do
    udid=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
name = sys.argv[1]
for runtime, devices in sorted(json.load(sys.stdin)["devices"].items(), reverse=True):
    for d in devices:
        if d["name"] == name:
            print(d["udid"]); sys.exit()
' "$name")
    [ -n "$udid" ] || { echo "no simulator called $name" >&2; exit 1; }
    folder=$out/$(echo "$name" | tr -cd 'A-Za-z0-9')
    mkdir -p "$folder"

    xcrun simctl boot "$udid" 2>/dev/null || true
    xcrun simctl bootstatus "$udid" -b > /dev/null
    xcrun simctl ui "$udid" appearance "${APPEARANCE:-light}"
    xcrun simctl status_bar "$udid" override --time 9:41 --dataNetwork wifi --wifiBars 3 \
        --cellularMode active --cellularBars 4 --batteryState charged --batteryLevel 100
    xcrun simctl install "$udid" "$app"

    n=1
    for screen in $screens; do
        xcrun simctl launch --terminate-running-process "$udid" "$app_id" -demo -demoScreen "$screen" > /dev/null
        sleep 4
        xcrun simctl io "$udid" screenshot --type png "$folder/$n-$screen.png" > /dev/null 2>&1
        echo "$folder/$n-$screen.png"
        n=$((n + 1))
    done

    xcrun simctl terminate "$udid" "$app_id" || true
    xcrun simctl status_bar "$udid" clear
    xcrun simctl shutdown "$udid"
done
