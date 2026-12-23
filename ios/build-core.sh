#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds libsatip and the app core for iOS with Qt for iOS, for the device
# and the simulator.
# Usage: ios/build-core.sh <Qt for iOS folder, e.g. ~/Qt/6.9.2/ios> [build folder]
set -eu
qt=${1:?usage: build-core.sh <Qt for iOS folder> [build folder]}
here=$(cd "$(dirname "$0")" && pwd)
src=$(dirname "$here")
out=${2:-$src/build-ios-core}
host=$(dirname "$qt")/macos

# mpv's headers, from the MPVKit release the app links (LGPL build).
mpv_url=https://github.com/mpvkit/MPVKit/releases/download/1.1.1/Libmpv.xcframework.zip
mpv_sum=260b538f948e077afc1516b44ae3a4849651ceb4ee501392c54108b748398305
if [ ! -f "$out/mpv/include/mpv/client.h" ]; then
    mkdir -p "$out/mpv"
    curl -fsSL -o "$out/mpv/libmpv.zip" "$mpv_url"
    echo "$mpv_sum  $out/mpv/libmpv.zip" | shasum -a 256 -c - >/dev/null
    unzip -q -o "$out/mpv/libmpv.zip" -d "$out/mpv"
    mkdir -p "$out/mpv/include"
    cp -R "$out/mpv/Libmpv.xcframework/ios-arm64/Libmpv.framework/Headers/mpv" "$out/mpv/include/"
    rm -rf "$out/mpv/libmpv.zip" "$out/mpv/Libmpv.xcframework"
fi

# Qt's iOS kit has arm64 for devices and x86_64 for the simulator.
for target in device:iphoneos:arm64 simulator:iphonesimulator:x86_64; do
    name=${target%%:*}
    rest=${target#*:}
    sysroot=${rest%%:*}
    arch=${rest#*:}
    "$qt/bin/qt-cmake" -S "$src" -B "$out/$name" -G "Unix Makefiles" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_SYSROOT="$sysroot" -DCMAKE_OSX_ARCHITECTURES="$arch" \
        -DQT_HOST_PATH="$host" \
        -DSATIP_BUILD_CLI=OFF -DSATIP_BUILD_TESTS=OFF \
        -DMPV_INCLUDE_DIR="$out/mpv/include" >/dev/null
    cmake --build "$out/$name" -j "$(sysctl -n hw.ncpu)" --target qsatip_bridge

    # Everything the bridge needs, as listed on the link line of a test
    # program: our libraries, Qt's static frameworks and plugins, and their
    # plugin objects. System frameworks go to a file for Xcode.
    bridge="$out/$name/ios/Bridge"
    libs=""
    flags=""
    prev=""
    for word in $(cat "$bridge/CMakeFiles/qsatip_bridge_deps.dir/link.txt"); do
        if [ "$prev" = "-framework" ]; then
            flags="$flags -framework:$word"
        else
            case "$word" in
                CMakeFiles/*) ;;
                *.a|*.o|*.framework/*) libs="$libs $(cd "$bridge" && cd "$(dirname "$word")" && pwd)/$(basename "$word")" ;;
                -l*) flags="$flags $word" ;;
            esac
        fi
        prev=$word
    done
    libs=$(printf '%s\n' $libs | awk '!seen[$0]++')
    libtool -static -arch_only "$arch" -no_warning_for_no_symbols -o "$out/$name/libqsatip.a" $libs 2>&1 \
        | grep -v "same member name" || true
    echo "$flags" | tr ' ' '\n' | awk 'NF && !seen[$0]++' | tr ':' ' ' | paste -sd ' ' - > "$out/linker-flags.txt"
done

# One xcframework for Xcode, imported in Swift as QSatipCore.
headers="$out/headers"
rm -rf "$headers" "$out/QSatipCore.xcframework"
mkdir -p "$headers"
cp "$here/Bridge/QSatipBridge.h" "$headers/"
cat > "$headers/module.modulemap" <<'MAP'
module QSatipCore {
    header "QSatipBridge.h"
    requires cplusplus
    export *
}
MAP
xcodebuild -create-xcframework \
    -library "$out/device/libqsatip.a" -headers "$headers" \
    -library "$out/simulator/libqsatip.a" -headers "$headers" \
    -output "$out/QSatipCore.xcframework" >/dev/null
echo "$out/QSatipCore.xcframework"
echo "Other linker flags: $(cat "$out/linker-flags.txt")"
