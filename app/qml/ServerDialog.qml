// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// What a server says about itself.
Dialog {
    id: dialog
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 40)
    standardButtons: Dialog.Close
    title: info.name || qsTr("Server")

    property var info: ({})

    function openFor(row) {
        info = Tv.serverDetails(row)
        open()
    }

    component Key: Label {
        opacity: 0.7
        Layout.alignment: Qt.AlignTop
    }
    component Value: Label {
        Layout.fillWidth: true
        wrapMode: Text.WrapAnywhere
        textFormat: Text.PlainText
    }

    ColumnLayout {
        anchors.fill: parent
        GridLayout {
            columns: 2
            columnSpacing: 14
            rowSpacing: 4
            Layout.fillWidth: true
            Key { text: qsTr("Tuners") }
            Value { text: dialog.info.tuners || "" }
            Key { text: qsTr("Model") }
            Value { text: dialog.info.model || "" }
            Key { text: qsTr("Manufacturer") }
            Value { text: dialog.info.manufacturer || "" }
            Key { text: qsTr("Description") }
            Value { text: dialog.info.description || "" }
            Key { text: qsTr("Serial number") }
            Value { text: dialog.info.serial || "" }
            Key { text: qsTr("Software") }
            Value { text: dialog.info.server || "" }
            Key { text: qsTr("UUID") }
            Value { text: dialog.info.uuid || "" }
            Key { text: qsTr("Addresses") }
            Value { text: dialog.info.locations || "" }
            Key { text: qsTr("BOOTID / CONFIGID") }
            Value { text: (dialog.info.bootId || "") + " / " + (dialog.info.configId || "") }
            Key { text: qsTr("DEVICEID") }
            Value { text: dialog.info.deviceId || "" }
            Key { text: qsTr("Last seen") }
            Value { text: (dialog.info.lastSeen || "") + (dialog.info.manual ? "  " + qsTr("(added by hand)") : "") }
        }
        Button {
            visible: !!dialog.info.web
            text: qsTr("Open the server's web page")
            onClicked: Qt.openUrlExternally(dialog.info.web)
        }
    }
}
