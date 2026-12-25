#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the libraries the app needs besides Qt from their released sources.
# Usage: android/build-deps.sh [build folder]
# Needs ANDROID_NDK_ROOT. ABIS names the ABIs to build, all without it.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(dirname "$here")
out=${1:-$src/build-android}/deps
: "${ANDROID_NDK_ROOT:?set ANDROID_NDK_ROOT}"
api=28

openssl=openssl-3.6.5
openssl_sha256=a2157c2830efdec3788939b00c9b0638306d3f0bbb76dc4832ee503bb397df98
# Checked against its signature by the FFmpeg release key FCF986EA15E6E293A5644F10B4322F04D67658D8.
ffmpeg=ffmpeg-9.1
ffmpeg_sha256=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433

toolchain=$(ls -d "$ANDROID_NDK_ROOT"/toolchains/llvm/prebuilt/* | head -1)
mkdir -p "$out/src"

# Downloads $2 to $1 once, and stops if it is not what $3 says.
fetch() {
    if [ ! -f "$1" ]; then
        curl -fsSL -o "$1.part" "$2"
        mv "$1.part" "$1"
    fi
    echo "$3  $1" | shasum -a 256 -c - >/dev/null || {
        echo "checksum mismatch: $1" >&2
        exit 1
    }
}

fetch "$out/src/$openssl.tar.gz" \
    "https://github.com/openssl/openssl/releases/download/$openssl/$openssl.tar.gz" "$openssl_sha256"
fetch "$out/src/$ffmpeg.tar.xz" "https://ffmpeg.org/releases/$ffmpeg.tar.xz" "$ffmpeg_sha256"

# ABI, OpenSSL target, FFmpeg arch, and the compiler's target.
for abi in arm64-v8a:android-arm64:aarch64:aarch64-linux-android armeabi-v7a:android-arm:arm:armv7a-linux-androideabi; do
    name=${abi%%:*}
    case " ${ABIS:-$name} " in
        *" $name "*) ;;
        *) continue ;;
    esac
    rest=${abi#*:}
    target=${rest%%:*}
    rest=${rest#*:}
    arch=${rest%%:*}
    triple=${rest#*:}
    prefix=$out/$name

    # OpenSSL. Qt looks for libssl_3.so and libcrypto_3.so on Android, as the
    # system has a libssl.so of its own.
    if [ ! -f "$prefix/lib/libssl_3.so" ]; then
        rm -rf "$out/build/$name/$openssl"
        mkdir -p "$out/build/$name"
        tar -xzf "$out/src/$openssl.tar.gz" -C "$out/build/$name"
        (
            cd "$out/build/$name/$openssl"
            PATH=$toolchain/bin:$PATH
            export PATH ANDROID_NDK_ROOT
            # OpenSSL picks the compiler for the API level from this define;
            # that compiler defines it too, which only warns.
            ./Configure "$target" -D__ANDROID_API__=$api -Wno-macro-redefined shared no-tests no-docs \
                --prefix="$prefix" --libdir=lib \
                -Wl,-z,max-page-size=16384 >/dev/null
            sed -i.orig -e 's/libcrypto\.so/libcrypto_3.so/g' -e 's/libssl\.so/libssl_3.so/g' \
                -e 's/-lcrypto/-l:libcrypto_3.so/g' Makefile
            make -j "$(getconf _NPROCESSORS_ONLN)" build_libs >/dev/null
            mkdir -p "$prefix/lib"
            cp libssl_3.so libcrypto_3.so "$prefix/lib/"
            cp -R include "$prefix/"
        )
    fi

    # FFmpeg, LGPL: only what DVB and the app's recordings need. The player
    # drives MediaCodec itself; FFmpeg decodes where MediaCodec can't.
    ffmpeg_stamp=$prefix/.$ffmpeg-$(sed -n '/\.\/configure --prefix/,/>\/dev\/null/p' "$0" | shasum | cut -c1-12)
    if [ ! -f "$ffmpeg_stamp" ]; then
        rm -rf "$out/build/$name/$ffmpeg"
        mkdir -p "$out/build/$name"
        tar -xJf "$out/src/$ffmpeg.tar.xz" -C "$out/build/$name"
        (
            cd "$out/build/$name/$ffmpeg"
            ./configure --prefix="$prefix" \
                --target-os=android --arch="$arch" --enable-cross-compile \
                --cc="$toolchain/bin/$triple$api-clang" --cxx="$toolchain/bin/$triple$api-clang++" \
                --ar="$toolchain/bin/llvm-ar" --nm="$toolchain/bin/llvm-nm" \
                --ranlib="$toolchain/bin/llvm-ranlib" --strip="$toolchain/bin/llvm-strip" \
                --extra-ldflags="-Wl,-z,max-page-size=16384" \
                --enable-shared --disable-static --enable-pic \
                --disable-programs --disable-doc --disable-debug --disable-autodetect \
                --disable-everything \
                --enable-protocol=file \
                --enable-demuxer=mpegts \
                --enable-parser=h264,hevc,mpegvideo,mpegaudio,ac3,aac,aac_latm,dvbsub \
                --enable-decoder=h264,hevc,mpeg2video,mp2,mp2float,mp3,mp3float,ac3,eac3,aac,aac_latm,dvbsub \
                --enable-filter=buffer,buffersink,bwdif \
                --enable-bsf=extract_extradata,h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc \
                --enable-muxer=mp4 --enable-encoder=aac \
                --enable-swresample --enable-swscale --disable-avdevice >/dev/null
            make -j "$(getconf _NPROCESSORS_ONLN)" >/dev/null
            make install >/dev/null
        )
        rm -f "$prefix"/.ffmpeg-*
        touch "$ffmpeg_stamp"
    fi
done
echo "$out"
