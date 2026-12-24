// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T

T.SpinBox {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    leftPadding: 32
    rightPadding: 32
    hoverEnabled: true
    editable: true

    validator: IntValidator {
        locale: control.locale.name
        bottom: Math.min(control.from, control.to)
        top: Math.max(control.from, control.to)
    }

    contentItem: TextInput {
        z: 2
        text: control.displayText
        font: control.font
        color: control.palette.text
        selectionColor: control.palette.highlight
        selectedTextColor: control.palette.highlightedText
        horizontalAlignment: Qt.AlignHCenter
        verticalAlignment: Qt.AlignVCenter
        readOnly: !control.editable
        validator: control.validator
        inputMethodHints: control.inputMethodHints
        clip: width < implicitWidth
    }

    component Step: Rectangle {
        property bool pressed
        property bool hovered
        property string sign
        implicitWidth: 26
        implicitHeight: 26
        y: (control.height - height) / 2
        radius: 6
        color: pressed ? Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.16)
             : hovered ? Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.08) : "transparent"
        Text {
            anchors.centerIn: parent
            text: parent.sign
            font.pixelSize: 16
            color: control.palette.buttonText
            opacity: parent.enabled ? 1 : 0.4
        }
    }
    down.indicator: Step {
        x: control.mirrored ? control.width - width - 3 : 3
        pressed: control.down.pressed
        hovered: control.down.hovered
        enabled: control.value > Math.min(control.from, control.to)
        sign: "−"
    }
    up.indicator: Step {
        x: control.mirrored ? 3 : control.width - width - 3
        pressed: control.up.pressed
        hovered: control.up.hovered
        enabled: control.value < Math.max(control.from, control.to)
        sign: "+"
    }
    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 32
        radius: 8
        color: control.palette.base
        opacity: control.enabled ? 1 : 0.6
        border.width: control.activeFocus ? 1.5 : 1
        border.color: control.activeFocus ? control.palette.highlight
                    : Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.1)
    }
}
