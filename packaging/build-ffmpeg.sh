#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds FFmpeg for the desktop app from its released source: LGPL, with
# only what DVB and the app's recordings need.
# Usage: packaging/build-ffmpeg.sh <install folder>
# On Windows it runs in an MSYS2 shell with the MSVC compiler on the PATH.
set -eu
prefix=${1:?usage: build-ffmpeg.sh <install folder>}
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)

# Checked against its signature by the FFmpeg release key FCF986EA15E6E293A5644F10B4322F04D67658D8.
ffmpeg=ffmpeg-9.1
ffmpeg_sha256=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433

sha256() { if command -v shasum >/dev/null; then shasum -a 256 "$@"; else sha256sum "$@"; fi; }

stamp=$prefix/.$ffmpeg-$(sed -n '/^case \$(uname/,/>\/dev\/null/p' "$0" | sha256 | cut -c1-12)
[ -f "$stamp" ] && exit 0

work=$prefix/build
mkdir -p "$work"
if [ ! -f "$work/$ffmpeg.tar.xz" ]; then
    curl -fsSL -o "$work/$ffmpeg.tar.xz.part" "https://ffmpeg.org/releases/$ffmpeg.tar.xz"
    mv "$work/$ffmpeg.tar.xz.part" "$work/$ffmpeg.tar.xz"
fi
echo "$ffmpeg_sha256  $work/$ffmpeg.tar.xz" | sha256 -c - >/dev/null || {
    echo "checksum mismatch: $work/$ffmpeg.tar.xz" >&2
    exit 1
}
rm -rf "$work/$ffmpeg"
tar -xJf "$work/$ffmpeg.tar.xz" -C "$work"

# The system's hardware decoders, where FFmpeg can use them without
# anything GPL.
case $(uname -s) in
Darwin) hw="--enable-videotoolbox --enable-hwaccel=h264_videotoolbox,hevc_videotoolbox,mpeg2_videotoolbox" ;;
MINGW* | MSYS*) hw="--toolchain=msvc --enable-d3d11va --enable-dxva2 --enable-hwaccel=h264_d3d11va,hevc_d3d11va,mpeg2_d3d11va,h264_dxva2,hevc_dxva2,mpeg2_dxva2" ;;
*) hw="--enable-vaapi --enable-hwaccel=h264_vaapi,hevc_vaapi,mpeg2_vaapi" ;;
esac

cd "$work/$ffmpeg"
./configure --prefix="$prefix" \
    --enable-shared --disable-static --enable-pic \
    --disable-programs --disable-doc --disable-debug --disable-autodetect \
    --disable-everything $hw \
    --enable-protocol=file \
    --enable-demuxer=mpegts \
    --enable-parser=h264,hevc,mpegvideo,mpegaudio,ac3,aac,aac_latm,dvbsub \
    --enable-decoder=h264,hevc,mpeg2video,mp2,mp2float,mp3,mp3float,ac3,eac3,aac,aac_latm,dvbsub \
    --enable-filter=buffer,buffersink,bwdif,scale,format \
    --enable-bsf=extract_extradata,h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc \
    --enable-muxer=mp4 --enable-encoder=aac \
    --enable-swresample --enable-swscale --disable-avdevice >/dev/null
make -j "$(getconf _NPROCESSORS_ONLN)" >/dev/null
make install >/dev/null
cd "$prefix"
rm -rf "$work" "$prefix"/.ffmpeg-*
touch "$stamp"
