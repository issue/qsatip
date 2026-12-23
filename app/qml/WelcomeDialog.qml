// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// First start: pick a server, see its tuners, then get channels.
ToolWindow {
    id: dialog
    modality: Qt.ApplicationModal
    width: 560
    height: 600
    minimumWidth: 460
    minimumHeight: 420
    title: qsTr("Welcome")
    // Closing it counts as skipping, so it does not come back.
    onClosing: setupSettings.done = true

    signal scanRequested()

    property bool done: setupSettings.done
    property int page: 0

    function finish() {
        setupSettings.done = true
        close()
    }

    Settings {
        id: setupSettings
        category: "setup"
        property bool done: false
    }

    StackLayout {
        anchors.fill: parent
        anchors.margins: 16
        currentIndex: dialog.page

        // Servers.
        ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Pick the SAT>IP server to watch from. Servers on this network show up by themselves.")
            }
            ListView {
                id: serverList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: Tv.servers
                currentIndex: Tv.currentServer
                delegate: ItemDelegate {
                    required property int index
                    required property string name
                    required property string host
                    required property string tuners
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    text: name + "  ·  " + host + (tuners ? "\n" + tuners : "")
                    onClicked: Tv.selectServer(index)
                    onDoubleClicked: { Tv.selectServer(index); dialog.page = 1 }
                }
                RowLayout {
                    anchors.centerIn: parent
                    visible: serverList.count === 0
                    BusyIndicator { running: parent.visible }
                    Label { text: qsTr("Looking for servers…"); opacity: 0.7 }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: address
                    Layout.fillWidth: true
                    placeholderText: qsTr("Or enter an address: 192.168.1.10, host:port or desc.xml URL")
                    onAccepted: addButton.clicked()
                }
                Button {
                    id: addButton
                    text: qsTr("Add")
                    enabled: address.text.trim() !== ""
                    onClicked: { Tv.addServer(address.text.trim()); address.text = "" }
                }
            }
            Label {
                visible: Tv.message !== ""
                text: Tv.message
                opacity: 0.7
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }

        // Tuners and what next.
        ColumnLayout {
            spacing: 10
            readonly property var info: dialog.page === 1 ? Tv.serverDetails(Tv.currentServer) : ({})
            Label {
                text: parent.info.name || ""
                font.bold: true
                font.pixelSize: 16
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Tuners: %1").arg(parent.info.tuners || "")
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: Tv.channels.totalCount > 0
                      ? qsTr("The server offers a list of %n channel(s). You can use it as it is, or search for "
                             + "channels yourself: a search finds what the antenna or cable actually receives, with "
                             + "names, radio and the programme guide.", "", Tv.channels.totalCount)
                      : qsTr("Search for channels to fill the list.")
            }
            AntennaSetup {
                visible: Tv.scan.systems.includes("dvbs")
                Layout.fillWidth: true
            }
            Item { Layout.fillHeight: true }
            Button {
                text: qsTr("Search for channels")
                highlighted: true
                Layout.fillWidth: true
                onClicked: { dialog.finish(); dialog.scanRequested() }
            }
            Button {
                visible: Tv.channels.totalCount > 0
                text: qsTr("Use the server's list")
                Layout.fillWidth: true
                onClicked: dialog.finish()
            }
        }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Skip")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            visible: dialog.page === 0
        }
        Button {
            text: qsTr("Back")
            visible: dialog.page === 1
            onClicked: dialog.page = 0
        }
        Button {
            text: qsTr("Next")
            visible: dialog.page === 0
            enabled: Tv.currentServer >= 0
            highlighted: true
            onClicked: dialog.page = 1
        }
        onRejected: dialog.finish()
    }
}
