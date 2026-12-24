// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QSatip

// A rounded button: filled in the accent colour when primary, otherwise
// a quiet one on the raised surface.
AbstractButton {
    id: button
    property bool primary: false
    property bool danger: false
    implicitHeight: 36
    implicitWidth: Math.max(80, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: 16
    rightPadding: 16
    hoverEnabled: true
    font.pixelSize: 13
    font.weight: Font.DemiBold
    opacity: enabled ? 1 : 0.5

    readonly property color fill: danger ? "#e5484d" : primary ? Theme.accent : Theme.raised

    background: Rectangle {
        radius: 10
        color: button.down ? Qt.darker(button.fill, 1.15) : button.hovered ? Qt.lighter(button.fill, 1.12) : button.fill
        border.width: button.primary || button.danger ? 0 : 1
        border.color: Theme.line
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 13
            color: "transparent"
            border.width: 2
            border.color: Theme.accent
            visible: button.visualFocus
        }
    }
    contentItem: Label {
        text: button.text
        font: button.font
        color: button.primary || button.danger ? "white" : palette.windowText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
