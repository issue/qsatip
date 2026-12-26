// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Channel search on the current server.
ToolWindow {
    id: dialog
    title: qsTr("Search for channels")
    // It needs the tuner, so the rest of the app waits.
    modality: Qt.ApplicationModal
    width: 560
    height: 520
    minimumWidth: 480
    minimumHeight: 400
    // Esc can't stop a running search by accident; closing the window does.
    closeOnEscape: !scan.running
    onClosing: {
        if (scan.running)
            scan.cancel()
        if (scan.hasResult)
            scan.discard()
    }

    readonly property ScanController scan: Tv.scan

    // Green once the tuner has locked.
    component SignalBar: Rectangle {
        property int percent
        Layout.fillWidth: true
        implicitHeight: 6
        radius: 3
        color: Qt.alpha(dialog.palette.windowText, 0.15)
        Rectangle {
            width: parent.width * Math.min(parent.percent, 100) / 100
            height: parent.height
            radius: 3
            color: dialog.scan.locked ? "#4caf50" : "#e0a030"
        }
    }
    component SignalValue: Label {
        property int percent
        Layout.preferredWidth: 44
        horizontalAlignment: Text.AlignRight
        // Some servers report nothing before the tuner locks.
        text: dialog.scan.level > 0 || dialog.scan.quality > 0 ? percent + " %" : "–"
    }
    readonly property string system: systemBox.currentValue ?? ""
    readonly property bool idle: !scan.running && !scan.hasResult


    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 22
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

            // Terrestrial and cable: a region from the tuning tables.
            Label { text: qsTr("Country"); visible: dialog.system === "dvbt" || dialog.system === "dvbc" }
            ComboBox {
                id: countryBox
                visible: dialog.system === "dvbt" || dialog.system === "dvbc"
                Layout.fillWidth: true
                readonly property var items: dialog.system === "dvbt" || dialog.system === "dvbc"
                                             ? dialog.scan.countries(dialog.system) : []
                model: [dialog.system === "dvbc" ? qsTr("Other: enter a frequency") : qsTr("Any: search all channels")]
                       .concat(items.map(c => c.name))
                readonly property string code: currentIndex > 0 ? items[currentIndex - 1].code : ""
                function reset() {
                    const c = dialog.scan.defaultCountry(dialog.system)
                    currentIndex = Math.max(0, items.findIndex(i => i.code === c) + 1)
                }
                onItemsChanged: reset()
            }
            Label { text: dialog.system === "dvbc" ? qsTr("Provider") : qsTr("Region"); visible: countryBox.visible && countryBox.code !== "" }
            ComboBox {
                id: regionBox
                visible: countryBox.visible && countryBox.code !== ""
                Layout.fillWidth: true
                readonly property var items: countryBox.code !== "" ? dialog.scan.regions(dialog.system, countryBox.code) : []
                model: items.map(r => r.name)
                readonly property string file: visible && currentIndex >= 0 ? (items[currentIndex] || {}).file || "" : ""
            }
            Label {
                visible: regionBox.visible
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.6
                font.pixelSize: 11
                text: qsTr("Starts from the known frequencies of the region. The data can be old; if nothing turns up, search all channels instead.")
            }
            Label { text: qsTr("Bands"); visible: dialog.system === "dvbt" && countryBox.code === "" }
            CheckBox {
                id: vhfBox
                visible: dialog.system === "dvbt" && countryBox.code === ""
                text: qsTr("Include VHF (band III)")
            }

            // Cable by hand
            Label { text: qsTr("Frequency"); visible: dialog.system === "dvbc" && countryBox.code === "" }
            RowLayout {
                visible: dialog.system === "dvbc" && countryBox.code === ""
                TextField { id: cableFreq; placeholderText: qsTr("e.g. 346"); Layout.preferredWidth: 90; validator: DoubleValidator { bottom: 0 } }
                Label { text: qsTr("MHz") }
            }
            Label { text: qsTr("Symbol rate"); visible: dialog.system === "dvbc" && countryBox.code === "" }
            RowLayout {
                visible: dialog.system === "dvbc" && countryBox.code === ""
                TextField { id: cableSr; text: "6900"; Layout.preferredWidth: 90; validator: IntValidator { bottom: 0 } }
                Label { text: qsTr("kSym/s") }
                ComboBox { id: cableMod; model: ["256qam", "64qam", "128qam"] }
            }
            Label {
                visible: dialog.system === "dvbc" && countryBox.code === ""
                Layout.columnSpan: 2
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.6
                font.pixelSize: 11
                text: qsTr("With a frequency, the search follows the network from there. Without one it tries every channel, which takes long.")
            }

            // Satellite: an input with its position, or a transponder by hand.
            Label { text: qsTr("Input"); visible: dialog.system === "dvbs" }
            RowLayout {
                visible: dialog.system === "dvbs"
                Layout.fillWidth: true
                ComboBox {
                    id: satInput
                    Layout.fillWidth: true
                    model: dialog.scan.antenna.map((o, i) => qsTr("Input %1: %2").arg(i + 1)
                                                   .arg(o === null || o === undefined ? qsTr("not set") : dialog.scan.positionName(o)))
                    currentIndex: Math.max(0, dialog.scan.antenna.findIndex(o => o !== null && o !== undefined))
                }
                Button {
                    text: qsTr("Antenna…")
                    onClicked: antennaPopup.open()
                }
            }
            Label { text: qsTr("Start"); visible: dialog.system === "dvbs" }
            CheckBox {
                id: ownTransponder
                visible: dialog.system === "dvbs"
                text: qsTr("From a transponder I enter")
            }
            Label { text: qsTr("Transponder"); visible: dialog.system === "dvbs" && ownTransponder.checked }
            RowLayout {
                visible: dialog.system === "dvbs" && ownTransponder.checked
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
                text: ownTransponder.checked ? qsTr("One known transponder is enough: the search follows the network from there.")
                                             : qsTr("Starts from the known transponders of the satellite and follows the network.")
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
            Layout.fillHeight: true
            spacing: 6

            ProgressBar {
                Layout.fillWidth: true
                value: dialog.scan.progress
                indeterminate: dialog.scan.running && dialog.scan.progress === 0
            }
            Label { text: dialog.scan.status; Layout.fillWidth: true; elide: Text.ElideRight }
            GridLayout {
                visible: dialog.scan.running
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 10
                rowSpacing: 4
                Label { text: qsTr("Signal") }
                SignalBar { percent: dialog.scan.level }
                SignalValue { percent: dialog.scan.level }
                Label { text: qsTr("Quality") }
                SignalBar { percent: dialog.scan.quality }
                SignalValue { percent: dialog.scan.quality }
            }
            Label {
                text: qsTr("%1 TV, %2 radio on %3 transponders").arg(dialog.scan.tvCount).arg(dialog.scan.radioCount)
                      .arg(dialog.scan.transponderCount)
                font.bold: true
            }
            Frame {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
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
        // Keeps the settings at the top.
        Item {
            visible: dialog.idle
            Layout.fillHeight: true
        }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Start")
            visible: dialog.idle
            // The search needs the tuner for itself.
            enabled: dialog.system !== "" && Tv.recorder.activeCount === 0
            ToolTip.visible: hovered && Tv.recorder.activeCount > 0
            ToolTip.text: qsTr("A recording is running")
            onClicked: {
                let options = {}
                if (dialog.system === "dvbt")
                    options = regionBox.file !== "" ? { region: regionBox.file } : { vhf: vhfBox.checked }
                else if (dialog.system === "dvbc")
                    options = regionBox.file !== "" ? { region: regionBox.file }
                            : { frequency: Number(cableFreq.text), symbolRate: Number(cableSr.text), modulation: cableMod.currentText }
                else if (dialog.system === "dvbs")
                    options = ownTransponder.checked
                            ? { src: satInput.currentIndex + 1, frequency: Number(satFreq.text), polarization: satPol.currentText, symbolRate: Number(satSr.text) }
                            : { src: satInput.currentIndex + 1 }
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

    Popup {
        id: antennaPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(520, parent.width - 40)
        padding: 16
        contentItem: ColumnLayout {
            Label { text: qsTr("Antenna"); font.bold: true }
            AntennaSetup { Layout.fillWidth: true }
            Button { text: qsTr("Done"); Layout.alignment: Qt.AlignRight; onClicked: antennaPopup.close() }
        }
    }
}
