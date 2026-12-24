// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls

// A round red button that closes a panel.
AbstractButton {
    id: button
    implicitWidth: 40
    implicitHeight: 40
    hoverEnabled: true
    background: Rectangle {
        radius: width / 2
        color: button.pressed ? "#a51d1d" : button.hovered ? "#e53935" : "#c62828"
    }
    contentItem: Icon {
        name: "close"
        color: "white"
    }
    ToolTip.visible: hovered
    ToolTip.text: qsTr("Close (Esc)")
}
