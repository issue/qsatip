// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Channel search on the current server.
Dialog {
    id: dialog
    title: qsTr("Search for channels")
    anchors.centerIn: parent
    modal: true
    closePolicy: scan.running ? Popup.NoAutoClose : Popup.CloseOnEscape
    width: Math.min(520, parent.width - 40)

    readonly property ScanController scan: Tv.scan
    readonly property string system: systemBox.currentValue ?? ""
    readonly property bool idle: !scan.running && !scan.hasResult

    onClosed: if (!scan.running && scan.hasResult) scan.discard()

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // Settings, before the search.
        GridLayout {
            visible: dialog.idle
            columns: 2
            columnSpacing: 12
            Layout.fillWidth: true

            Label { text: qsTr("Reception") }
            ComboBox {
                id: systemBox
                Layout.fillWidth: true
                textRole: "text"
                valueRole: "value"
                model: {
                    const names = { dvbt: qsTr("Terrestrial (DVB-T/T2)"), dvbc: qsTr("Cable (DVB-C)"), dvbs: qsTr("Satellite (DVB-S/S2)") }
                    return dialog.scan.systems.map(s => ({ value: s, text: names[s] || s }))
                }
            }

            // Terrestrial
            Label { text: qsTr("Bands"); visible: dialog.system === "dvbt" }
            CheckBox {
                id: vhfBox
                visible: dialog.system === "dvbt"
                text: qsTr("Include VHF (band III)")
            }

            // Cable
            Label { text: qsTr("Frequency"); visible: dialog.system === "dvbc" }
            RowLayout {
                visible: dialog.system === "dvbc"
                TextField { id: cableFreq; placeholderText: qsTr("e.g. 346"); Layout.preferredWidth: 90; validator: DoubleValidator { bottom: 0 } }
                Label { text: qsTr("MHz") }
            }
            Label { text: qsTr("Symbol rate"); visible: dialog.system === "dvbc" }
            RowLayout {
                visible: dialog.system === "dvbc"
                TextField { id: cableSr; text: "6900"; Layout.preferredWidth: 90; validator: IntValidator { bottom: 0 } }
                Label { text: qsTr("kSym/s") }
                ComboBox { id: cableMod; model: ["256qam", "64qam", "128qam"] }
            }
            Label {
                visible: dialog.system === "dvbc"
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.6
                font.pixelSize: 11
                text: qsTr("With a frequency, the search follows the network from there. Without one it tries every channel, which takes long.")
            }

            // Satellite
            Label { text: qsTr("Input"); visible: dialog.system === "dvbs" }
            SpinBox { id: satSrc; visible: dialog.system === "dvbs"; from: 1; to: 4; value: 1 }
            Label { text: qsTr("Transponder"); visible: dialog.system === "dvbs" }
            RowLayout {
                visible: dialog.system === "dvbs"
                TextField { id: satFreq; placeholderText: "11494"; Layout.preferredWidth: 80; validator: DoubleValidator { bottom: 0 } }
                Label { text: qsTr("MHz") }
                ComboBox { id: satPol; model: ["h", "v"]; Layout.preferredWidth: 60 }
                TextField { id: satSr; text: "22000"; Layout.preferredWidth: 70; validator: IntValidator { bottom: 0 } }
                Label { text: qsTr("kSym/s") }
            }
            Label {
                visible: dialog.system === "dvbs"
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.6
                font.pixelSize: 11
                text: qsTr("One known transponder is enough: the search follows the network from there.")
            }
            Label {
                visible: dialog.scan.status !== ""
                Layout.columnSpan: 2
                text: dialog.scan.status
                font.bold: true
            }
            Label {
                visible: dialog.scan.systems.length === 0
                Layout.columnSpan: 2
                text: qsTr("The server does not say which tuners it has.")
            }
        }

        // Progress and results.
        ColumnLayout {
            visible: !dialog.idle
            Layout.fillWidth: true
            spacing: 6

            ProgressBar {
                Layout.fillWidth: true
                value: dialog.scan.progress
                indeterminate: dialog.scan.running && dialog.scan.progress === 0
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: dialog.scan.status; Layout.fillWidth: true; elide: Text.ElideRight }
                Label {
                    visible: dialog.scan.running
                    text: dialog.scan.locked ? qsTr("signal") : ""
                    color: "#4caf50"
                }
            }
            Label {
                text: qsTr("%1 TV, %2 radio on %3 transponders").arg(dialog.scan.tvCount).arg(dialog.scan.radioCount)
                      .arg(dialog.scan.transponderCount)
                font.bold: true
            }
            Frame {
                Layout.fillWidth: true
                Layout.preferredHeight: 200
                padding: 4
                ListView {
                    anchors.fill: parent
                    clip: true
                    model: dialog.scan.found
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Label {
                        required property string modelData
                        text: modelData
                        width: ListView.view.width
                        elide: Text.ElideRight
                        padding: 2
                    }
                }
            }
            Label {
                visible: dialog.scan.hasResult
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.7
                font.pixelSize: 11
                text: Tv.channels.totalCount > 0
                      ? qsTr("Saving keeps your order, names and favourites for channels already in the list. New channels go to the end.")
                      : ""
            }
        }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Start")
            visible: dialog.idle
            enabled: dialog.system !== ""
            onClicked: {
                let options = {}
                if (dialog.system === "dvbt")
                    options = { vhf: vhfBox.checked }
                else if (dialog.system === "dvbc")
                    options = { frequency: Number(cableFreq.text), symbolRate: Number(cableSr.text), modulation: cableMod.currentText }
                else if (dialog.system === "dvbs")
                    options = { src: satSrc.value, frequency: Number(satFreq.text), polarization: satPol.currentText, symbolRate: Number(satSr.text) }
                dialog.scan.start(dialog.system, options)
            }
        }
        Button {
            text: qsTr("Stop")
            visible: dialog.scan.running
            onClicked: dialog.scan.cancel()
        }
        Button {
            text: qsTr("Save %n channel(s)", "", dialog.scan.tvCount + dialog.scan.radioCount)
            visible: dialog.scan.hasResult
            highlighted: true
            onClicked: { dialog.scan.save(); dialog.close() }
        }
        Button {
            text: dialog.scan.hasResult ? qsTr("Discard") : qsTr("Close")
            visible: !dialog.scan.running
            onClicked: { if (dialog.scan.hasResult) dialog.scan.discard(); dialog.close() }
        }
    }
}
