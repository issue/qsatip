# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
if(IOS OR ANDROID)
    # Only the core: the iOS and Android apps have their own UI and player.
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Sql)
else()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Qml Quick QuickControls2 Sql LinguistTools)
    # FFmpeg, LGPL: from packaging/build-ffmpeg.sh in QSATIP_FFMPEG_DIR, else
    # the system's, through pkg-config.
    set(QSATIP_FFMPEG_DIR "$ENV{QSATIP_FFMPEG_DIR}" CACHE PATH "Where packaging/build-ffmpeg.sh installed FFmpeg")
    set(ffmpeg_libs avformat avcodec avfilter swscale swresample avutil)
    add_library(qsatip_ffmpeg INTERFACE)
    if(QSATIP_FFMPEG_DIR)
        # Found directly, as Windows has no pkg-config.
        file(TO_CMAKE_PATH "${QSATIP_FFMPEG_DIR}" ffmpeg_dir)
        target_include_directories(qsatip_ffmpeg INTERFACE ${ffmpeg_dir}/include)
        # With MSVC, FFmpeg puts its import libraries next to the DLLs in bin.
        foreach(lib ${ffmpeg_libs})
            find_library(QSATIP_FFMPEG_${lib} NAMES ${lib} PATHS ${ffmpeg_dir}/lib ${ffmpeg_dir}/bin NO_DEFAULT_PATH REQUIRED)
            target_link_libraries(qsatip_ffmpeg INTERFACE ${QSATIP_FFMPEG_${lib}})
        endforeach()
        set(FFMPEG_LIBRARY_DIRS ${ffmpeg_dir}/lib)
    else()
        find_package(PkgConfig REQUIRED)
        list(TRANSFORM ffmpeg_libs PREPEND lib OUTPUT_VARIABLE ffmpeg_modules)
        pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET ${ffmpeg_modules})
        target_link_libraries(qsatip_ffmpeg INTERFACE PkgConfig::FFMPEG)
    endif()
    add_subdirectory(${PROJECT_SOURCE_DIR}/player player)
endif()

# The tray icon needs Qt Widgets on Linux.
if(UNIX AND NOT APPLE)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
endif()

# Everything but the GUI and the player: channels, EPG, recordings, streams
# and channel search. The desktop, iOS and Android apps build on it.
qt_add_library(qsatip_core STATIC
    src/channelmodel.cpp src/channelmodel.h
    src/channelstore.cpp src/channelstore.h
    src/logfile.cpp src/logfile.h
    src/diskwriter.cpp src/diskwriter.h
    src/epgstore.cpp src/epgstore.h
    src/epgupdater.cpp src/epgupdater.h
    src/streambroker.cpp src/streambroker.h
    src/recorder.cpp src/recorder.h
    src/teletextmodel.cpp src/teletextmodel.h
    src/logos.cpp src/logos.h
    src/scancontroller.cpp src/scancontroller.h
    src/signalfinder.cpp src/signalfinder.h
    src/player.h
    src/servermodel.cpp src/servermodel.h
    src/tvcontroller.cpp src/tvcontroller.h
)
# The player's folder for how recordings are named (parts.h).
target_include_directories(qsatip_core PUBLIC src ${PROJECT_SOURCE_DIR}/player)
target_link_libraries(qsatip_core PUBLIC satip::satip Qt6::Core Qt6::Network Qt6::Sql)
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

if(IOS OR ANDROID)
    return()
endif()

