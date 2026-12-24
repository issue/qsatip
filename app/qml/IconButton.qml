// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls

// A tool button with an icon and a tooltip.
ToolButton {
    id: button
    property string iconName
    property color iconColor: palette.buttonText
    property string tip
    implicitWidth: 36
    implicitHeight: 36
    contentItem: Icon {
        name: button.iconName
        color: button.iconColor
        opacity: button.enabled ? 1 : 0.4
        implicitWidth: 22
        implicitHeight: 22
    }
    ToolTip.visible: hovered && tip !== ""
    ToolTip.text: tip
}
