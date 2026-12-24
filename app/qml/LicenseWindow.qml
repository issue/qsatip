// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// The licence texts of one part, one after the other.
ToolWindow {
    id: window
    width: 680
    height: 600
    minimumWidth: 400
    minimumHeight: 300

    property var part: ({ name: "", files: [] })

    function show(part) {
        window.part = part
        title = part.name
        open()
    }

    ScrollView {
        anchors.fill: parent
        anchors.margins: 12
        TextArea {
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            font.family: "monospace"
            font.pixelSize: 12
            text: window.part.files.map(f => Tv.licenseText(f)).join("\n\n――――――――――――――――――――\n\n")
        }
    }
}
