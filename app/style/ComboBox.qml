// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import QtQuick.Templates as T

T.ComboBox {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding, implicitIndicatorHeight + topPadding + bottomPadding)
    leftPadding: 10
    rightPadding: 30
    hoverEnabled: true

    delegate: ItemDelegate {
        required property var model
        required property int index
        width: ListView.view.width
        text: model[control.textRole] ?? model.modelData ?? ""
        highlighted: control.highlightedIndex === index
        font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
        hoverEnabled: control.hoverEnabled
        background: Rectangle {
            radius: 6
            color: parent.highlighted ? Qt.rgba(control.palette.highlight.r, control.palette.highlight.g, control.palette.highlight.b, 0.25) : "transparent"
        }
    }

    indicator: Shape {
        x: control.width - width - 11
        y: (control.height - height) / 2
        width: 10
        height: 6
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: control.palette.placeholderText
            strokeWidth: 1.6
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            startX: 1; startY: 1
            PathLine { x: 5; y: 5 }
            PathLine { x: 9; y: 1 }
        }
    }

    contentItem: T.TextField {
        leftPadding: 0
        rightPadding: 0
        text: control.editable ? control.editText : control.displayText
        enabled: control.editable
        autoScroll: control.editable
        readOnly: control.down
        inputMethodHints: control.inputMethodHints
        validator: control.validator
        selectByMouse: control.selectTextByMouse
        color: control.palette.text
        selectionColor: control.palette.highlight
        selectedTextColor: control.palette.highlightedText
        verticalAlignment: Text.AlignVCenter
        font: control.font
    }

    background: Rectangle {
        implicitWidth: 140
        implicitHeight: 32
        radius: 8
        color: control.hovered && !control.editable ? Qt.lighter(control.palette.base, control.palette.window.hslLightness < 0.5 ? 1.15 : 0.98) : control.palette.base
        opacity: control.enabled ? 1 : 0.6
        border.width: control.visualFocus || control.activeFocus && control.editable ? 1.5 : 1
        border.color: control.visualFocus || control.activeFocus && control.editable ? control.palette.highlight
                    : Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.1)
    }

    popup: T.Popup {
        y: control.height + 4
        width: Math.max(control.width, 160)
        implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, control.Window.height - 40)
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: 10
            color: control.palette.base
            border.width: 1
            border.color: Qt.rgba(control.palette.windowText.r, control.palette.windowText.g, control.palette.windowText.b, 0.12)
        }
    }
}
