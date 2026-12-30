// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Over the picture: channel and programme, the time-shift bar and the player
// buttons at the bottom, signal and recording at the top. Shown while the
// mouse moves and for a few seconds after a channel change.
Item {
    id: controls
    required property TvPlayer player
    signal fullScreenClicked()
    signal guideClicked()
    signal nowNextClicked()
    signal infoClicked()
    signal teletextClicked()
    signal redButtonClicked()
    property bool hasRedButton: false
    signal stayOnTopClicked()
    signal miniClicked()
    signal stopClicked()
    property bool stayOnTop: false
    // In the small window: channel and programme only.
    property bool compact: false
    // Hidden while a panel covers part of the picture.
    property bool blocked: false
    // Without the bar on the left, as in full screen.
    property bool guideButton: false

    // Live TV with something to rewind, or a recording.
    readonly property bool canSeek: player.duration > 0 || player.bufferEnd - player.bufferStart > 5
    readonly property bool behind: player.duration <= 0 && player.behindLive >= 3
    readonly property bool menuOpen: audioMenu.opened || subMenu.opened || pictureMenu.opened || windowMenu.opened
    readonly property color textColor: "#e9eaee"
    readonly property color dimColor: "#9aa0ac"

    function timeText(seconds) {
        const s = Math.max(0, Math.round(seconds))
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        return (h > 0 ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(sec).padStart(2, "0")
    }

    opacity: 0
    visible: opacity > 0 && !blocked
    Behavior on opacity { NumberAnimation { duration: 250 } }

    function show(ms) {
        opacity = 1
        hideTimer.interval = ms || 3000
        hideTimer.restart()
    }

    Timer {
        id: hideTimer
        onTriggered: if (!controls.menuOpen && !barHover.hovered) controls.opacity = 0
    }

    component BarButton: IconButton {
        iconColor: controls.textColor
        implicitWidth: 40
        implicitHeight: 40
    }
    component Badge: Rectangle {
        property alias text: badgeLabel.text
        property alias textColor: badgeLabel.color
        implicitWidth: badgeLabel.implicitWidth + 22
        implicitHeight: 28
        radius: 8
        color: "#99000000"
        Label {
            id: badgeLabel
            anchors.centerIn: parent
            color: controls.textColor
            font.pixelSize: 12
            font.weight: Font.Medium
            font.features: { "tnum": 1 }
        }
    }

    // Top: recording and time-shift on the left, signal on the right.
    RowLayout {
        visible: !controls.compact && Tv.currentChannel >= 0
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 14
        spacing: 8
        Badge {
            visible: Tv.recordingCurrent
            text: "● " + qsTr("REC")
            textColor: "#ff7a70"
        }
        Badge {
            visible: controls.behind || controls.player.paused
            text: controls.player.paused && controls.behind ? qsTr("Paused, %1 behind live").arg(controls.timeText(controls.player.behindLive))
                : controls.player.paused ? qsTr("Paused")
                : qsTr("%1 behind live").arg(controls.timeText(controls.player.behindLive))
        }
        Item { Layout.fillWidth: true }
        Badge {
            visible: text !== ""
            text: {
                let parts = []
                if (Tv.statsText !== "")
                    parts.push(Tv.statsText)
                // Some tuners report lock but no level or quality at all.
                if (Tv.hasSignal && Tv.locked && Tv.signalLevel === 0 && Tv.signalQuality === 0)
                    parts.push(qsTr("lock (the server reports no level)"))
                else if (Tv.hasSignal)
                    parts.push(qsTr("Level %1 %, quality %2 %, %3").arg(Tv.signalLevel).arg(Tv.signalQuality)
                               .arg(Tv.locked ? qsTr("lock") : qsTr("no lock")))
                return parts.join(" · ")
            }
            textColor: Tv.hasSignal && !Tv.locked ? "#ff8a80" : controls.textColor
        }
    }

    // Bottom: the bar.
    Rectangle {
        id: bar
        visible: Tv.currentChannel >= 0 || Tv.playingFile !== ""
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: controls.compact ? 8 : 14
        height: column.implicitHeight + (controls.compact ? 16 : 26)
        radius: 14
        color: "#dc0e0f13"
        HoverHandler { id: barHover; onHoveredChanged: if (hovered) controls.show() }

        ColumnLayout {
            id: column
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: controls.compact ? 10 : 16
            anchors.rightMargin: controls.compact ? 10 : 12
            spacing: 8

            // Channel, programme, next.
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ChannelLogo {
                    visible: Tv.currentChannel >= 0
                    logo: Tv.channelLogo
                    name: Tv.channelName
                    initials: Tv.channels.initials(Tv.channelName)
                    Layout.preferredWidth: controls.compact ? 44 : 54
                    Layout.preferredHeight: controls.compact ? 32 : 38
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Label {
                        text: Tv.channelNumber > 0 ? Tv.channelNumber + " · " + Tv.channelName : Tv.channelName
                        color: controls.dimColor
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: Tv.nowTitle !== "" ? Tv.nowTitle : Tv.channelName
                        color: controls.textColor
                        font.pixelSize: controls.compact ? 15 : 18
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                ColumnLayout {
                    visible: Tv.nextTitle !== "" && !controls.compact
                    spacing: 1
                    Layout.maximumWidth: bar.width * 0.4
                    Label {
                        text: qsTr("Next")
                        color: controls.dimColor
                        font.pixelSize: 12
                        Layout.alignment: Qt.AlignRight
                    }
                    Label {
                        text: Tv.nextTime + "  " + Tv.nextTitle
                        color: controls.textColor
                        font.pixelSize: 13
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignRight
                    }
                }
            }

            // Time-shift buffer or recording, else the programme's progress.
            RowLayout {
                visible: !controls.compact && (controls.canSeek || Tv.nowProgress >= 0)
                Layout.fillWidth: true
                spacing: 10
                Label {
                    color: controls.dimColor
                    font.pixelSize: 12
                    font.features: { "tnum": 1 }
                    text: !controls.canSeek ? Tv.nowTime.split("–")[0]
                        : controls.player.duration > 0 ? controls.timeText(controls.player.position)
                        : controls.timeText(controls.player.bufferEnd - controls.player.bufferStart)
                    ToolTip.visible: hoverStart.hovered && controls.canSeek && controls.player.duration <= 0
                    ToolTip.text: qsTr("Buffered")
                    HoverHandler { id: hoverStart }
                }
                Slider {
                    id: seekBar
                    visible: controls.canSeek
                    Layout.fillWidth: true
                    from: controls.player.duration > 0 ? 0 : controls.player.bufferStart
                    to: controls.player.duration > 0 ? controls.player.duration : controls.player.bufferEnd
                    Binding on value { value: controls.player.position; when: !seekBar.pressed }
                    onPressedChanged: if (!pressed) controls.player.seekTo(value)
                    background: Rectangle {
                        x: seekBar.leftPadding
                        y: seekBar.topPadding + seekBar.availableHeight / 2 - height / 2
                        width: seekBar.availableWidth
                        height: 6
                        radius: 3
                        color: "#4a505d"
                        Rectangle {
                            width: seekBar.visualPosition * parent.width
                            height: parent.height
                            radius: 3
                            color: Theme.accentText
                        }
                    }
                    handle: Rectangle {
                        x: seekBar.leftPadding + seekBar.visualPosition * (seekBar.availableWidth - width)
                        y: seekBar.topPadding + seekBar.availableHeight / 2 - height / 2
                        width: 14
                        height: 14
                        radius: 7
                        color: "white"
                    }
                }
                Rectangle {
                    visible: !controls.canSeek
                    Layout.fillWidth: true
                    Layout.preferredHeight: 4
                    radius: 2
                    color: "#3a3f4b"
                    Rectangle {
                        width: parent.width * Math.max(0, Tv.nowProgress)
                        height: parent.height
                        radius: 2
                        color: Theme.accentText
                    }
                }
                Label {
                    color: controls.canSeek && controls.player.duration <= 0 && !controls.behind ? "#ff7a70" : controls.dimColor
                    font.pixelSize: 12
                    font.features: { "tnum": 1 }
                    text: !controls.canSeek ? Tv.nowTime.split("–")[1] ?? ""
                        : controls.player.duration > 0 ? controls.timeText(controls.player.duration)
                        : !controls.behind ? qsTr("Live") : "−" + controls.timeText(controls.player.behindLive)
                }
            }

            // Buttons.
            RowLayout {
                visible: !controls.compact
                Layout.fillWidth: true
                spacing: 0

                BarButton {
                    iconName: controls.player.paused ? "play" : "pause"
                    onClicked: controls.player.paused = !controls.player.paused
                    tip: controls.player.paused ? qsTr("Play (Space)") : qsTr("Pause (Space)")
                }
                BarButton {
                    iconName: "stop"
                    onClicked: controls.stopClicked()
                    tip: qsTr("Stop (X)")
                }
                Button {
                    visible: controls.canSeek && controls.behind
                    Layout.leftMargin: 6
                    text: qsTr("Back to live (End)")
                    font.pixelSize: 12
                    onClicked: controls.player.goLive()
                    contentItem: Label {
                        text: parent.text
                        font: parent.font
                        color: controls.textColor
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        implicitHeight: 30
                        radius: 15
                        color: parent.hovered ? "#33ffffff" : "transparent"
                        border.width: 1
                        border.color: "#4a505d"
                    }
                }
                Item { Layout.fillWidth: true }

                BarButton {
                    iconName: controls.player.muted ? "mute" : "volume"
                    onClicked: controls.player.muted = !controls.player.muted
                    tip: controls.player.muted ? qsTr("Unmute (M)") : qsTr("Mute (M)")
                }
                Slider {
                    from: 0
                    to: 130
                    value: controls.player.muted ? 0 : controls.player.volume
                    onMoved: { controls.player.muted = false; controls.player.volume = value }
                    Layout.preferredWidth: 96
                    Layout.rightMargin: 6
                    palette.windowText: "white"
                    palette.highlight: Theme.accentText
                    Accessible.name: qsTr("Volume")
                }
                BarButton {
                    id: audioButton
                    iconName: "audio"
                    tip: qsTr("Audio (A)")
                    enabled: controls.player.audioTracks.length > 0
                    onClicked: audioMenu.open()
                    Menu {
                        id: audioMenu
                        y: -implicitHeight - 4
                        Repeater {
                            model: controls.player.audioTracks
                            MenuItem {
                                required property var modelData
                                text: modelData.label
                                checkable: true
                                checked: modelData.selected
                                onTriggered: controls.player.selectAudio(modelData.id)
                            }
                        }
                    }
                }
                BarButton {
                    id: subButton
                    iconName: "subtitles"
                    tip: qsTr("Subtitles (S)")
                    enabled: controls.player.subtitleTracks.length > 0
                    onClicked: subMenu.open()
                    Menu {
                        id: subMenu
                        y: -implicitHeight - 4
                        MenuItem {
                            text: qsTr("Off")
                            checkable: true
                            checked: !controls.player.subtitleTracks.some(t => t.selected)
                            onTriggered: controls.player.selectSubtitle(0)
                        }
                        Repeater {
                            model: controls.player.subtitleTracks
                            MenuItem {
                                required property var modelData
                                text: modelData.label
                                checkable: true
                                checked: modelData.selected
                                onTriggered: controls.player.selectSubtitle(modelData.id)
                            }
                        }
                    }
                }
                BarButton {
                    visible: Tv.teletext.available
                    iconName: "teletext"
                    onClicked: controls.teletextClicked()
                    tip: qsTr("Teletext (T)")
                }
                BarButton {
                    visible: controls.hasRedButton
                    iconName: "redbutton"
                    iconColor: "#ff5a4f"
                    onClicked: controls.redButtonClicked()
                    tip: qsTr("Red button, HbbTV (H)")
                }
                BarButton {
                    visible: Tv.playingFile === "" && Tv.currentChannel >= 0
                    iconName: "record"
                    iconColor: "#ff5a4f"
                    onClicked: Tv.toggleRecording()
                    tip: Tv.recordingCurrent ? qsTr("Stop recording (R)") : qsTr("Record (R)")
                }
                BarButton {
                    iconName: "info"
                    onClicked: controls.infoClicked()
                    tip: qsTr("Stream info (D)")
                }
                BarButton {
                    iconName: "list"
                    onClicked: controls.nowNextClicked()
                    tip: qsTr("Now and next (I)")
                }
                BarButton {
                    visible: controls.guideButton
                    iconName: "guide"
                    onClicked: controls.guideClicked()
                    tip: qsTr("Guide (G)")
                }
                BarButton {
                    id: pictureButton
                    iconName: "picture"
                    tip: qsTr("Picture")
                    onClicked: pictureMenu.open()
                    Menu {
                        id: pictureMenu
                        y: -implicitHeight - 4
                        Repeater {
                            model: [["auto", qsTr("Aspect: automatic")], ["16:9", "16:9"], ["4:3", "4:3"], ["21:9", "21:9"],
                                    ["stretch", qsTr("Stretch to window")]]
                            MenuItem {
                                required property var modelData
                                text: modelData[1]
                                checkable: true
                                checked: controls.player.aspect === modelData[0]
                                onTriggered: controls.player.aspect = modelData[0]
                            }
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTr("Fill window (crop)")
                            checkable: true
                            checked: controls.player.fill
                            onTriggered: controls.player.fill = checked
                        }
                        MenuItem {
                            text: qsTr("Zoom in (%1 %)").arg(100 + controls.player.zoom * 10)
                            enabled: controls.player.zoom < 10
                            onTriggered: controls.player.zoom++
                        }
                        MenuItem {
                            text: qsTr("Zoom out")
                            enabled: controls.player.zoom > 0
                            onTriggered: controls.player.zoom--
                        }
                        MenuItem {
                            text: qsTr("Reset picture")
                            onTriggered: controls.player.resetPicture()
                        }
                        MenuSeparator {}
                        Repeater {
                            model: [["auto", qsTr("Deinterlace: automatic")], ["yes", qsTr("Deinterlace: on")],
                                    ["no", qsTr("Deinterlace: off")]]
                            MenuItem {
                                required property var modelData
                                text: modelData[1]
                                checkable: true
                                checked: controls.player.deinterlace === modelData[0]
                                onTriggered: controls.player.deinterlace = modelData[0]
                            }
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTr("Hardware decoding")
                            checkable: true
                            checked: controls.player.hardwareDecoding
                            onTriggered: controls.player.hardwareDecoding = checked
                        }
                    }
                }
                BarButton {
                    id: windowButton
                    iconName: "mini"
                    tip: qsTr("Window")
                    onClicked: windowMenu.open()
                    Menu {
                        id: windowMenu
                        y: -implicitHeight - 4
                        MenuItem {
                            text: qsTr("Small window")
                            onTriggered: controls.miniClicked()
                        }
                        MenuItem {
                            text: qsTr("Always on top")
                            checkable: true
                            checked: controls.stayOnTop
                            onTriggered: controls.stayOnTopClicked()
                        }
                    }
                }
                BarButton {
                    iconName: "window"
                    onClicked: controls.fullScreenClicked()
                    tip: qsTr("Full screen (F)")
                }
            }
        }
    }
}
