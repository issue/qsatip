// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Asks once whether to look for new versions, and tells about them.
Rectangle {
    id: bar
    readonly property bool asking: UpdateCheck.choice === UpdateCheck.NotAsked
    readonly property bool installing: Updater.busy || Updater.waiting
    readonly property bool wanted: asking || installing || UpdateCheck.announce
    signal closed()

    implicitHeight: row.implicitHeight + 24
    radius: 12
    color: Theme.raised
    border.width: 1
    border.color: Theme.line

    RowLayout {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        x: 14
        width: parent.width - 28
        spacing: 12
        Icon {
            name: "info"
            color: Theme.accentText
            Layout.preferredWidth: 22
            Layout.preferredHeight: 22
        }
        ColumnLayout {
            spacing: 2
            Label {
                Layout.fillWidth: true
                text: bar.asking ? qsTr("Should QSatIP tell you about new versions?")
                                 : qsTr("QSatIP %1 is out").arg(UpdateCheck.newVersion)
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: bar.asking ? qsTr("It asks GitHub once a day. You can change this later in the settings.")
                    : Updater.status ? Updater.status
                    : Updater.waiting ? qsTr("The update is installed after the recording.")
                                      : qsTr("You have %1.").arg(Qt.application.version)
                font.pixelSize: 12
                color: Theme.muted
                wrapMode: Text.Wrap
            }
        }
        Button {
            visible: bar.asking
            text: qsTr("No")
            onClicked: { UpdateCheck.choice = UpdateCheck.No; bar.closed() }
        }
        Button {
            visible: bar.asking
            text: qsTr("Yes")
            highlighted: true
            onClicked: { UpdateCheck.choice = UpdateCheck.Yes; bar.closed() }
        }
        Button {
            visible: !bar.asking
            enabled: !bar.installing
            text: Updater.available ? qsTr("Install update") : qsTr("Open download page")
            highlighted: true
            onClicked: Updater.available ? Updater.install() : Qt.openUrlExternally(UpdateCheck.page)
        }
        IconButton {
            visible: !bar.asking && !bar.installing
            iconName: "close"
            tip: qsTr("Close")
            onClicked: { UpdateCheck.dismiss(); bar.closed() }
        }
    }
}
