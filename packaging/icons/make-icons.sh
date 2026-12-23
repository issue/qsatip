#!/bin/sh
# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Renders the icons from the SVG files. Needs Qt (with QtSvg) and pkg-config;
# the .icns needs macOS (iconutil).
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

c++ -std=c++17 -o "$tmp/render-svg" render-svg.cpp $(pkg-config --cflags --libs Qt6Svg Qt6Gui)
render() { QT_QPA_PLATFORM=offscreen "$tmp/render-svg" "$@"; }

for size in 16 32 48 64 128 256 512 1024; do
    render qsatip.svg $size "qsatip-$size.png"
done
render qsatip-tray.svg 22 qsatip-tray.png
render qsatip-tray.svg 44 qsatip-tray@2x.png

python3 -I make-ico.py qsatip.ico qsatip-16.png qsatip-32.png qsatip-48.png qsatip-256.png

if command -v iconutil >/dev/null; then
    mkdir "$tmp/qsatip.iconset"
    for size in 16 32 128 256 512; do
        cp "qsatip-$size.png" "$tmp/qsatip.iconset/icon_${size}x${size}.png"
        cp "qsatip-$((size * 2)).png" "$tmp/qsatip.iconset/icon_${size}x${size}@2x.png"
    done
    iconutil -c icns -o qsatip.icns "$tmp/qsatip.iconset"
fi
