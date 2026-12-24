// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// The channel list over the picture, for TV mode: up and down, OK plays,
// Back closes.
FocusScope {
    id: overlay
    visible: false

    function open() {
        list.currentIndex = Math.max(0, Tv.channels.rowOfChannel(Tv.currentChannel))
        list.positionViewAtIndex(list.currentIndex, ListView.Center)
        visible = true
        list.forceActiveFocus()
    }
    function close() {
        visible = false
    }

    Keys.onPressed: (event) => {
        const k = event.key
        if (k === Qt.Key_Escape || k === Qt.Key_Back || k === Qt.Key_Backspace) close()
        else if (k === Qt.Key_PageUp || k === Qt.Key_ChannelUp) list.currentIndex = Math.max(0, list.currentIndex - 8)
        else if (k === Qt.Key_PageDown || k === Qt.Key_ChannelDown) list.currentIndex = Math.min(list.count - 1, list.currentIndex + 8)
        else return
        event.accepted = true
    }

    MouseArea { anchors.fill: parent; onClicked: overlay.close() }

    Rectangle {
        id: panel
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 24
        width: Math.min(parent.width * 0.45, 640)
        radius: 16
        color: "#eb0f1115"
        border.width: 1
        border.color: "#14ffffff"
        MouseArea { anchors.fill: parent } // keeps clicks from closing

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 12
            clip: true
            model: Tv.channels
            highlightMoveDuration: 80
            keyNavigationWraps: true
            Keys.onReturnPressed: { Tv.play(currentItem.channelIndex); overlay.close() }
            Keys.onEnterPressed: { Tv.play(currentItem.channelIndex); overlay.close() }
            Keys.onSelectPressed: { Tv.play(currentItem.channelIndex); overlay.close() }
            highlight: Rectangle { color: palette.highlight; radius: 10 }

            delegate: Item {
                id: row
                required property int index
                required property int number
                required property string name
                required property string initials
                required property string logo
                required property int channelIndex
                required property bool radio
                required property string nowTitle
                required property double nowProgress
                width: ListView.view.width
                height: 72

                MouseArea {
                    anchors.fill: parent
                    onClicked: { Tv.play(row.channelIndex); overlay.close() }
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 16
                    Label {
                        text: row.number > 0 ? row.number : ""
                        color: "white"
                        font.pixelSize: 24
                        horizontalAlignment: Text.AlignRight
                        Layout.preferredWidth: 56
                    }
                    ChannelLogo {
                        logo: row.logo
                        name: row.name
                        initials: row.initials
                        round: row.radio && row.logo === ""
                        Layout.preferredWidth: 72
                        Layout.preferredHeight: 50
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: row.name
                            color: "white"
                            font.pixelSize: 24
                            font.bold: row.channelIndex === Tv.currentChannel
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: text !== ""
                            text: row.nowTitle
                            color: "white"
                            opacity: 0.7
                            font.pixelSize: 17
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }
    }
}
