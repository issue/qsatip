// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

ApplicationWindow {
    id: window
    width: 1200
    height: 720
    visible: true
    title: Tv.channelName ? Tv.channelName + " – " + Qt.application.name : Qt.application.name

    property bool fullScreen: visibility === Window.FullScreen
    // Letter keys are for typing while a text field has focus.
    property bool typing: activeFocusItem instanceof TextInput

    function toggleFullScreen() {
        visibility = fullScreen ? Window.Windowed : Window.FullScreen
    }

    Settings {
        category: "player"
        property alias volume: player.volume
        property alias muted: player.muted
    }

    Shortcut { sequences: ["F", "F11"]; enabled: !window.typing; onActivated: window.toggleFullScreen() }
    Shortcut { sequence: "A"; enabled: !window.typing; onActivated: { player.cycleAudio(); controls.show() } }
    Shortcut { sequence: "S"; enabled: !window.typing; onActivated: { player.cycleSubtitle(); controls.show() } }
    Shortcut { sequence: "M"; enabled: !window.typing; onActivated: player.muted = !player.muted }
    Shortcut { sequences: ["+", "="]; enabled: !window.typing; onActivated: player.volume += 5 }
    Shortcut { sequence: "-"; enabled: !window.typing; onActivated: player.volume -= 5 }
    Shortcut { sequence: "Backspace"; enabled: !window.typing && numberEntry.text === ""; onActivated: Tv.playPrevious() }
    Shortcut { sequence: "Esc"; enabled: window.fullScreen; onActivated: window.visibility = Window.Windowed }
    Shortcut { sequence: "PgUp"; onActivated: Tv.zap(-1) }
    Shortcut { sequence: "PgDown"; onActivated: Tv.zap(1) }
    Shortcut { sequence: "Ctrl+F"; onActivated: { sidebar.visible = true; search.forceActiveFocus() } }

    SplitView {
        anchors.fill: parent

        Pane {
            id: sidebar
            visible: !window.fullScreen
            SplitView.preferredWidth: 320
            SplitView.minimumWidth: 220
            padding: 8

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    ComboBox {
                        id: serverBox
                        Layout.fillWidth: true
                        model: Tv.servers
                        textRole: "name"
                        currentIndex: Tv.currentServer
                        displayText: count === 0 ? qsTr("Looking for servers…") : currentText
                        onActivated: (index) => Tv.selectServer(index)
                    }
                    ToolButton {
                        text: "+"
                        onClicked: addDialog.open()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Add a server by address")
                    }
                }

                TextField {
                    id: search
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search channels")
                    text: Tv.channels.filter
                    onTextChanged: Tv.channels.filter = text
                    Keys.onDownPressed: { channelList.forceActiveFocus(); channelList.currentIndex = 0 }
                    Keys.onReturnPressed: if (channelList.count > 0) Tv.play(Tv.channels.channelOfRow(0))
                }

                ListView {
                    id: channelList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: Tv.channels
                    currentIndex: Tv.channels.rowOfChannel(Tv.currentChannel)
                    highlightMoveDuration: 0
                    ScrollBar.vertical: ScrollBar {}
                    keyNavigationEnabled: true

                    delegate: ItemDelegate {
                        id: row
                        required property int index
                        required property int number
                        required property string name
                        required property string initials
                        required property int channelIndex
                        required property bool playable
                        width: ListView.view.width
                        enabled: playable
                        highlighted: channelIndex === Tv.currentChannel
                        onClicked: Tv.play(channelIndex)

                        contentItem: RowLayout {
                            spacing: 10
                            Label {
                                text: row.number
                                opacity: 0.6
                                horizontalAlignment: Text.AlignRight
                                Layout.preferredWidth: 32
                            }
                            Rectangle {
                                Layout.preferredWidth: 32
                                Layout.preferredHeight: 32
                                radius: 6
                                color: Qt.hsla((row.name.charCodeAt(0) * 37 % 360) / 360, 0.45, 0.45, 1)
                                Label {
                                    anchors.centerIn: parent
                                    text: row.initials
                                    color: "white"
                                    font.bold: true
                                    font.pixelSize: 12
                                }
                            }
                            Label {
                                text: row.name
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                    }

                    Keys.onReturnPressed: Tv.play(Tv.channels.channelOfRow(currentIndex))

                    BusyIndicator {
                        anchors.centerIn: parent
                        running: Tv.loadingChannels
                    }
                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        visible: !Tv.loadingChannels && channelList.count === 0
                        opacity: 0.6
                        text: Tv.servers.count === 0 ? qsTr("No servers found yet. Add one with +.")
                              : search.text ? qsTr("No channel matches") : qsTr("No channels")
                    }
                }
            }
        }

        Rectangle {
            id: videoArea
            color: "black"
            SplitView.fillWidth: true
            focus: true

            Keys.onUpPressed: Tv.zap(-1)
            Keys.onDownPressed: Tv.zap(1)
            Keys.onPressed: (event) => {
                if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9) {
                    numberEntry.add(event.key - Qt.Key_0)
                    event.accepted = true
                } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && numberEntry.text !== "") {
                    numberEntry.commit()
                    event.accepted = true
                }
            }

            MpvItem {
                id: player
                anchors.fill: parent
                Component.onCompleted: Tv.player = player
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                onDoubleClicked: window.toggleFullScreen()
                onClicked: videoArea.forceActiveFocus()
                onPositionChanged: { osd.show(); controls.show() }
            }

            // Channel number being typed.
            Label {
                id: numberEntry
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 24
                visible: text !== ""
                color: "white"
                font.pixelSize: 48
                font.bold: true
                style: Text.Outline
                styleColor: "black"

                function add(digit) {
                    text = text + digit
                    if (text.length >= 4)
                        commit()
                    else
                        numberTimer.restart()
                }
                function commit() {
                    numberTimer.stop()
                    const number = parseInt(text)
                    text = ""
                    if (!Tv.playNumber(number))
                        noChannel.show(number)
                }
                Timer { id: numberTimer; interval: 1500; onTriggered: numberEntry.commit() }
            }
            Label {
                id: noChannel
                anchors.top: numberEntry.bottom
                anchors.right: parent.right
                anchors.margins: 24
                visible: false
                color: "white"
                style: Text.Outline
                styleColor: "black"
                function show(number) {
                    text = qsTr("No channel %1").arg(number)
                    visible = true
                    noChannelTimer.restart()
                }
                Timer { id: noChannelTimer; interval: 2000; onTriggered: noChannel.visible = false }
            }

            PlayerControls {
                id: controls
                player: player
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.margins: 12
                onFullScreenClicked: window.toggleFullScreen()
            }

            // What is going on when there is no picture.
            Label {
                anchors.centerIn: parent
                width: parent.width * 0.8
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: "white"
                font.pixelSize: 18
                visible: !player.videoRunning || Tv.message !== ""
                text: Tv.message !== "" ? Tv.message
                      : Tv.currentChannel < 0 ? qsTr("Pick a channel") : ""
                style: Text.Outline
                styleColor: "#80000000"
            }

            Osd {
                id: osd
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 16
            }

            Connections {
                target: Tv
                function onCurrentChannelChanged() { osd.show() }
            }
        }
    }

    Dialog {
        id: addDialog
        title: qsTr("Add server")
        anchors.centerIn: parent
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: addressField.forceActiveFocus()
        onAccepted: { Tv.addServer(addressField.text); addressField.text = "" }

        ColumnLayout {
            Label { text: qsTr("IP address, host:port or the URL of desc.xml") }
            TextField {
                id: addressField
                Layout.preferredWidth: 320
                placeholderText: "192.168.1.10"
                onAccepted: addDialog.accept()
            }
        }
    }
}
