// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Technical details of the running stream, refreshed every second.
Rectangle {
    id: panel
    visible: false
    radius: 14
    color: "#eb0f1115"
    border.width: 1
    border.color: "#14ffffff"
    implicitWidth: 460
    implicitHeight: content.implicitHeight + 36

    property var info: ({})

    function toggle() {
        visible = !visible
        if (visible)
            refresh()
    }
    function refresh() {
        info = Tv.streamInfo()
    }
    function number(v) {
        return Number(v || 0).toLocaleString(Qt.locale(), 'f', 0)
    }

    Timer {
        interval: 1000
        repeat: true
        running: panel.visible
        onTriggered: panel.refresh()
    }

    component Key: Label {
        color: "#8d93a0"
        font.pixelSize: 12
        Layout.alignment: Qt.AlignTop
    }
    component Value: Label {
        color: "white"
        font.pixelSize: 12
        wrapMode: Text.WrapAnywhere
        Layout.fillWidth: true
    }

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 18
        anchors.topMargin: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Stream"); color: "white"; font.pixelSize: 15; font.weight: Font.DemiBold; Layout.fillWidth: true }
            IconButton { iconName: "close"; iconColor: "#8d93a0"; tip: qsTr("Close"); onClicked: panel.visible = false }
        }

        Label {
            visible: panel.info.server === undefined
            text: qsTr("Nothing is playing.")
            color: "white"
        }

        GridLayout {
            visible: panel.info.server !== undefined
            columns: 2
            columnSpacing: 12
            rowSpacing: 3
            Layout.fillWidth: true

            Key { text: qsTr("Server") }
            Value { text: panel.info.server || "" }
            Key { text: qsTr("Transport") }
            Value { text: panel.info.transport || "" }
            Key { text: qsTr("Session") }
            Value {
                text: (panel.info.session || "–") + (panel.info.streamId ? qsTr(", stream %1").arg(panel.info.streamId) : "")
                      + (panel.info.frontend !== undefined ? qsTr(", tuner %1").arg(panel.info.frontend) : "")
            }
            Key { text: qsTr("Request") }
            Value { text: panel.info.query || "" }
            Key { text: qsTr("Tuned"); visible: !!panel.info.tuned }
            Value { text: panel.info.tuned || ""; visible: !!panel.info.tuned }
            Key { text: qsTr("Signal") }
            Value {
                text: Tv.hasSignal ? qsTr("level %1 %, quality %2 %, %3").arg(Tv.signalLevel).arg(Tv.signalQuality)
                                     .arg(Tv.locked ? qsTr("lock") : qsTr("no lock"))
                                   : qsTr("no report")
            }
            Key { text: qsTr("Data") }
            Value {
                text: qsTr("%1 Mbit/s").arg(Number(panel.info.bitrate || 0).toFixed(2))
                      + (panel.info.video ? ", " + panel.info.video : "")
            }
            Key { text: qsTr("RTP") ; visible: panel.info.rtpPackets > 0 }
            Value {
                visible: panel.info.rtpPackets > 0
                text: qsTr("%1 packets, %2 lost, %3 reordered, %4 late, %5 duplicates")
                      .arg(panel.number(panel.info.rtpPackets)).arg(panel.number(panel.info.lost))
                      .arg(panel.number(panel.info.reordered)).arg(panel.number(panel.info.late))
                      .arg(panel.number(panel.info.duplicates))
            }
            Key { text: qsTr("Errors") }
            Value {
                text: qsTr("%1 packets with transport errors, %2 bytes dropped (player too slow)")
                      .arg(panel.number(panel.info.transportErrors)).arg(panel.number(panel.info.dropped))
            }
        }

        // PIDs.
        GridLayout {
            visible: (panel.info.pids || []).length > 0
            columns: 5
            columnSpacing: 12
            rowSpacing: 2
            Layout.fillWidth: true
            Label { text: qsTr("PID"); color: "#8d93a0"; font.pixelSize: 11 }
            Label { text: qsTr("Content"); color: "#8d93a0"; font.pixelSize: 11; Layout.fillWidth: true }
            Label { text: qsTr("kbit/s"); color: "#8d93a0"; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
            Label { text: qsTr("Gaps"); color: "#8d93a0"; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
            Label { text: ""; font.pixelSize: 11 }
            Repeater {
                model: (panel.info.pids || []).length * 5
                Label {
                    required property int index
                    readonly property var row: panel.info.pids[Math.floor(index / 5)]
                    readonly property int column: index % 5
                    color: column === 3 && row.ccErrors > 0 ? "#ff8a80" : "white"
                    font.pixelSize: 12
                    Layout.alignment: column === 2 || column === 3 ? Qt.AlignRight : Qt.AlignLeft
                    Layout.fillWidth: column === 1
                    elide: Text.ElideRight
                    text: column === 0 ? row.pid + " (0x" + row.pid.toString(16) + ")"
                        : column === 1 ? (row.name || "–")
                        : column === 2 ? Number(row.kbps).toFixed(0)
                        : column === 3 ? panel.number(row.ccErrors)
                        : (row.scrambled ? "🔒" : "")
                }
            }
        }
    }
}
