// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Asks for one line of text: ask(title, text, callback, hint).
Dialog {
    id: dialog
    anchors.centerIn: parent
    modal: true
    standardButtons: Dialog.Ok | Dialog.Cancel

    property var callback: null
    property alias hint: hintLabel.text

    function ask(title, text, callback, hint) {
        dialog.title = title
        field.text = text
        dialog.callback = callback
        dialog.hint = hint || ""
        open()
    }

    onOpened: { field.forceActiveFocus(); field.selectAll() }
    onAccepted: if (callback) callback(field.text)

    ColumnLayout {
        TextField {
            id: field
            Layout.preferredWidth: 300
            onAccepted: dialog.accept()
        }
        Label {
            id: hintLabel
            visible: text !== ""
            opacity: 0.6
            font.pixelSize: 11
        }
    }
}
