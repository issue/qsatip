# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Qml Quick QuickControls2 OpenGL Sql LinguistTools)
find_package(PkgConfig REQUIRED)

# Homebrew keeps libarchive, which mpv's pkg-config file needs, out of the
# default search path.
if(APPLE)
    execute_process(COMMAND brew --prefix libarchive OUTPUT_VARIABLE _libarchive
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(_libarchive)
        set(ENV{PKG_CONFIG_PATH} "${_libarchive}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    endif()
endif()
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)

# The tray icon needs Qt Widgets on Linux.
if(UNIX AND NOT APPLE)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
endif()

qt_add_executable(qsatip
    src/main.cpp
    src/channelmodel.cpp src/channelmodel.h
    src/channelstore.cpp src/channelstore.h
    src/epgstore.cpp src/epgstore.h
    src/epgupdater.cpp src/epgupdater.h
    src/streambroker.cpp src/streambroker.h
    src/recorder.cpp src/recorder.h
    src/teletextmodel.cpp src/teletextmodel.h
    src/teletextview.cpp src/teletextview.h
    src/logos.cpp src/logos.h
    src/theme.cpp src/theme.h
    src/scancontroller.cpp src/scancontroller.h
    src/mpvitem.cpp src/mpvitem.h
    src/mpvsource.cpp src/mpvsource.h
    src/servermodel.cpp src/servermodel.h
    src/tvcontroller.cpp src/tvcontroller.h
)

if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

qt_add_qml_module(qsatip
    URI QSatip
    VERSION 1.0
    QML_FILES qml/Main.qml qml/Osd.qml qml/PlayerControls.qml qml/ChannelSidebar.qml qml/ScanDialog.qml qml/TextDialog.qml qml/GuidePanel.qml qml/GuideGrid.qml qml/StreamInfo.qml qml/ChannelLogo.qml qml/LogoDialog.qml qml/SettingsDialog.qml qml/ServerDialog.qml
        qml/RecordingsDialog.qml qml/TeletextPanel.qml qml/ChannelOverlay.qml qml/TvMenu.qml qml/WelcomeDialog.qml qml/AntennaSetup.qml qml/TrayIcon.qml
)

# English is the source language; the German file holds the translations.
qt_add_translations(qsatip
    TS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/i18n/qsatip_de.ts
    SOURCE_TARGETS qsatip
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

target_include_directories(qsatip PRIVATE src)
target_link_libraries(qsatip PRIVATE
    satip::satip
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::OpenGL
    Qt6::Sql
    PkgConfig::MPV
)
if(UNIX AND NOT APPLE)
    target_link_libraries(qsatip PRIVATE Qt6::Widgets)
    target_compile_definitions(qsatip PRIVATE QSATIP_WIDGETS)
endif()

set_target_properties(qsatip PROPERTIES
    MACOSX_BUNDLE ON
    WIN32_EXECUTABLE ON
)

install(TARGETS qsatip
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)

# Tuning data (dtv-scan-tables), readable at :/dtv-scan-tables.
set(scan_tables_dir ${PROJECT_SOURCE_DIR}/third_party/dtv-scan-tables)
file(GLOB_RECURSE scan_table_files RELATIVE ${scan_tables_dir} CONFIGURE_DEPENDS
    ${scan_tables_dir}/dvb-s/* ${scan_tables_dir}/dvb-t/* ${scan_tables_dir}/dvb-c/*)
list(TRANSFORM scan_table_files PREPEND ${scan_tables_dir}/)
qt_add_resources(qsatip scan_tables
    PREFIX /dtv-scan-tables
    BASE ${scan_tables_dir}
    FILES ${scan_table_files} ${scan_tables_dir}/COPYING ${scan_tables_dir}/COPYING.LGPL ${scan_tables_dir}/SOURCE)
