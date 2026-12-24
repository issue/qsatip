#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds libsatip and the app core for iOS with Qt for iOS, for the device
# and the simulator.
# Usage: ios/build-core.sh <Qt folder, e.g. ~/Qt/6.12.1> [build folder]
set -eu
qt=${1:?usage: build-core.sh <Qt folder> [build folder]}
here=$(cd "$(dirname "$0")" && pwd)
src=$(dirname "$here")
out=${2:-$src/build-ios-core}
host=$qt/macos

# FFmpeg's headers for the shared player, from the MPVKit release the
# app links (LGPL build).
ffmpeg_base=https://github.com/mpvkit/MPVKit/releases/download/1.1.1
ffmpeg_libs="
avcodec e597b100ea857e45dacad62672009a6370b0964ce1c39d0af79863708934b985
avfilter aebc37aa113344c4f153614e6f54ca605343b936f56dde4caaa4179be21a5091
avformat 1cfb7753d4b22a6e16ad25e575a3ad1d6c8198bd853d5b91e41e356bd35551f9
avutil 116a9a04bd6b5ff806bf81bfbf9522d9574a22fe734f79b9091afc1ae3c41e36
swresample 5bce241b231e006c31abb3023082b7b7474f8201bb126dfa93fc929ddf3aaef4
swscale d81d4604a1020d4748e348d5316b4ab94efa04dced90a20fdd82a31ec99cd197
"
echo "$ffmpeg_libs" | while read -r lib sum; do
    [ -n "$lib" ] || continue
    [ -f "$out/ffmpeg/include/lib$lib/version.h" ] && continue
    name=Lib$lib
    mkdir -p "$out/ffmpeg/include"
    curl -fsSL -o "$out/ffmpeg/$name.zip" "$ffmpeg_base/$name.xcframework.zip"
    echo "$sum  $out/ffmpeg/$name.zip" | shasum -a 256 -c - >/dev/null
    unzip -q -o "$out/ffmpeg/$name.zip" -d "$out/ffmpeg"
    cp -R "$out/ffmpeg/$name.xcframework/ios-arm64/$name.framework/Headers" "$out/ffmpeg/include/lib$lib"
    rm -rf "$out/ffmpeg/$name.zip" "$out/ffmpeg/$name.xcframework"
done

# Qt kit, build folder, SDK and architecture.
for target in ios_device:device:iphoneos:arm64 ios_simulator_arm64:simulator:iphonesimulator:arm64; do
    kit=$qt/${target%%:*}
    rest=${target#*:}
    name=${rest%%:*}
    rest=${rest#*:}
    sysroot=${rest%%:*}
    arch=${rest#*:}
    "$kit/bin/qt-cmake" -S "$src" -B "$out/$name" -G "Unix Makefiles" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_SYSROOT="$sysroot" -DCMAKE_OSX_ARCHITECTURES="$arch" \
        -DQT_HOST_PATH="$host" \
        -DSATIP_BUILD_CLI=OFF -DSATIP_BUILD_TESTS=OFF -DQSATIP_IOS_FFMPEG="$out/ffmpeg/include" >/dev/null
    cmake --build "$out/$name" -j "$(sysctl -n hw.ncpu)" --target qsatip_bridge qsatip_player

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
cp "$src/bridge/QSatipBridge.h" "$src/bridge/TsSource.h" "$src/player/source.h" "$src/player/session.h" \
    "$src/player/sound.h" "$headers/"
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
