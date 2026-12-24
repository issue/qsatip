# qsatip

A desktop TV client for SAT>IP servers, for Linux, Windows and macOS.

- Finds servers on the network, or takes an address
- Channel search for satellite, cable and terrestrial, or the server's own channel list
- Programme guide, teletext, timeshift
- Recordings, planned from the guide or started while watching
- Several servers and tuners, with reconnect when a server goes away
- Full screen TV mode, run from the keyboard

The repository also holds `libsatip`, the client library, and `satip-cli`, a command line tool for
discovery, tuning and scans.

## Install

Packages are on the [releases page](https://github.com/issue/qsatip/releases). They are not signed yet:

- **macOS** (15 or later, Apple silicon): right-click the app and choose Open the first time, or allow
  it under System Settings → Privacy & Security.
- **Windows:** in the SmartScreen warning, choose More info → Run anyway.
- **Linux:** make the AppImage executable and run it.

## Build

Needs CMake 3.21, a C++17 compiler, Qt 6.5 or later (6.8 recommended) and FFmpeg 7 or later (its LGPL parts are enough).

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build

The packages use their own small FFmpeg build: `packaging/build-ffmpeg.sh <folder>` builds it (on Windows
in an MSYS2 shell with MSVC on the PATH), and `-DQSATIP_FFMPEG_DIR=<folder>` uses it. Without that, FFmpeg
is found through pkg-config. `SATIP_BUILD_APP`, `SATIP_BUILD_CLI` and `SATIP_BUILD_TESTS` turn the parts on
and off.

### iOS

The iOS app (in `ios/`) is SwiftUI on top of a static build of the app core, which uses Qt for iOS. It
needs Xcode, [XcodeGen](https://github.com/yonaskolb/XcodeGen) and Qt for iOS with its macOS host
build, both of the same version (6.12.1 for the released app).

    ios/build-core.sh ~/Qt/6.12.1
    xcodegen --spec ios/project.yml
    open ios/qsatip.xcodeproj

For a device build, put your team in `ios/Local.xcconfig` as `DEVELOPMENT_TEAM = <team ID>`. FFmpeg and
mpv come from [MPVKit](https://github.com/mpvkit/MPVKit) (its LGPL build), which Xcode fetches.

Qt is linked statically into the app, under the LGPL-3.0. To run the app with a changed Qt, build that
Qt for macOS, for iOS devices and for the arm64 simulator, install the three into one folder as `macos`,
`ios_device` and `ios_simulator_arm64` (the layout of Qt's installer), pass that folder to
`ios/build-core.sh` and build the app again as above. The source of Qt
6.12.1 is at
[download.qt.io](https://download.qt.io/archive/qt/6.12/6.12.1/single/qt-everywhere-src-6.12.1.tar.xz).

## License

Copyright 2026 Baris Altuncay. GPL-3.0-or-later, see [LICENSE](LICENSE).

The iOS app lists every library it contains with its licence under Settings → Licenses.

Tuning data comes from [dtv-scan-tables](https://git.linuxtv.org/dtv-scan-tables.git) (GPL-2.0 and
LGPL-2.1), in `third_party/dtv-scan-tables`. Channel logos are optional and are loaded from
[tv-logos](https://github.com/tv-logo/tv-logos) only when turned on in the settings; they are not part
of this project.
