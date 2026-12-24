// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T

T.Button {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    leftPadding: 14
    rightPadding: 14
    topPadding: 6
    bottomPadding: 6
    hoverEnabled: true
    font.weight: Font.Medium

    readonly property bool filled: control.highlighted || control.checked
    readonly property color fill: filled ? control.palette.highlight : control.palette.button

    contentItem: Text {
        text: control.text
        font: control.font
        color: control.filled ? control.palette.highlightedText
             : control.flat ? control.palette.highlight : control.palette.buttonText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        implicitWidth: 72
        implicitHeight: 32
        radius: 8
        visible: !control.flat || control.hovered || control.down || control.filled
        color: control.down ? Qt.darker(control.fill, 1.15)
             : control.hovered ? Qt.lighter(control.fill, control.palette.window.hslLightness < 0.5 ? 1.15 : 0.97)
             : control.flat && !control.filled ? "transparent" : control.fill
        border.width: control.filled || control.flat ? 0 : 1
        border.color: Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.1)
        opacity: control.enabled ? 1 : 0.55
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 11
            color: "transparent"
            border.width: 2
            border.color: control.palette.highlight
            visible: control.visualFocus
        }
    }
}
