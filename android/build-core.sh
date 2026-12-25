#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds libsatip, the app core and its JNI side with Qt for Android, and
# copies them with the Qt libraries they need into the app.
# Usage: android/build-core.sh <Qt folder, e.g. ~/Qt/6.12.1> [build folder]
# Needs ANDROID_SDK_ROOT and ANDROID_NDK_ROOT (the NDK Qt was built with).
set -eu
qt=${1:?usage: build-core.sh <Qt folder> [build folder]}
here=$(cd "$(dirname "$0")" && pwd)
src=$(dirname "$here")
out=${2:-$src/build-android}
: "${ANDROID_SDK_ROOT:?set ANDROID_SDK_ROOT}"
: "${ANDROID_NDK_ROOT:?set ANDROID_NDK_ROOT}"

host=$(uname -s | tr '[:upper:]' '[:lower:]')
case $host in
    darwin) qt_host=$qt/macos ;;
    *) qt_host=$qt/gcc_64 ;;
esac
libcxx_dir=$(ls -d "$ANDROID_NDK_ROOT"/toolchains/llvm/prebuilt/*/sysroot/usr/lib | head -1)
jars=$here/app/libs
# The ABIs that Qt is installed for: 64-bit, and 32-bit for many TVs.
abis=
[ -d "$qt/android_arm64_v8a" ] && abis="$abis arm64-v8a"
[ -d "$qt/android_armv7" ] && abis="$abis armeabi-v7a"
if [ -z "$abis" ]; then
    echo "no Qt for Android in $qt" >&2
    exit 1
fi
ABIS=$abis "$here/build-deps.sh" "$out"
rm -rf "$jars"
mkdir -p "$jars"

# Qt kit, ABI, and the NDK's folder for that ABI.
for abi in android_arm64_v8a:arm64-v8a:aarch64-linux-android android_armv7:armeabi-v7a:arm-linux-androideabi; do
    kit=$qt/${abi%%:*}
    [ -d "$kit" ] || continue
    rest=${abi#*:}
    name=${rest%%:*}
    triple=${rest#*:}
    # Through sh, as the 32-bit Qt can come without the executable bit.
    sh "$kit/bin/qt-cmake" -S "$src" -B "$out/$name" -G "Unix Makefiles" \
        -DCMAKE_BUILD_TYPE=Release \
        -DQT_HOST_PATH="$qt_host" \
        -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
        -DSATIP_BUILD_CLI=OFF -DSATIP_BUILD_TESTS=OFF \
        -DQSATIP_ANDROID_DEPS="$out/deps/$name" >/dev/null
    cmake --build "$out/$name" -j "$(getconf _NPROCESSORS_ONLN)" --target qsatip_jni

    libs=$here/app/src/main/jniLibs/$name
    rm -rf "$libs"
    mkdir -p "$libs"
    cp "$out/$name/android/jni/libqsatip_jni_$name.so" "$libs/"
    for module in Core Network Sql; do
        cp "$kit/lib/libQt6${module}_$name.so" "$libs/"
    done
    cp "$kit/plugins/sqldrivers/libplugins_sqldrivers_qsqlite_$name.so" "$libs/"
    cp "$kit/plugins/tls/libplugins_tls_qopensslbackend_$name.so" "$libs/"
    for lib in ssl_3 crypto_3 avformat avcodec avfilter swscale swresample avutil; do
        cp "$out/deps/$name/lib/lib$lib.so" "$libs/"
    done
    cp "$libcxx_dir/$triple/libc++_shared.so" "$libs/"
    # Qt's Java side is the same for every ABI.
    cp "$kit/jar/Qt6Android.jar" "$kit/jar/Qt6AndroidNetwork.jar" "$jars/"
done
echo "$here/app/src/main/jniLibs"
