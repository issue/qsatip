// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Which satellite each input (the src number) of the server receives. What an
// input means (DiSEqC, Unicable, a rotor position) is set up on the server.
ColumnLayout {
    id: setup
    spacing: 8

    readonly property ScanController scan: Tv.scan
    readonly property var positions: [{ orbital: null, name: qsTr("Not used"), satellites: "" }].concat(scan.satellitePositions())

    function indexOf(orbital) {
        if (orbital === null || orbital === undefined)
            return 0
        for (let i = 1; i < positions.length; ++i)
            if (positions[i].orbital === orbital) return i
        return 0
    }

    Connections {
        target: setup.scan
        function onDetectionFinished(found) {
            for (const src in found)
                setup.scan.setAntenna(Number(src), found[src])
        }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: 12
        opacity: 0.75
        text: qsTr("What each input means is set up on the server: DiSEqC, Unicable, a rotor position. "
                   + "Usually inputs 1 to 4 are DiSEqC A to D, and with a single LNB only input 1 is used.")
    }

    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, 200)
        clip: true
        spacing: 4
        model: setup.scan.antenna.length
        ScrollBar.vertical: ScrollBar {}
        delegate: RowLayout {
            required property int index
            width: ListView.view.width
            Label { text: qsTr("Input %1").arg(index + 1); Layout.preferredWidth: 60 }
            ComboBox {
                Layout.fillWidth: true
                model: setup.positions.map(p => p.satellites ? p.name + "  " + p.satellites : p.name)
                currentIndex: setup.indexOf(setup.scan.antenna[index])
                enabled: !setup.scan.running
                onActivated: (i) => setup.scan.setAntenna(index + 1, setup.positions[i].orbital)
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Button {
            text: qsTr("Add input")
            enabled: !setup.scan.running && setup.scan.antenna.length < 255
            onClicked: setup.scan.setInputCount(setup.scan.antenna.length + 1)
        }
        Button {
            text: qsTr("Remove last")
            enabled: !setup.scan.running && setup.scan.antenna.length > 1
            onClicked: setup.scan.setInputCount(setup.scan.antenna.length - 1)
        }
        Item { Layout.fillWidth: true }
        Button {
            text: setup.scan.detecting ? qsTr("Stop") : qsTr("Detect satellites")
            enabled: !setup.scan.running || setup.scan.detecting
            onClicked: setup.scan.detecting ? setup.scan.cancel()
                                            : setup.scan.detectSatellites(setup.scan.antenna.map((o, i) => i + 1))
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: setup.scan.detecting
        ProgressBar {
            value: setup.scan.progress
            Layout.fillWidth: true
        }
    }
    Label {
        visible: setup.scan.status !== "" && (setup.scan.detecting || setup.scan.status.length > 0)
        text: setup.scan.status
        font.pixelSize: 12
        Layout.fillWidth: true
        elide: Text.ElideRight
    }
}
