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
    property bool stayOnTop: false
    // A small borderless window on top with only the picture.
    property bool mini: false
    property rect normalGeometry

    onStayOnTopChanged: updateFlags()
    onMiniChanged: {
        if (mini) {
            if (fullScreen)
                visibility = Window.Windowed
            normalGeometry = Qt.rect(x, y, width, height)
            updateFlags()
            width = 480
            height = 270
        } else {
            updateFlags()
            x = normalGeometry.x
            y = normalGeometry.y
            width = normalGeometry.width
            height = normalGeometry.height
        }
    }
    function updateFlags() {
        let f = Qt.Window
        if (stayOnTop || mini)
            f |= Qt.WindowStaysOnTopHint
        if (mini)
            f |= Qt.FramelessWindowHint
        flags = f
    }
    // Letter keys are for typing while a text field has focus.
    property bool typing: activeFocusItem instanceof TextInput

    function toggleFullScreen() {
        if (mini)
            mini = false
        visibility = fullScreen ? Window.Windowed : Window.FullScreen
    }

    Settings {
        category: "player"
        property alias volume: player.volume
        property alias muted: player.muted
        property alias deinterlace: player.deinterlace
        property alias hardwareDecoding: player.hardwareDecoding
        property alias audioLanguage: player.audioLanguage
        property alias subtitleLanguage: player.subtitleLanguage
        property alias audioDevice: player.audioDevice
        property alias timeshiftMinutes: player.timeshiftMinutes
    }
    Settings {
        id: channelSettings
        category: "channels"
        property bool hdOnly: false
        property int access: 0
        Component.onCompleted: {
            Tv.channels.hdOnly = hdOnly
            Tv.channels.access = access
        }
    }
    Connections {
        target: Tv.channels
        function onFilterChanged() {
            channelSettings.hdOnly = Tv.channels.hdOnly
            channelSettings.access = Tv.channels.access
        }
    }

    Shortcut { sequences: ["F", "F11"]; enabled: !window.typing; onActivated: window.toggleFullScreen() }
    Shortcut { sequence: "G"; enabled: !window.typing; onActivated: guideGrid.visible ? guideGrid.close() : guideGrid.open() }
    Shortcut { sequence: "I"; enabled: !window.typing; onActivated: guide.visible ? guide.close() : guide.open() }
    Shortcut { sequence: "Z"; enabled: !window.typing; onActivated: player.fill = !player.fill }
    Shortcut { sequence: "Shift+T"; enabled: !window.typing; onActivated: window.stayOnTop = !window.stayOnTop }
    Shortcut {
        sequence: "T"
        enabled: !window.typing && !teletext.visible
        onActivated: Tv.teletext.available ? teletext.open() : Tv.showMessage(qsTr("This channel has no teletext"))
    }
    Shortcut { sequence: "P"; enabled: !window.typing; onActivated: window.mini = !window.mini }
    Shortcut { sequence: "D"; enabled: !window.typing; onActivated: streamInfo.toggle() }
    Shortcut { sequence: "R"; enabled: !window.typing; onActivated: Tv.toggleRecording() }
    Shortcut { sequence: "Ctrl+R"; onActivated: recordingsDialog.open() }
    Shortcut { sequence: "A"; enabled: !window.typing; onActivated: { player.cycleAudio(); controls.show() } }
    Shortcut { sequence: "S"; enabled: !window.typing; onActivated: { player.cycleSubtitle(); controls.show() } }
    Shortcut { sequence: "M"; enabled: !window.typing; onActivated: player.muted = !player.muted }
    Shortcut { sequences: ["+", "="]; enabled: !window.typing; onActivated: player.volume += 5 }
    Shortcut { sequence: "-"; enabled: !window.typing; onActivated: player.volume -= 5 }
    Shortcut { sequence: "Backspace"; enabled: !window.typing && numberEntry.text === ""; onActivated: Tv.playPrevious() }
    Shortcut { sequence: "Esc"; enabled: window.fullScreen || window.mini; onActivated: window.mini ? window.mini = false : window.visibility = Window.Windowed }
    Shortcut { sequence: "PgUp"; onActivated: Tv.zap(-1) }
    Shortcut { sequence: "PgDown"; onActivated: Tv.zap(1) }
    Shortcut { sequence: StandardKey.Preferences; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Ctrl+F"; onActivated: { sidebar.visible = true; sidebar.focusSearch() } }

    SplitView {
        anchors.fill: parent

        ChannelSidebar {
            id: sidebar
            visible: !window.fullScreen && !window.mini
            SplitView.preferredWidth: 320
            SplitView.minimumWidth: 220
            onAddServerRequested: addDialog.open()
            onScanRequested: scanDialog.open()
            onSettingsRequested: settingsDialog.open()
            onServerDetailsRequested: serverDialog.openFor(Tv.currentServer)
            onRecordingsRequested: recordingsDialog.open()
        }

        Rectangle {
            id: videoArea
            color: "black"
            SplitView.fillWidth: true
            focus: true

            Keys.onUpPressed: Tv.zap(-1)
            Keys.onDownPressed: Tv.zap(1)
            Keys.onSpacePressed: { player.paused = !player.paused; controls.show() }
            Keys.onLeftPressed: (event) => { player.seekBy(event.modifiers & Qt.ShiftModifier ? -60 : -10); controls.show() }
            Keys.onRightPressed: (event) => { player.seekBy(event.modifiers & Qt.ShiftModifier ? 60 : 10); controls.show() }
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_End) {
                    player.goLive()
                    controls.show()
                    event.accepted = true
                } else if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9) {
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
                onDoubleClicked: window.mini ? window.mini = false : window.toggleFullScreen()
                onClicked: videoArea.forceActiveFocus()
                // The small window has no title bar: drag it by the picture.
                onPressed: if (window.mini) window.startSystemMove()
                onPositionChanged: { osd.show(); if (!window.mini) controls.show() }
            }

            // The channel that plays is being recorded.
            Label {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.margins: 16
                visible: Tv.recordingCurrent
                text: "● REC"
                color: "#ff4040"
                font.bold: true
                style: Text.Outline
                styleColor: "black"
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
                onGuideClicked: guideGrid.visible ? guideGrid.close() : guideGrid.open()
                onInfoClicked: streamInfo.toggle()
                stayOnTop: window.stayOnTop
                onStayOnTopClicked: window.stayOnTop = !window.stayOnTop
                onTeletextClicked: teletext.open()
                onMiniClicked: window.mini = true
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

            TeletextPanel {
                id: teletext
                anchors.fill: parent
                z: 4
                onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
                Connections {
                    target: Tv
                    function onCurrentChannelChanged() { if (!Tv.teletext.available) teletext.close() }
                }
            }

            StreamInfo {
                id: streamInfo
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 12
                width: Math.min(implicitWidth, parent.width - 24)
                z: 3
            }

            GuidePanel {
                id: guide
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: Math.min(440, parent.width * 0.5)
                z: 2
                onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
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

    GuideGrid {
        id: guideGrid
        anchors.fill: parent
        z: 10
        onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
        onChannelInfoRequested: (index) => { guideGrid.close(); guide.openFor(index) }
    }

    ScanDialog {
        id: scanDialog
    }

    SettingsDialog {
        id: settingsDialog
        player: player
        onServerDetailsRequested: (row) => serverDialog.openFor(row)
    }

    ServerDialog {
        id: serverDialog
    }

    RecordingsDialog {
        id: recordingsDialog
    }

    // A recording or live TV found no free tuner.
    Dialog {
        id: conflictDialog
        modal: true
        anchors.centerIn: parent
        width: Math.min(460, parent.width - 40)
        title: qsTr("No free tuner")
        property string recordingId: ""
        property string text: ""
        property bool liveBlocked: false
        footer: DialogButtonBox {
            Button {
                text: conflictDialog.liveBlocked ? qsTr("Stop the recordings") : qsTr("Stop watching and record")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: conflictDialog.liveBlocked ? qsTr("Keep recording") : qsTr("Keep watching")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: {
            if (liveBlocked) {
                for (const r of Tv.recorder.recordings)
                    if (r.state === "recording") Tv.recorder.stop(r.id)
                Tv.playPrevious()
            } else {
                Tv.stop()
                Tv.recorder.retry(recordingId)
            }
        }
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: conflictDialog.text
        }
    }
    Connections {
        target: Tv.recorder
        function onConflict(id, title, holders) {
            conflictDialog.recordingId = id
            conflictDialog.liveBlocked = false
            conflictDialog.text = holders.length > 0
                ? qsTr("“%1” cannot start: the server's tuner is in use by %2. The recording tries again every 30 seconds.").arg(title).arg(holders.join(", "))
                : qsTr("“%1” cannot start: the server has no free tuner. The recording tries again every 30 seconds.").arg(title)
            conflictDialog.open()
        }
    }
    Connections {
        target: Tv
        function onTunerConflict(holders) {
            if (holders.length === 0 || Tv.recorder.activeCount === 0)
                return
            conflictDialog.liveBlocked = true
            conflictDialog.text = qsTr("This channel needs another tuner, but the server's tuner is in use by %1.").arg(holders.join(", "))
            conflictDialog.open()
        }
    }

    WelcomeDialog {
        id: welcome
        onScanRequested: scanDialog.open()
        // Only before any server was ever picked.
        Component.onCompleted: if (!done && !Tv.hadServer) open()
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