qt_add_executable(qsatip
    src/main.cpp
    src/qmltypes.h
    src/hbbtv.cpp src/hbbtv.h
    src/teletextview.cpp src/teletextview.h
    src/theme.cpp src/theme.h
    src/speaker.cpp src/speaker.h
    src/tvplayer.cpp src/tvplayer.h
    src/updatecheck.cpp src/updatecheck.h
    src/updater.h
    src/videoview.cpp src/videoview.h
    src/webpage.h
)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
# HbbTV pages are shown by the system's browser.
if(APPLE)
    enable_language(OBJCXX)
    target_sources(qsatip PRIVATE src/webpage_mac.mm)
    set_source_files_properties(src/webpage_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(qsatip PRIVATE "-framework WebKit" "-framework AppKit")
elseif(MSVC)
    # Only the SDK; the browser itself comes with Windows.
    FetchContent_Declare(webview2
        URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4443.33/microsoft.web.webview2.1.0.4443.33.nupkg
        URL_HASH SHA256=a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b
        DOWNLOAD_NAME webview2.zip)
    FetchContent_MakeAvailable(webview2)
    target_sources(qsatip PRIVATE src/webpage_win.cpp)
    target_include_directories(qsatip PRIVATE ${webview2_SOURCE_DIR}/build/native/include)
    target_link_libraries(qsatip PRIVATE ${webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib
        dcomp ole32 version shlwapi advapi32)
else()
    target_sources(qsatip PRIVATE src/webpage.cpp)
endif()
if(APPLE OR MSVC)
    qt_add_resources(qsatip dashjs PREFIX /web BASE ${PROJECT_SOURCE_DIR}/third_party/dashjs
        FILES ${PROJECT_SOURCE_DIR}/third_party/dashjs/dash.mediaplayer.min.js)
endif()
qt_add_resources(qsatip web PREFIX /web BASE web FILES web/hbbtv.js)
target_include_directories(qsatip PRIVATE ${PROJECT_SOURCE_DIR}/third_party/miniaudio)
if(APPLE)
    target_compile_definitions(qsatip PRIVATE MA_NO_RUNTIME_LINKING)
    target_link_libraries(qsatip PRIVATE "-framework CoreAudio" "-framework AudioToolbox" "-framework CoreFoundation")
elseif(UNIX)
    target_link_libraries(qsatip PRIVATE ${CMAKE_DL_LIBS} m)
endif()

# New versions are installed with Sparkle on macOS, with sigupdate on Windows.
if(APPLE)
    option(QSATIP_SPARKLE "Install updates with Sparkle" OFF)
elseif(WIN32)
    option(QSATIP_SIGUPDATE "Install updates with sigupdate" OFF)
endif()
if(QSATIP_SPARKLE)
    set(QSATIP_SPARKLE_KEY "" CACHE STRING "Public key the updates are signed for")
    set(QSATIP_SPARKLE_FEED "https://github.com/issue/qsatip/releases/latest/download/appcast.xml"
        CACHE STRING "Where Sparkle looks for updates")
    if(NOT QSATIP_SPARKLE_KEY)
        message(FATAL_ERROR "QSATIP_SPARKLE needs QSATIP_SPARKLE_KEY")
    endif()
    FetchContent_Declare(sparkle
        URL https://github.com/sparkle-project/Sparkle/releases/download/2.11.1/Sparkle-2.11.1.tar.xz
        URL_HASH SHA256=d1ab0b72bb04127d1bc3c530a65521a69399149c772d18937e4b5a18a73ade98)
    FetchContent_MakeAvailable(sparkle)
    enable_language(OBJCXX)
    target_sources(qsatip PRIVATE src/updater_sparkle.mm)
    set_source_files_properties(src/updater_sparkle.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_compile_options(qsatip PRIVATE "-F${sparkle_SOURCE_DIR}")
    target_link_options(qsatip PRIVATE "-F${sparkle_SOURCE_DIR}")
    target_link_libraries(qsatip PRIVATE "-framework Sparkle")
    set_target_properties(qsatip PROPERTIES
        BUILD_RPATH "@executable_path/../Frameworks"
        INSTALL_RPATH "@executable_path/../Frameworks")
    add_custom_command(TARGET qsatip POST_BUILD
        COMMAND ditto ${sparkle_SOURCE_DIR}/Sparkle.framework $<TARGET_BUNDLE_CONTENT_DIR:qsatip>/Frameworks/Sparkle.framework
        VERBATIM)
    # The app asks and checks by itself (UpdateCheck); Sparkle only installs.
    set(QSATIP_SPARKLE_PLIST "<key>SUFeedURL</key>
    <string>${QSATIP_SPARKLE_FEED}</string>
    <key>SUPublicEDKey</key>
    <string>${QSATIP_SPARKLE_KEY}</string>
    <key>SUEnableAutomaticChecks</key>
    <false/>
    <key>SUAllowsAutomaticUpdates</key>
    <false/>
    <key>SUVerifyUpdateBeforeExtraction</key>
    <true/>")
elseif(QSATIP_SIGUPDATE)
    set(QSATIP_SIGUPDATE_KEY "" CACHE STRING "Public key the updates are signed for")
    set(QSATIP_SIGUPDATE_FEED "https://github.com/issue/qsatip/releases/latest/download/windows.feed"
        CACHE STRING "Where sigupdate looks for updates")
    if(NOT QSATIP_SIGUPDATE_KEY)
        message(FATAL_ERROR "QSATIP_SIGUPDATE needs QSATIP_SIGUPDATE_KEY")
    endif()
    FetchContent_Declare(sigupdate
        URL https://github.com/issue/sigupdate/releases/download/v0.1.1/sigupdate-0.1.1-windows-x64.zip
        URL_HASH SHA256=9d45c4ec9d3d34df8a981f711b2550ba3c34a563b2693a0eb764ee098c7d942e)
    FetchContent_MakeAvailable(sigupdate)
    target_sources(qsatip PRIVATE src/updater_windows.cpp)
    target_include_directories(qsatip PRIVATE ${sigupdate_SOURCE_DIR}/include)
    target_link_libraries(qsatip PRIVATE ${sigupdate_SOURCE_DIR}/lib/sigupdate.lib)
    target_compile_definitions(qsatip PRIVATE
        QSATIP_SIGUPDATE_KEY="${QSATIP_SIGUPDATE_KEY}" QSATIP_SIGUPDATE_FEED="${QSATIP_SIGUPDATE_FEED}")
    add_custom_command(TARGET qsatip POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${sigupdate_SOURCE_DIR}/bin/sigupdate.dll $<TARGET_FILE_DIR:qsatip>
        VERBATIM)
    install(FILES ${sigupdate_SOURCE_DIR}/bin/sigupdate.dll DESTINATION bin COMPONENT app)
else()
    target_sources(qsatip PRIVATE src/updater.cpp)
endif()

if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

qt_add_qml_module(qsatip
    URI QSatip
    VERSION 1.0
    QML_FILES qml/Main.qml qml/NavRail.qml
        qml/ActionButton.qml qml/UpNext.qml qml/PlayerControls.qml qml/ChannelSidebar.qml qml/ScanDialog.qml qml/TextDialog.qml qml/GuidePanel.qml qml/GuideGrid.qml qml/StreamInfo.qml qml/ChannelLogo.qml qml/LogoDialog.qml qml/SettingsDialog.qml qml/ServerDialog.qml
        qml/RecordingsPage.qml qml/TeletextPanel.qml qml/RedButtonPanel.qml qml/RedButtonHint.qml qml/ChannelOverlay.qml qml/TvMenu.qml qml/WelcomeDialog.qml qml/AntennaSetup.qml qml/TrayIcon.qml qml/Icon.qml qml/IconButton.qml qml/CloseButton.qml qml/ToolWindow.qml qml/LicenseWindow.qml qml/UpdateBar.qml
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

# Licence texts for the About page, shared with the iOS and Android apps.
file(GLOB license_files ${PROJECT_SOURCE_DIR}/licenses/*.txt)
qt_add_resources(qsatip licenses
    PREFIX /licenses
    BASE ${PROJECT_SOURCE_DIR}/licenses
    FILES ${license_files})

qt_add_resources(qsatip icons
    PREFIX /icons
    BASE ${PROJECT_SOURCE_DIR}/packaging/icons
    FILES
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-64.png
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-256.png
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-tray.png
        ${PROJECT_SOURCE_DIR}/packaging/icons/qsatip-tray@2x.png
)

add_subdirectory(style)

target_link_libraries(qsatip PRIVATE
    qsatip_core
    qsatip_player
    qsatip_styleplugin
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Sql
)
if(UNIX AND NOT APPLE)
    target_link_libraries(qsatip PRIVATE Qt6::Widgets)
    target_compile_definitions(qsatip PRIVATE QSATIP_WIDGETS)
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
option(QSATIP_DEPLOY "Copy Qt and FFmpeg next to the app when installing" ${deploy_default})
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
        set(lib_dirs ${FFMPEG_LIBRARY_DIRS})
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
        # windeployqt only knows Qt; FFmpeg's DLLs go next to the app too.
        if(QSATIP_FFMPEG_DIR)
            file(GLOB ffmpeg_dlls ${ffmpeg_dir}/bin/*.dll)
            install(FILES ${ffmpeg_dlls} DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT app)
        else()
            message(WARNING "Set QSATIP_FFMPEG_DIR to package FFmpeg's DLLs")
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

