// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QSatip

// Tells that the channel has HbbTV pages: once per channel, for three seconds.
Rectangle {
    id: hint
    // Nothing else is over the picture.
    property bool possible: false
    property bool done: false
    property int channel: -1

    implicitWidth: row.implicitWidth + 30
    implicitHeight: row.implicitHeight + 16
    radius: height / 2
    color: "#bf0c0f15"
    opacity: possible && !done ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 250 } }

    Connections {
        target: Tv
        function onCurrentChannelChanged() {
            if (Tv.currentChannel !== hint.channel)
                hint.done = false
            hint.channel = Tv.currentChannel
        }
    }
    Timer {
        interval: 3000
        running: hint.possible && !hint.done
        onTriggered: hint.done = true
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 8
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 12
            height: 12
            radius: 6
            color: "#d02020"
        }
        Label {
            text: qsTr("Press H for more")
            color: "white"
            font.pixelSize: 14
            font.weight: Font.Medium
        }
    }
}
