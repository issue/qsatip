// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The menu of TV mode, for a remote: up, down, OK, Back.
FocusScope {
    id: menu
    visible: false

    // [label, function] pairs.
    property var entries: []

    function open() {
        list.currentIndex = 0
        visible = true
        list.forceActiveFocus()
    }
    function close() {
        visible = false
    }
    function run(index) {
        const action = entries[index][1]
        close()
        action()
    }

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace || event.key === Qt.Key_Menu) {
            close()
            event.accepted = true
        }
    }

    Rectangle { anchors.fill: parent; color: "#a0000000" }
    MouseArea { anchors.fill: parent; onClicked: menu.close() }

    Rectangle {
        anchors.centerIn: parent
        width: 460
        height: Math.min(parent.height - 80, list.contentHeight + 24)
        radius: 16
        color: "#f00f1115"
        border.width: 1
        border.color: "#14ffffff"

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 12
            clip: true
            model: menu.entries
            keyNavigationWraps: true
            highlightMoveDuration: 80
            highlight: Rectangle { color: palette.highlight; radius: 10 }
            Keys.onReturnPressed: menu.run(currentIndex)
            Keys.onEnterPressed: menu.run(currentIndex)
            Keys.onSelectPressed: menu.run(currentIndex)
            delegate: Item {
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 56
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 18
                    text: modelData[0]
                    color: "white"
                    font.pixelSize: 24
                }
                MouseArea { anchors.fill: parent; onClicked: menu.run(index) }
            }
        }
    }
}
