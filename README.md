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

Needs CMake 3.21, a C++17 compiler, Qt 6.5 or later (6.8 recommended) and libmpv.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build

On Windows without pkg-config, point `MPV_DIR` at the libmpv development files. `SATIP_BUILD_APP`,
`SATIP_BUILD_CLI` and `SATIP_BUILD_TESTS` turn the parts on and off.

## License

Copyright 2026 Baris Altuncay. GPL-3.0-or-later, see [LICENSE](LICENSE).

Tuning data comes from [dtv-scan-tables](https://git.linuxtv.org/dtv-scan-tables.git) (GPL-2.0 and
LGPL-2.1), in `third_party/dtv-scan-tables`. Channel logos are optional and are loaded from
[tv-logos](https://github.com/tv-logo/tv-logos) only when turned on in the settings; they are not part
of this project.
