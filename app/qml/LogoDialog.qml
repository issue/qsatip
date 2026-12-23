// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Choosing a channel's logo by hand from the collection.
Dialog {
    id: dialog
    title: qsTr("Logo for %1").arg(channelName)
    modal: true
    anchors.centerIn: parent
    width: Math.min(640, parent.width - 40)
    height: Math.min(560, parent.height - 40)
    standardButtons: Dialog.Close

    property int channelIndex: -1
    property string channelName
    property string choice
    property var items: []

    function openFor(index, name) {
        channelIndex = index
        channelName = name
        choice = Tv.channels.logoChoice(index)
        searchField.text = ""
        items = Tv.channels.logoCandidates(index)
        open()
    }
    function choose(path) {
        Tv.channels.setLogo(channelIndex, path)
        close()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Label {
            visible: !Tv.logos.enabled
            text: qsTr("Logos are switched off in the settings.")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("Search all %1 logos").arg(Tv.logos.logoCount)
                onTextChanged: searchTimer.restart()
                Timer {
                    id: searchTimer
                    interval: 250
                    onTriggered: dialog.items = searchField.text.length > 1 ? Tv.logos.search(searchField.text)
                                                                            : Tv.channels.logoCandidates(dialog.channelIndex)
                }
            }
            Button {
                text: qsTr("Automatic")
                highlighted: dialog.choice === ""
                onClicked: dialog.choose("")
            }
            Button {
                text: qsTr("No logo")
                highlighted: dialog.choice === "none"
                onClicked: dialog.choose("none")
            }
        }

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            cellWidth: 150
            cellHeight: 100
            model: dialog.items
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: cell
                required property var modelData
                width: grid.cellWidth - 6
                height: grid.cellHeight - 6
                highlighted: dialog.choice === modelData.path
                onClicked: dialog.choose(modelData.path)
                ToolTip.visible: hovered
                ToolTip.text: modelData.path
                contentItem: ColumnLayout {
                    Rectangle {
                        color: "#202020"
                        radius: 6
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Image {
                            anchors.fill: parent
                            anchors.margins: 6
                            source: cell.modelData.url
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            sourceSize.height: 128
                        }
                    }
                    Label {
                        text: cell.modelData.path.split("/").pop().replace(".png", "")
                        font.pixelSize: 10
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: grid.count === 0
                opacity: 0.6
                text: Tv.logos.ready ? qsTr("Nothing found. Search by name above.") : Tv.logos.status || qsTr("The logo list is not loaded.")
            }
        }
    }
}
