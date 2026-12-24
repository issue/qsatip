// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Channel and signal, shown for a few seconds after a change.
Rectangle {
    id: osd
    height: content.implicitHeight + 24
    radius: 10
    color: "#c0101010"
    opacity: 0
    visible: opacity > 0 && Tv.currentChannel >= 0
    // In the small window: channel and programme only.
    property bool compact: false

    function show() {
        opacity = 1
        hideTimer.restart()
    }

    Behavior on opacity { NumberAnimation { duration: 250 } }

    Timer {
        id: hideTimer
        interval: 4000
        onTriggered: osd.opacity = 0
    }

    RowLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 12
        spacing: 16

        Label {
            visible: !osd.compact
            text: Tv.channelNumber
            color: "white"
            font.pixelSize: 28
            font.bold: true
        }
        ChannelLogo {
            visible: Tv.channelLogo !== ""
            logo: Tv.channelLogo
            name: Tv.channelName
            Layout.preferredWidth: osd.compact ? 54 : 84
            Layout.preferredHeight: osd.compact ? 36 : 56
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                text: Tv.channelName
                color: "white"
                font.pixelSize: osd.compact ? 16 : 20
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            // Now and next from the programme guide.
            RowLayout {
                visible: Tv.nowTitle !== ""
                Layout.fillWidth: true
                spacing: 8
                Label { text: Tv.nowTime; color: "#c0c0c0"; font.pixelSize: 13 }
                Label {
                    text: Tv.nowTitle
                    color: "white"
                    font.pixelSize: 15
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            ProgressBar {
                visible: Tv.nowProgress >= 0
                from: 0
                to: 1
                value: Tv.nowProgress
                Layout.fillWidth: true
                Layout.preferredHeight: 4
            }
            Label {
                visible: Tv.nextTitle !== "" && !osd.compact
                text: qsTr("Next: %1 %2").arg(Tv.nextTime).arg(Tv.nextTitle)
                color: "#c0c0c0"
                font.pixelSize: 13
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Label {
                visible: !osd.compact
                text: Tv.statsText
                color: "#c0c0c0"
                font.pixelSize: 12
            }
        }
        // Some tuners report lock but no level or quality at all.
        Label {
            visible: !osd.compact && Tv.hasSignal && Tv.locked && Tv.signalLevel === 0 && Tv.signalQuality === 0
            text: qsTr("lock (the server reports no level)")
            color: "#7fd67f"
            font.pixelSize: 12
        }
        GridLayout {
            columns: 3
            rowSpacing: 4
            columnSpacing: 8
            visible: !osd.compact && Tv.hasSignal && !(Tv.locked && Tv.signalLevel === 0 && Tv.signalQuality === 0)

            Label { text: qsTr("Level"); color: "#c0c0c0"; font.pixelSize: 12 }
            ProgressBar { from: 0; to: 100; value: Tv.signalLevel; Layout.preferredWidth: 120 }
            Label { text: Tv.signalLevel + " %"; color: "white"; font.pixelSize: 12 }

            Label { text: qsTr("Quality"); color: "#c0c0c0"; font.pixelSize: 12 }
            ProgressBar { from: 0; to: 100; value: Tv.signalQuality; Layout.preferredWidth: 120 }
            Label { text: Tv.locked ? qsTr("lock") : qsTr("no lock"); color: Tv.locked ? "#7fd67f" : "#ff8080"; font.pixelSize: 12 }
        }
    }
}
