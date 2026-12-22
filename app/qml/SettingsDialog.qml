// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

Dialog {
    id: dialog
    title: qsTr("Settings")
    modal: true
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 40)
    standardButtons: Dialog.Close

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label { text: qsTr("Channel logos"); font.bold: true }
        Switch {
            text: qsTr("Load logos from the tv-logos collection")
            checked: Tv.logos.enabled
            onToggled: Tv.logos.enabled = checked
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: 12
            opacity: 0.75
            textFormat: Text.StyledText
            onLinkActivated: (link) => Qt.openUrlExternally(link)
            text: qsTr("Logos come from <a href=\"https://github.com/tv-logo/tv-logos\">github.com/tv-logo/tv-logos</a> "
                       + "and are stored on this computer. They are not part of this app: the collection is free for "
                       + "personal use, and the logos are trademarks of their owners. Only GitHub sees which logos "
                       + "are loaded. The logo of each channel can be chosen in its right-click menu.")
        }
        RowLayout {
            visible: Tv.logos.enabled
            Label {
                Layout.fillWidth: true
                font.pixelSize: 12
                text: Tv.logos.status !== "" ? Tv.logos.status
                    : Tv.logos.ready ? qsTr("%1 logos in the list").arg(Tv.logos.logoCount) : ""
            }
            Button {
                text: qsTr("Reload")
                onClicked: Tv.logos.clearCache()
            }
        }
    }
}
