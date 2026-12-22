# SPDX-License-Identifier: GPL-3.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Qml Quick QuickControls2)

qt_add_executable(qsatip src/main.cpp)

if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

qt_add_qml_module(qsatip
    URI QSatip
    VERSION 1.0
    QML_FILES qml/Main.qml
)

target_link_libraries(qsatip PRIVATE
    satip::satip
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
)

set_target_properties(qsatip PROPERTIES
    MACOSX_BUNDLE ON
    WIN32_EXECUTABLE ON
)

install(TARGETS qsatip
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)
