# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Qml Quick QuickControls2 OpenGL Sql)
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

qt_add_executable(qsatip
    src/main.cpp
    src/channelmodel.cpp src/channelmodel.h
    src/channelstore.cpp src/channelstore.h
    src/epgstore.cpp src/epgstore.h
    src/epgupdater.cpp src/epgupdater.h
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
    QML_FILES qml/Main.qml qml/Osd.qml qml/PlayerControls.qml qml/ChannelSidebar.qml qml/ScanDialog.qml qml/TextDialog.qml qml/GuidePanel.qml qml/GuideGrid.qml qml/StreamInfo.qml qml/ChannelLogo.qml qml/LogoDialog.qml qml/SettingsDialog.qml qml/ServerDialog.qml qml/WelcomeDialog.qml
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

set_target_properties(qsatip PROPERTIES
    MACOSX_BUNDLE ON
    WIN32_EXECUTABLE ON
)

install(TARGETS qsatip
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)
