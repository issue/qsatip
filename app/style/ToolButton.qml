// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T

// No background until the mouse is on it, also on top of the picture.
T.ToolButton {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    padding: 6
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font: control.font
        color: control.palette.buttonText
        opacity: control.enabled ? 1 : 0.4
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        implicitWidth: 40
        implicitHeight: 40
        radius: 8
        color: Qt.rgba(0.5, 0.5, 0.5, control.down ? 0.4 : control.checked ? 0.3 : 0.2)
        visible: control.enabled && (control.down || control.checked || control.hovered || control.visualFocus)
        border.width: control.visualFocus ? 2 : 0
        border.color: control.palette.highlight
    }
}
