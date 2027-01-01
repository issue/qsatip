# QSatIP

A TV client for SAT>IP servers, for Linux, Windows and macOS, with apps for iOS, Android and Android TV.

- Finds servers on the network, or takes an address
- Channel search for satellite, cable and terrestrial, or the server's own channel list
- Programme guide, teletext, timeshift
- Recordings, planned from the guide or started while watching; on Android also with the app closed
- Share recordings from the phone, or copy and move them to a USB drive on Android TV, also as MP4
- Several servers and tuners, with reconnect when a server goes away
- Full screen TV mode, run from the keyboard
- DVB and teletext subtitles, hardware decoding

The repository also holds `libsatip`, the client library, and `satip-cli`, a command line tool for
discovery, tuning and scans.

## Install

Packages are on the [releases page](https://github.com/issue/qsatip/releases).

- **macOS** (15 or later, Apple silicon): open the dmg and drag QSatIP to Applications.
- **Windows:** the installer is not signed; in the SmartScreen warning, choose More info → Run anyway.
- **Linux:** make the AppImage executable and run it.
- **Android and Android TV** (9 or later): install the APK; Android asks to allow installs from the browser
  or file manager first. Phones take `arm64`. Many TVs run 32-bit Android and need `arm32`; if one doesn't
  install, take the other.
- **iPhone and iPad** (iOS 18 or later): join the beta on [TestFlight](https://testflight.apple.com/join/TDcg8ya9).
  The app may not find your server by itself yet, as Apple still has to allow the search. Add it by its
  IP address in Settings.

## Build

Needs CMake 3.21, a C++17 compiler, Qt 6.5 or later (6.12 recommended) and FFmpeg 7 or later (its LGPL parts are enough).
The desktop app and the Android app play with the same player, in `player/`, on FFmpeg. On the desktop
the sound goes out through [miniaudio](https://github.com/mackron/miniaudio).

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

For a device build, put your team in `ios/Local.xcconfig` as `DEVELOPMENT_TEAM = <team ID>`. The app has
the player the apps share, with Core Audio for the sound. `ios/build-core.sh` also builds FFmpeg
9.1 from its released source (LGPL, without its GPL parts) and links it statically into the core. To
use a changed FFmpeg, change the script to build it and build the app again as above.

Qt is linked statically into the app, under the LGPL-3.0. To run the app with a changed Qt, build that
Qt for macOS, for iOS devices and for the arm64 simulator, install the three into one folder as `macos`,
`ios_device` and `ios_simulator_arm64` (the layout of Qt's installer), pass that folder to
`ios/build-core.sh` and build the app again as above. The source of Qt
6.12.1 is at
[download.qt.io](https://download.qt.io/archive/qt/6.12/6.12.1/single/qt-everywhere-src-6.12.1.tar.xz).

### Android

The Android app (in `android/`) is Kotlin and Jetpack Compose on top of the app core, built with Qt for
Android (arm64-v8a, and armeabi-v7a for 32-bit TVs) and its host build. It needs the Android SDK, the
NDK that Qt was built with, and JDK 21.

    export ANDROID_SDK_ROOT=<SDK folder> ANDROID_NDK_ROOT=<NDK folder>
    android/build-core.sh ~/Qt/6.12.1
    cd android && ./gradlew assembleRelease

That builds the 64-bit APK; add `-Pabi=armeabi-v7a` for the 32-bit one. `build-core.sh` first builds
OpenSSL and FFmpeg from their released sources, checked against pinned checksums. The APK is signed when
`QSATIP_KEYSTORE`, `QSATIP_KEYSTORE_PASSWORD`, `QSATIP_KEY_ALIAS` and `QSATIP_KEY_PASSWORD` are set, and
unsigned otherwise.

For Google Play, build one bundle with both ABIs:

    ./gradlew -Pabi=arm64-v8a,armeabi-v7a bundleRelease

Google Play takes each version code once. For another upload of the same version, add `-PbuildNumber=1`.

## License

Copyright 2026 Baris Altuncay. GPL-3.0-or-later, see [LICENSE](LICENSE).

Each app lists the libraries it contains with their licences: on the desktop under Settings → About,
on iOS under Settings → Licenses.

Tuning data comes from [dtv-scan-tables](https://git.linuxtv.org/dtv-scan-tables.git) (GPL-2.0 and
LGPL-2.1), in `third_party/dtv-scan-tables`. Channel logos are optional and are loaded from
[tv-logos](https://github.com/tv-logo/tv-logos) only when turned on in the settings; they are not part
of this project.
