# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
if(IOS)
    # Only the core: the iOS app is SwiftUI and links libmpv from MPVKit, so
    # only mpv's headers are needed here.
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Sql)
    find_path(MPV_INCLUDE_DIR mpv/client.h REQUIRED)
    add_library(qsatip_mpv INTERFACE)
    target_include_directories(qsatip_mpv INTERFACE ${MPV_INCLUDE_DIR})
else()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Qml Quick QuickControls2 OpenGL Sql LinguistTools)
    find_package(PkgConfig)

    # Homebrew keeps libarchive, which mpv's pkg-config file needs, out of the
    # default search path.
    if(APPLE)
        execute_process(COMMAND brew --prefix libarchive OUTPUT_VARIABLE _libarchive
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(_libarchive)
            set(ENV{PKG_CONFIG_PATH} "${_libarchive}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
        endif()
    endif()
    # libmpv: pkg-config where there is one, else an mpv dev package in MPV_DIR
    # (include/mpv/client.h and mpv.lib or libmpv.dll.a), as on Windows.
    if(NOT MPV_DIR AND DEFINED ENV{MPV_DIR})
        set(MPV_DIR $ENV{MPV_DIR})
    endif()
    if(PkgConfig_FOUND)
        pkg_check_modules(MPV IMPORTED_TARGET mpv)
    endif()
    if(TARGET PkgConfig::MPV)
        add_library(qsatip_mpv ALIAS PkgConfig::MPV)
    else()
        find_path(MPV_INCLUDE_DIR mpv/client.h HINTS ${MPV_DIR} ${MPV_DIR}/include)
        find_library(MPV_LIBRARY NAMES mpv libmpv.dll.a HINTS ${MPV_DIR} ${MPV_DIR}/lib)
        if(NOT MPV_INCLUDE_DIR OR NOT MPV_LIBRARY)
            message(FATAL_ERROR "libmpv not found: install its pkg-config file, or set MPV_DIR")
        endif()
        add_library(qsatip_mpv UNKNOWN IMPORTED)
        set_target_properties(qsatip_mpv PROPERTIES
            IMPORTED_LOCATION ${MPV_LIBRARY}
            INTERFACE_INCLUDE_DIRECTORIES ${MPV_INCLUDE_DIR})
        get_filename_component(MPV_LIBRARY_DIRS ${MPV_LIBRARY} DIRECTORY)
    endif()
endif()

# The tray icon needs Qt Widgets on Linux.
if(UNIX AND NOT APPLE)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
endif()

# Everything but the GUI: channels, EPG, recordings, streams, channel search
# and playback. The desktop app and the iOS app both build on it.
qt_add_library(qsatip_core STATIC
    src/channelmodel.cpp src/channelmodel.h
    src/channelstore.cpp src/channelstore.h
    src/epgstore.cpp src/epgstore.h
    src/epgupdater.cpp src/epgupdater.h
    src/streambroker.cpp src/streambroker.h
    src/recorder.cpp src/recorder.h
    src/teletextmodel.cpp src/teletextmodel.h
    src/logos.cpp src/logos.h
    src/scancontroller.cpp src/scancontroller.h
    src/mpvplayer.cpp src/mpvplayer.h
    src/mpvsource.cpp src/mpvsource.h
    src/servermodel.cpp src/servermodel.h
    src/tvcontroller.cpp src/tvcontroller.h
)
target_include_directories(qsatip_core PUBLIC src)
target_link_libraries(qsatip_core PUBLIC satip::satip Qt6::Core Qt6::Network Qt6::Sql qsatip_mpv)
# Lets the app's QML registrations see the core's types.
qt_extract_metatypes(qsatip_core)

# Tuning data (dtv-scan-tables), readable at :/dtv-scan-tables. A static
# library needs Q_INIT_RESOURCE(scan_tables) where it isn't linked by CMake.
set(scan_tables_dir ${PROJECT_SOURCE_DIR}/third_party/dtv-scan-tables)
file(GLOB_RECURSE scan_table_files RELATIVE ${scan_tables_dir} CONFIGURE_DEPENDS
    ${scan_tables_dir}/dvb-s/* ${scan_tables_dir}/dvb-t/* ${scan_tables_dir}/dvb-c/*)
list(TRANSFORM scan_table_files PREPEND ${scan_tables_dir}/)
qt_add_resources(qsatip_core scan_tables
    PREFIX /dtv-scan-tables
    BASE ${scan_tables_dir}
    FILES ${scan_table_files} ${scan_tables_dir}/COPYING ${scan_tables_dir}/COPYING.LGPL ${scan_tables_dir}/SOURCE)

if(IOS)
    return()
endif()

qt_add_executable(qsatip
    src/main.cpp
    src/qmltypes.h
    src/teletextview.cpp src/teletextview.h
    src/theme.cpp src/theme.h
    src/mpvview.cpp src/mpvview.h
)

if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

qt_add_qml_module(qsatip
    URI QSatip
    VERSION 1.0
    QML_FILES qml/Main.qml qml/Osd.qml qml/PlayerControls.qml qml/ChannelSidebar.qml qml/ScanDialog.qml qml/TextDialog.qml qml/GuidePanel.qml qml/GuideGrid.qml qml/StreamInfo.qml qml/ChannelLogo.qml qml/LogoDialog.qml qml/SettingsDialog.qml qml/ServerDialog.qml
        qml/RecordingsDialog.qml qml/TeletextPanel.qml qml/ChannelOverlay.qml qml/TvMenu.qml qml/WelcomeDialog.qml qml/AntennaSetup.qml qml/TrayIcon.qml qml/Icon.qml qml/ToolWindow.qml
)

# Qt's German texts (buttons, file dialogs), when Qt has them.
find_file(QSATIP_QTBASE_DE qtbase_de.qm HINTS ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS} NO_DEFAULT_PATH)
if(QSATIP_QTBASE_DE)
    qt_add_resources(qsatip qt_translations PREFIX /i18n BASE ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}
                     FILES ${QSATIP_QTBASE_DE})
endif()

# English is the source language; the German file holds the translations.
qt_add_translations(qsatip
    TS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/i18n/qsatip_de.ts
    SOURCE_TARGETS qsatip qsatip_core
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none
)

qt_add_resources(qsatip icons
    PREFIX /icons
    BASE ${PROJECT_SOURCE_DIR}/packaging/icons
    FILES
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-64.png
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-256.png
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-tray.png
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-tray@2x.png
)

target_link_libraries(qsatip PRIVATE
    qsatip_core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::OpenGL
    Qt6::Sql
)
if(UNIX AND NOT APPLE)
    target_link_libraries(qsatip PRIVATE Qt6::Widgets)
    target_compile_definitions(qsatip PRIVATE QSATIP_WIDGETS)
endif()
if(WIN32)
    # For the OpenGL check in main.cpp.
    target_link_libraries(qsatip PRIVATE opengl32 gdi32)
endif()

set_target_properties(qsatip PROPERTIES
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST ${PROJECT_SOURCE_DIR}/packaging/macos/Info.plist.in
    WIN32_EXECUTABLE ON
)

if(APPLE)
    # Homebrew's libraries run only on the macOS they were built for.
    set(QSATIP_MACOS_MINIMUM "14.0" CACHE STRING "LSMinimumSystemVersion of the bundle")
    set(app_icns ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip.icns)
    target_sources(qsatip PRIVATE ${app_icns})
    set_source_files_properties(${app_icns} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
elseif(WIN32)
    configure_file(${PROJECT_SOURCE_DIR}/packaging/windows/qsatip.rc.in ${CMAKE_CURRENT_BINARY_DIR}/qsatip.rc @ONLY)
    target_sources(qsatip PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/qsatip.rc)
endif()

include(GNUInstallDirs)
if(APPLE)
    install(FILES ${PROJECT_SOURCE_DIR}/LICENSE DESTINATION . COMPONENT app)
endif()
install(TARGETS qsatip
    BUNDLE DESTINATION . COMPONENT app
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT app
)

# Bundles Qt and the other libraries with the app. Linux packages use the
# system's libraries instead.
if(APPLE OR WIN32)
    set(deploy_default ON)
else()
    set(deploy_default OFF)
endif()
option(QSATIP_DEPLOY "Copy Qt and libmpv next to the app when installing" ${deploy_default})
if(QSATIP_DEPLOY)
    qt_generate_deploy_qml_app_script(
        TARGET qsatip
        OUTPUT_SCRIPT deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
        NO_TRANSLATIONS
        # The runtime DLLs go next to the app instead (below), so nothing has to
        # run vc_redist.
        NO_COMPILER_RUNTIME
    )
    install(SCRIPT ${deploy_script} COMPONENT app)
    if(APPLE)
        # Ad hoc by default; a Developer ID can be given later.
        set(QSATIP_CODESIGN_IDENTITY "-" CACHE STRING "Identity for codesign after deploying")
        execute_process(COMMAND brew --prefix OUTPUT_VARIABLE brew_prefix
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        set(lib_dirs ${MPV_LIBRARY_DIRS})
        if(brew_prefix)
            list(APPEND lib_dirs ${brew_prefix}/lib)
        endif()
        install(CODE "
            set(bundle \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/qsatip.app\")
            set(search_dirs \"${lib_dirs}\")
            set(identity \"${QSATIP_CODESIGN_IDENTITY}\")
            include(\"${PROJECT_SOURCE_DIR}/packaging/macos/fix-bundle.cmake\")
        " COMPONENT app)
    endif()
    if(WIN32)
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT app)
        include(InstallRequiredSystemLibraries)
        # windeployqt only knows Qt; libmpv comes from the mpv dev package.
        find_file(QSATIP_MPV_DLL NAMES libmpv-2.dll mpv-2.dll
                  HINTS ${MPV_DIR} ${MPV_LIBRARY_DIRS} ${MPV_LIBRARY_DIRS}/../bin ${MPV_PREFIX}/bin)
        if(QSATIP_MPV_DLL)
            install(FILES ${QSATIP_MPV_DLL} DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT app)
        else()
            message(WARNING "libmpv DLL not found; set QSATIP_MPV_DLL to package it")
        endif()
    endif()
endif()

if(UNIX AND NOT APPLE)
    set(app_id io.github.issue.qsatip)
    install(FILES ${PROJECT_SOURCE_DIR}/packaging/linux/${app_id}.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT app)
    configure_file(${PROJECT_SOURCE_DIR}/packaging/linux/${app_id}.metainfo.xml
                   ${CMAKE_CURRENT_BINARY_DIR}/${app_id}.metainfo.xml @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${app_id}.metainfo.xml
            DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo COMPONENT app)
    foreach(size 16 32 48 64 128 256 512)
        install(FILES ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME ${app_id}.png COMPONENT app)
    endforeach()
    install(FILES ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME ${app_id}.svg COMPONENT app)
endif()

