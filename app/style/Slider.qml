// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T

// Horizontal only.
T.Slider {
    id: control
    implicitWidth: implicitBackgroundWidth + leftPadding + rightPadding
    implicitHeight: 24
    padding: 4
    hoverEnabled: true

    background: Rectangle {
        implicitWidth: 120
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        width: control.availableWidth
        height: 4
        radius: 2
        color: Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.25)
        opacity: control.enabled ? 1 : 0.5
        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: control.palette.highlight
        }
    }
    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + (control.availableHeight - height) / 2
        width: 12
        height: 12
        radius: 6
        color: "white"
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? control.palette.highlight : "#40000000"
        scale: control.pressed || control.hovered ? 1.15 : 1
    }
}
