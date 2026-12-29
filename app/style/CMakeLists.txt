# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later

# The app's own controls style. What it does not have comes from Basic.
qt_add_library(qsatip_style STATIC)
qt_add_qml_module(qsatip_style
    URI QSatipStyle
    VERSION 1.0
    QML_FILES Button.qml CheckBox.qml ComboBox.qml RadioButton.qml Slider.qml SpinBox.qml Switch.qml TextField.qml ToolButton.qml
    IMPORTS QtQuick.Controls.Fusion
)
target_link_libraries(qsatip_style PRIVATE Qt6::Quick Qt6::QuickControls2)
