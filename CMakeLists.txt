# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)

project(qsatip VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SATIP_BUILD_CLI "Build satip-cli" ON)
option(SATIP_BUILD_APP "Build the Qt Quick app" ON)
option(SATIP_BUILD_TESTS "Build the unit tests" ON)
option(SATIP_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network)
qt_standard_project_setup(REQUIRES 6.5)

if(SATIP_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "SATIP_SANITIZE is only supported with GCC and Clang")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

if(MSVC)
    # C4702 (unreachable code) fires inside Qt's headers in generated QML code.
    add_compile_options(/W4 /permissive- /wd4702 /utf-8)
else()
    add_compile_options(-Wall -Wextra)
endif()

add_subdirectory(lib)

if(SATIP_BUILD_CLI)
    add_subdirectory(cli)
endif()

if(SATIP_BUILD_APP)
    add_subdirectory(app)
    if(IOS OR ANDROID)
        add_subdirectory(bridge)
    endif()
    if(IOS)
        add_subdirectory(ios/Bridge)
    elseif(ANDROID)
        add_subdirectory(android/jni)
    endif()
endif()

if(SATIP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Packages: a dmg on macOS, an installer on Windows, a deb on Linux.
set(CPACK_PACKAGE_NAME qsatip)
set(CPACK_PACKAGE_VENDOR "Baris Altuncay")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/issue/qsatip")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "SAT>IP client: watch and record TV from SAT>IP servers")
set(CPACK_RESOURCE_FILE_LICENSE ${PROJECT_SOURCE_DIR}/LICENSE)
set(CPACK_PACKAGE_INSTALL_DIRECTORY QSatIP)
set(CPACK_PACKAGE_EXECUTABLES qsatip QSatIP)
if(APPLE)
    set(CPACK_GENERATOR DragNDrop)
    set(CPACK_DMG_VOLUME_NAME QSatIP)
    set(CPACK_DMG_FORMAT UDBZ)
    # The GPL needs no click-through; LICENSE is a file in the dmg.
    set(CPACK_DMG_SLA_USE_RESOURCE_FILE_LICENSE OFF)
    # The app only; satip-cli is for building from source.
    set(CPACK_COMPONENTS_ALL app)
    set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        set(qsatip_mac_arch apple-silicon)
    else()
        set(qsatip_mac_arch intel)
    endif()
    set(CPACK_PACKAGE_FILE_NAME qsatip-${PROJECT_VERSION}-macos-${qsatip_mac_arch})
elseif(WIN32)
    set(CPACK_GENERATOR NSIS)
    set(CPACK_NSIS_MUI_ICON ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip.ico)
    set(CPACK_NSIS_MUI_UNIICON ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip.ico)
    set(CPACK_NSIS_INSTALLED_ICON_NAME bin\\qsatip.exe)
    set(CPACK_NSIS_DISPLAY_NAME QSatIP)
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    # Without the version, so a new version replaces the old one.
    set(CPACK_PACKAGE_INSTALL_DIRECTORY QSatIP)
    set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY qsatip)
    # The options page with the desktop icon checkbox only shows with this on;
    # adding to PATH stays off unless picked there.
    set(CPACK_NSIS_MODIFY_PATH ON)
    set(CPACK_CREATE_DESKTOP_LINKS qsatip)
    set(CPACK_PACKAGE_FILE_NAME qsatip-${PROJECT_VERSION}-windows-x64)
else()
    set(CPACK_GENERATOR DEB)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "qsatip developers")
    set(CPACK_DEBIAN_PACKAGE_SECTION video)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # QML modules are loaded at run time, so shlibdeps does not see them.
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-window, qml6-module-qtqml-workerscript, qml6-module-qtcore, qml6-module-qt-labs-platform, qml6-module-qtquick-dialogs, qt6-qpa-plugins")
endif()
include(CPack)
