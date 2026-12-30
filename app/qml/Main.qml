// SPDX-FileCopyrightText: 2026 Baris Altuncay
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
    visible: !startHidden
    title: Tv.channelName ? Tv.channelName + " – " + Qt.application.displayName : Qt.application.displayName

    property bool fullScreen: visibility === Window.FullScreen
    // Full screen and run with arrow keys, OK and Back, as on a TV.
    property bool tvMode: false
    font.pixelSize: tvMode ? 20 : Qt.application.font.pixelSize
    onTvModeChanged: {
        if (tvMode) {
            mini = false
            visibility = Window.FullScreen
        } else {
            visibility = Window.Windowed
        }
        uiSettings.tvMode = tvMode
    }
    Component.onCompleted: tvMode = uiSettings.tvMode || Qt.application.arguments.indexOf("--tv") >= 0
    Settings {
        id: uiSettings
        category: "ui"
        property bool tvMode: false
        property bool tray: false
        property bool trayHintShown: false
        property bool channelList: true
    }

    // Tray: closing the window hides it, so planned recordings still run.
    readonly property bool startHidden: Qt.application.arguments.indexOf("--hidden") >= 0
    property bool quitting: false
    readonly property var pendingRecordings: Tv.recorder.recordings.filter(r => r.state === "scheduled" || r.state === "recording")
    function quitApp() {
        quitting = true
        Qt.quit()
    }
    function hideToTray() {
        Tv.stop()
        if (tvMode)
            tvMode = false
        hide()
        if (!uiSettings.trayHintShown) {
            uiSettings.trayHintShown = true
            trayIcon.showMessage(Qt.application.displayName,
                                 qsTr("Keeps running in the tray, so recordings go on. Quit from the tray menu."))
        }
    }
    function showFromTray() {
        show()
        raise()
        requestActivate()
        if (Tv.currentChannel >= 0 && !Tv.streaming)
            Tv.play(Tv.currentChannel)
    }
    onClosing: (close) => {
        if (quitting)
            return
        if (uiSettings.tray) {
            close.accepted = false
            hideToTray()
        } else if (pendingRecordings.length > 0) {
            close.accepted = false
            quitDialog.open()
        }
    }

    // An update quits the app, but not during a recording or shortly before one.
    Timer {
        interval: 1000
        running: Updater.waiting
        repeat: true
        onTriggered: {
            const soon = Date.now() + (Tv.recorder.padBefore + 30) * 60000
            if (!window.pendingRecordings.some(r => r.state === "recording" || r.startMs < soon))
                Updater.restart()
        }
    }
    Connections {
        target: Updater
        function onQuitting() { window.quitting = true }
    }

    TrayIcon {
        id: trayIcon
        visible: uiSettings.tray || window.startHidden || !window.visible
        onShowRequested: window.showFromTray()
        onRecordingsRequested: { window.showFromTray(); window.openRecordings() }
        onQuitRequested: window.quitApp()
    }

    Dialog {
        id: quitDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Recordings are planned")
        // Wide enough for the three buttons.
        width: Math.min(parent.width - 40, Math.max(460, footer.implicitWidth))
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            // Set only when shown: wrapped text in a closed popup gives binding loops.
            text: quitDialog.visible ? qsTr("Recordings only run while the app is open. Keep it running in the tray instead?") : ""
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Keep running in the tray")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTr("Quit")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: { quitDialog.close(); window.quitApp() }
            }
            Button {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: { uiSettings.tray = true; window.hideToTray() }
    }
    // Something over the picture that takes the keys.
    readonly property bool overlayOpen: channelOverlay.visible || tvMenu.visible || teletext.visible
                                        || redButton.visible
                                        || guide.visible || guideGrid.visible || recordingsPage.visible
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
            width = 640
            height = 360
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
    // Shows the controls when the mouse really moves: Qt also sends hover
    // events at the same spot when items under the pointer change, as when
    // the controls fade out.
    property point lastPointer: Qt.point(-1, -1)
    function pointerMoved(x, y) {
        if (Math.abs(x - lastPointer.x) + Math.abs(y - lastPointer.y) < 3)
            return
        lastPointer = Qt.point(x, y)
        controls.show()
    }

    // Letter keys are for typing while a text field has focus.
    property bool typing: activeFocusItem instanceof TextInput

    // Stop by the user: back to the window with the channel list, and a way
    // to start the channel again.
    property bool stopped: false
    function stopWatching() {
        Tv.stop()
        stopped = true
        // TV mode stays full screen and offers its own channel list.
        if (tvMode) {
            channelOverlay.open()
            return
        }
        if (mini)
            mini = false
        if (fullScreen)
            visibility = Window.Windowed
        uiSettings.channelList = true
    }
    Connections {
        target: Tv
        function onStatsChanged() { if (Tv.streaming) window.stopped = false }
        function onCurrentChannelChanged() { window.stopped = false }
        function onPlayingFileChanged() { window.stopped = false }
    }

    // The guide and the recordings are pages over the same place.
    function toggleGuide() {
        if (guideGrid.visible) {
            guideGrid.close()
        } else {
            recordingsPage.close()
            guideGrid.open()
        }
    }
    function openRecordings() {
        guideGrid.close()
        recordingsPage.open()
    }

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
    Shortcut { sequence: "G"; enabled: !window.typing && !redButton.visible; onActivated: window.toggleGuide() }
    Shortcut { sequence: "I"; enabled: !window.typing; onActivated: guide.visible ? guide.close() : guide.open() }
    Shortcut { sequence: "Z"; enabled: !window.typing; onActivated: player.fill = !player.fill }
    Shortcut { sequence: "Shift+T"; enabled: !window.typing; onActivated: window.stayOnTop = !window.stayOnTop }
    Shortcut {
        sequence: "T"
        enabled: !window.typing && !teletext.visible
        onActivated: Tv.teletext.available ? teletext.open() : Tv.showMessage(qsTr("This channel has no teletext"))
    }
    Shortcut { sequence: "H"; enabled: !window.typing; onActivated: redButton.visible ? redButton.close() : redButton.open() }
    Shortcut { sequence: "P"; enabled: !window.typing; onActivated: window.mini = !window.mini }
    Shortcut { sequence: "D"; enabled: !window.typing; onActivated: streamInfo.toggle() }
    Shortcut { sequence: "R"; enabled: !window.typing && !redButton.visible; onActivated: Tv.toggleRecording() }
    Shortcut { sequence: "Ctrl+R"; onActivated: recordingsPage.visible ? recordingsPage.close() : window.openRecordings() }
    Shortcut { sequence: "A"; enabled: !window.typing; onActivated: { player.cycleAudio(); controls.show() } }
    Shortcut { sequence: "S"; enabled: !window.typing; onActivated: { player.cycleSubtitle(); controls.show() } }
    Shortcut { sequence: "X"; enabled: !window.typing; onActivated: window.stopWatching() }
    Shortcut { sequence: "M"; enabled: !window.typing; onActivated: player.muted = !player.muted }
    Shortcut { sequences: ["+", "="]; enabled: !window.typing; onActivated: player.volume += 5 }
    Shortcut { sequence: "-"; enabled: !window.typing; onActivated: player.volume -= 5 }
    Shortcut { sequence: "Backspace"; enabled: !window.typing && numberEntry.text === "" && !redButton.visible; onActivated: Tv.playPrevious() }
    Shortcut { sequence: "Esc"; enabled: (window.fullScreen || window.mini) && !window.tvMode && !redButton.visible; onActivated: window.mini ? window.mini = false : window.visibility = Window.Windowed }
    Shortcut { sequence: "F10"; onActivated: window.tvMode = !window.tvMode }
    Shortcut { sequence: "PgUp"; onActivated: Tv.zap(-1) }
    Shortcut { sequence: "PgDown"; onActivated: Tv.zap(1) }
    Shortcut { sequences: [StandardKey.Preferences]; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Ctrl+F"; onActivated: { uiSettings.channelList = true; sidebar.focusSearch() } }

    // Only the picture in full screen and in the small window.
    readonly property bool bare: fullScreen || mini
    color: Theme.ground

    NavRail {
        id: rail
        visible: !window.bare
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        guideOpen: guideGrid.visible
        recordingsOpen: recordingsPage.visible
        onTvClicked: {
            if (guideGrid.visible || recordingsPage.visible) {
                guideGrid.close()
                recordingsPage.close()
            } else {
                uiSettings.channelList = !uiSettings.channelList
            }
        }
        onGuideClicked: window.toggleGuide()
        onRecordingsClicked: recordingsPage.visible ? recordingsPage.close() : window.openRecordings()
        onSettingsClicked: settingsDialog.open()
    }

    SplitView {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.left: rail.visible ? rail.right : parent.left
        handle: Item { implicitWidth: 1 }

        ChannelSidebar {
            id: sidebar
            visible: uiSettings.channelList && !window.bare
            SplitView.preferredWidth: 330
            SplitView.minimumWidth: 260
            onScanRequested: scanDialog.open()
            onServerDetailsRequested: serverDialog.openFor(Tv.currentServer)
            onTvModeRequested: window.tvMode = true
            onHideRequested: uiSettings.channelList = false
        }

        // The picture, with the next programmes under it in the window.
        ColumnLayout {
            SplitView.fillWidth: true
            spacing: 18

        UpdateBar {
            visible: wanted && !window.bare && !window.tvMode && !welcome.visible
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.bottomMargin: -18
            onClosed: videoArea.forceActiveFocus()
        }

        Rectangle {
            id: videoArea
            color: "black"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: window.bare ? 0 : 20
            Layout.bottomMargin: window.bare || !upNext.visible ? (window.bare ? 0 : 20) : 0
            focus: true

            Keys.onUpPressed: Tv.zap(-1)
            Keys.onDownPressed: Tv.zap(1)
            Keys.onSpacePressed: { player.paused = !player.paused; controls.show() }
            Keys.onLeftPressed: (event) => { player.seekBy(event.modifiers & Qt.ShiftModifier ? -60 : -10); controls.show() }
            Keys.onRightPressed: (event) => { player.seekBy(event.modifiers & Qt.ShiftModifier ? 60 : 10); controls.show() }
            Keys.onPressed: (event) => {
                const k = event.key
                if (k === Qt.Key_End) {
                    player.goLive()
                    controls.show()
                } else if (k >= Qt.Key_0 && k <= Qt.Key_9) {
                    numberEntry.add(k - Qt.Key_0)
                } else if ((k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Select) && numberEntry.text !== "") {
                    numberEntry.commit()
                } else if ((k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Select) && window.tvMode) {
                    channelOverlay.open()
                } else if ((k === Qt.Key_Escape || k === Qt.Key_Back || k === Qt.Key_Menu) && window.tvMode) {
                    tvMenu.open()
                } else if (k === Qt.Key_Menu) {
                    tvMenu.open()
                // Remote control keys.
                } else if (k === Qt.Key_ChannelUp) {
                    Tv.zap(-1)
                } else if (k === Qt.Key_ChannelDown) {
                    Tv.zap(1)
                } else if (k === Qt.Key_LastNumberRedial) {
                    Tv.playPrevious()
                } else if (k === Qt.Key_Guide) {
                    guideGrid.open()
                } else if (k === Qt.Key_Info) {
                    guide.visible ? guide.close() : guide.open()
                } else if (k === Qt.Key_MediaRecord) {
                    Tv.toggleRecording()
                } else if (k === Qt.Key_MediaTogglePlayPause || k === Qt.Key_MediaPlay || k === Qt.Key_MediaPause || k === Qt.Key_Play) {
                    player.paused = k === Qt.Key_MediaPlay || k === Qt.Key_Play ? false : k === Qt.Key_MediaPause ? true : !player.paused
                    controls.show()
                } else if (k === Qt.Key_MediaStop) {
                    player.goLive()
                } else if (k === Qt.Key_AudioRewind || k === Qt.Key_MediaPrevious) {
                    player.seekBy(-30)
                    controls.show()
                } else if (k === Qt.Key_AudioForward || k === Qt.Key_MediaNext) {
                    player.seekBy(30)
                    controls.show()
                } else if (k === Qt.Key_Subtitle) {
                    player.cycleSubtitle()
                    controls.show()
                } else if (k === Qt.Key_AudioCycleTrack) {
                    player.cycleAudio()
                    controls.show()
                } else if (k === Qt.Key_VolumeUp) {
                    player.volume += 5
                } else if (k === Qt.Key_VolumeDown) {
                    player.volume -= 5
                } else if (k === Qt.Key_VolumeMute) {
                    player.muted = !player.muted
                } else if (k === Qt.Key_Settings) {
                    settingsDialog.open()
                } else if (k === Qt.Key_Red && redButton.available) {
                    redButton.open()
                } else if (k === Qt.Key_Red || k === Qt.Key_Green || k === Qt.Key_Yellow || k === Qt.Key_Blue) {
                    if (Tv.teletext.available) teletext.open()
                } else {
                    return
                }
                event.accepted = true
            }

            TvPlayer {
                id: player
                Component.onCompleted: Tv.player = player
                silent: redButton.playing
            }
            VideoView {
                readonly property rect place: redButton.active && !redButton.blocked ? redButton.picture
                                                                                     : Qt.rect(0, 0, parent.width, parent.height)
                x: place.x
                y: place.y
                width: place.width
                height: place.height
                player: player
            }

            // Radio: the station in place of a picture.
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 520)
                spacing: 12
                visible: player.videoRunning && player.videoInfo === "" && Tv.currentChannel >= 0

                ChannelLogo {
                    logo: Tv.channelLogo
                    name: Tv.channelName
                    initials: Tv.channels.initials(Tv.channelName)
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: window.mini ? 120 : 200
                    Layout.preferredHeight: window.mini ? 80 : 130
                }
                Label {
                    text: Tv.channelName
                    color: "white"
                    font.pixelSize: window.mini ? 18 : 26
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Label {
                    visible: Tv.nowTitle !== ""
                    text: Tv.nowTitle
                    color: "#c0c0c0"
                    font.pixelSize: window.mini ? 13 : 16
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: window.fullScreen && !controls.visible ? Qt.BlankCursor : Qt.ArrowCursor
                onDoubleClicked: window.mini ? window.mini = false : window.toggleFullScreen()
                onClicked: videoArea.forceActiveFocus()
                // The small window has no title bar: drag it by the picture.
                onPressed: if (window.mini) window.startSystemMove()
                onPositionChanged: (mouse) => window.pointerMoved(mouse.x, mouse.y)
            }


            // Channel number being typed.
            Rectangle {
                anchors.fill: numberEntry
                anchors.margins: -14
                anchors.leftMargin: -18
                anchors.rightMargin: -18
                radius: 12
                color: "#d90a0b0e"
                visible: numberEntry.visible
                z: 7
            }
            Label {
                id: numberEntry
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 32
                visible: text !== ""
                z: 8
                color: "white"
                font.pixelSize: 44
                font.weight: Font.DemiBold
                font.features: { "tnum": 1 }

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
                anchors.topMargin: 24
                anchors.rightMargin: 32
                visible: false
                z: 8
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

            // After a stop.
            Column {
                anchors.centerIn: parent
                visible: window.stopped
                spacing: 14
                z: 2
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Stopped")
                    color: "#8d93a0"
                    font.pixelSize: 15
                }
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: Tv.currentChannel >= 0
                    primary: true
                    text: qsTr("Watch %1 again").arg(Tv.channelName)
                    onClicked: Tv.play(Tv.currentChannel)
                }
            }

            PlayerControls {
                id: controls
                player: player
                anchors.fill: parent
                compact: window.mini
                guideButton: window.bare
                blocked: guide.visible || redButton.visible
                hasRedButton: redButton.available
                onRedButtonClicked: redButton.open()
                z: 1
                onFullScreenClicked: window.toggleFullScreen()
                onGuideClicked: guideGrid.visible ? guideGrid.close() : guideGrid.open()
                onNowNextClicked: guide.visible ? guide.close() : guide.open()
                onInfoClicked: streamInfo.toggle()
                stayOnTop: window.stayOnTop
                onStayOnTopClicked: window.stayOnTop = !window.stayOnTop
                onTeletextClicked: teletext.open()
                onMiniClicked: window.mini = true
                onStopClicked: window.stopWatching()
            }

            // What is going on when there is no picture.
            Label {
                anchors.centerIn: parent
                width: parent.width * 0.8
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: "white"
                font.pixelSize: 18
                visible: (!player.videoRunning || Tv.message !== "") && !window.overlayOpen && !window.stopped
                text: Tv.message !== "" ? Tv.message
                      : Tv.currentChannel < 0 ? qsTr("Pick a channel") : ""
                style: Text.Outline
                styleColor: "#80000000"
            }

            ChannelOverlay {
                id: channelOverlay
                anchors.fill: parent
                z: 5
                onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
            }

            TvMenu {
                id: tvMenu
                anchors.fill: parent
                z: 6
                onVisibleChanged: if (!visible && !window.overlayOpen) videoArea.forceActiveFocus()
                entries: {
                    let list = [[qsTr("Channels"), () => channelOverlay.open()],
                                [qsTr("Programme guide"), () => guideGrid.open()],
                                [qsTr("Now and next"), () => guide.open()],
                                [qsTr("Recordings"), () => window.openRecordings()]]
                    if (Tv.teletext.available)
                        list.push([qsTr("Teletext"), () => teletext.open()])
                    if (redButton.available)
                        list.push([qsTr("Red button (HbbTV)"), () => redButton.open()])
                    if (player.audioTracks.length > 1)
                        list.push([qsTr("Next audio track"), () => { player.cycleAudio(); controls.show() }])
                    if (player.subtitleTracks.length > 0)
                        list.push([qsTr("Next subtitles"), () => { player.cycleSubtitle(); controls.show() }])
                    list.push([Tv.recordingCurrent ? qsTr("Stop recording") : qsTr("Record"), () => Tv.toggleRecording()])
                    if (player.videoRunning)
                        list.push([qsTr("Stop"), () => window.stopWatching()])
                    list.push([qsTr("Settings"), () => settingsDialog.open()])
                    list.push([window.tvMode ? qsTr("Leave TV mode") : qsTr("TV mode"), () => window.tvMode = !window.tvMode])
                    list.push([qsTr("Quit"), () => window.quitApp()])
                    return list
                }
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

            RedButtonPanel {
                id: redButton
                anchors.fill: parent
                z: 4
                bare: window.bare
                blocked: channelOverlay.visible || tvMenu.visible || teletext.visible || guide.visible || guideGrid.visible
                         || recordingsPage.visible || settingsDialog.visible || scanDialog.visible || serverDialog.visible
                         || conflictDialog.visible || quitDialog.visible
                volume: player.muted ? 0 : Math.min(1, player.volume / 100)
                onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
                onDoubleClicked: window.toggleFullScreen()
            }

            RedButtonHint {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 28
                z: 1
                possible: redButton.available && player.videoRunning && !controls.visible && !window.overlayOpen && !window.mini
            }

            StreamInfo {
                id: streamInfo
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 14
                anchors.topMargin: 52
                width: Math.min(implicitWidth, parent.width - 28)
                z: 3
            }

            GuidePanel {
                id: guide
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.margins: 14
                width: Math.min(420, parent.width * 0.5)
                z: 2
                onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
            }

            // Also when the window isn't active, as the small one usually isn't.
            HoverHandler {
                id: videoHover
                onPointChanged: if (hovered) window.pointerMoved(point.position.x, point.position.y)
            }

            // The small window has no controls: a way back while the mouse is on it.
            AbstractButton {
                id: restoreButton
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 8
                width: 32
                height: 32
                visible: window.mini && (videoHover.hovered || hovered)
                hoverEnabled: true
                onClicked: window.mini = false
                background: Rectangle {
                    radius: 6
                    color: restoreButton.hovered ? "#cc000000" : "#99000000"
                }
                contentItem: Icon { name: "expand"; color: "white" }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Back to the normal window (P)")
            }

            Connections {
                target: Tv
                function onCurrentChannelChanged() { controls.show(4000) }
            }

            // Rounds the corners of the picture in the window.
            Rectangle {
                visible: !window.bare
                anchors.fill: parent
                anchors.margins: -10
                radius: 26
                color: "transparent"
                border.width: 10
                border.color: Theme.ground
                z: 20
            }
        }

            UpNext {
                id: upNext
                visible: !window.bare && events.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.bottomMargin: 20
                onGuideClicked: guideGrid.open()
                onEventClicked: guide.openFor(Tv.currentChannel)
            }
        }
    }

    GuideGrid {
        id: guideGrid
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.left: rail.visible ? rail.right : parent.left
        closeButton: !rail.visible
        z: 10
        onVisibleChanged: visible ? recordingsPage.close() : videoArea.forceActiveFocus()
        onChannelInfoRequested: (index) => { guideGrid.close(); guide.openFor(index) }
    }

    RecordingsPage {
        id: recordingsPage
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.left: rail.visible ? rail.right : parent.left
        closeButton: !rail.visible
        z: 10
        onVisibleChanged: if (!visible) videoArea.forceActiveFocus()
    }

    ScanDialog {
        id: scanDialog
    }

    SettingsDialog {
        id: settingsDialog
        player: player
        onServerDetailsRequested: (row) => serverDialog.openFor(row)
        onScanRequested: scanDialog.open()
    }

    ServerDialog {
        id: serverDialog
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
}
