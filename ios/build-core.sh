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

# FFmpeg for the shared player, from its released source: LGPL, static,
# with only what DVB needs, as packaging/build-ffmpeg.sh builds it for the
# desktop. Checked against its signature by the FFmpeg release key
# FCF986EA15E6E293A5644F10B4322F04D67658D8.
ffmpeg=ffmpeg-9.1
ffmpeg_sha256=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
ffmpeg_stamp=.$ffmpeg-$(sed -n '/\.\/configure --prefix/,/>\/dev\/null/p' "$0" | shasum | cut -c1-12)
mkdir -p "$out/ffmpeg"
for sdk in iphoneos iphonesimulator; do
    prefix=$out/ffmpeg/$sdk
    [ -f "$prefix/$ffmpeg_stamp" ] && continue
    if [ ! -f "$out/ffmpeg/$ffmpeg.tar.xz" ]; then
        curl -fsSL -o "$out/ffmpeg/$ffmpeg.tar.xz.part" "https://ffmpeg.org/releases/$ffmpeg.tar.xz"
        mv "$out/ffmpeg/$ffmpeg.tar.xz.part" "$out/ffmpeg/$ffmpeg.tar.xz"
    fi
    echo "$ffmpeg_sha256  $out/ffmpeg/$ffmpeg.tar.xz" | shasum -a 256 -c - >/dev/null
    if [ "$sdk" = iphoneos ]; then target=arm64-apple-ios18.0; else target=arm64-apple-ios18.0-simulator; fi
    work=$out/ffmpeg/build-$sdk
    rm -rf "$work" "$prefix"
    mkdir -p "$work"
    tar -xJf "$out/ffmpeg/$ffmpeg.tar.xz" -C "$work"
    (
        cd "$work/$ffmpeg"
        ./configure --prefix="$prefix" \
            --enable-cross-compile --target-os=darwin --arch=aarch64 \
            --cc="xcrun -sdk $sdk clang" --sysroot="$(xcrun -sdk $sdk --show-sdk-path)" \
            --extra-cflags="-target $target" --extra-ldflags="-target $target" \
            --enable-static --disable-shared --enable-pic \
            --disable-programs --disable-doc --disable-debug --disable-autodetect \
            --disable-everything \
            --enable-videotoolbox --enable-hwaccel=h264_videotoolbox,hevc_videotoolbox,mpeg2_videotoolbox \
            --enable-protocol=file \
            --enable-demuxer=mpegts \
            --enable-parser=h264,hevc,mpegvideo,mpegaudio,ac3,aac,aac_latm,dvbsub \
            --enable-decoder=h264,hevc,mpeg2video,mp2,mp2float,mp3,mp3float,ac3,eac3,aac,aac_latm,dvbsub \
            --enable-filter=buffer,buffersink,bwdif,scale,format \
            --enable-bsf=extract_extradata,h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc \
            --enable-muxer=mp4 --enable-encoder=aac \
            --enable-swresample --enable-swscale --disable-avdevice >/dev/null
        make -j "$(sysctl -n hw.ncpu)" >/dev/null
        make install >/dev/null
    )
    rm -rf "$work"
    touch "$prefix/$ffmpeg_stamp"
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
        -DSATIP_BUILD_CLI=OFF -DSATIP_BUILD_TESTS=OFF -DQSATIP_IOS_FFMPEG="$out/ffmpeg/$sysroot" >/dev/null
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
    "$src/player/sound.h" "$src/player/parts.h" "$src/player/mp4.h" "$headers/"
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
