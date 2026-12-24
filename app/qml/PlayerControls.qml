// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Audio, subtitles, volume and full screen; shown while the mouse moves.
Rectangle {
    id: controls
    required property TvPlayer player
    signal fullScreenClicked()
    signal guideClicked()
    signal infoClicked()
    signal teletextClicked()
    signal stayOnTopClicked()
    signal miniClicked()
    property bool stayOnTop: false

    width: column.implicitWidth + 16
    height: column.implicitHeight + 12
    // Live TV with something to rewind, or a recording.
    readonly property bool canSeek: player.duration > 0 || player.bufferEnd - player.bufferStart > 5

    function timeText(seconds) {
        const s = Math.max(0, Math.round(seconds))
        const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = s % 60
        return (h > 0 ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(sec).padStart(2, "0")
    }
    radius: 8
    color: "#c0101010"
    opacity: 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 250 } }

    function show() {
        opacity = 1
        hideTimer.restart()
    }

    Timer {
        id: hideTimer
        interval: 3000
        onTriggered: if (!audioMenu.opened && !subMenu.opened && !pictureMenu.opened && !windowMenu.opened && !hover.hovered) controls.opacity = 0
    }
    HoverHandler { id: hover; onHoveredChanged: if (hovered) controls.show() }

    ColumnLayout {
        id: column
        anchors.centerIn: parent
        spacing: 2

        RowLayout {
            visible: controls.canSeek
            Layout.fillWidth: true
            spacing: 8
            Label {
                color: "white"
                font.pixelSize: 12
                text: controls.player.duration > 0 ? controls.timeText(controls.player.position)
                                                   : controls.timeText(controls.player.bufferEnd - controls.player.bufferStart)
                ToolTip.visible: hoverStart.hovered && controls.player.duration <= 0
                ToolTip.text: qsTr("Buffered")
                HoverHandler { id: hoverStart }
            }
            Slider {
                id: seekBar
                Layout.fillWidth: true
                from: controls.player.duration > 0 ? 0 : controls.player.bufferStart
                to: controls.player.duration > 0 ? controls.player.duration : controls.player.bufferEnd
                Binding on value { value: controls.player.position; when: !seekBar.pressed }
                onPressedChanged: if (!pressed) controls.player.seekTo(value)
            }
            Label {
                color: controls.player.duration <= 0 && controls.player.behindLive < 3 ? "#ff6060" : "white"
                font.pixelSize: 12
                text: controls.player.duration > 0 ? controls.timeText(controls.player.duration)
                    : controls.player.behindLive < 3 ? qsTr("Live") : "−" + controls.timeText(controls.player.behindLive)
            }
        }

        RowLayout {
            id: row
            spacing: 4
            Layout.alignment: Qt.AlignHCenter

            IconButton {
                iconName: controls.player.paused ? "play" : "pause"
                onClicked: controls.player.paused = !controls.player.paused
                tip: controls.player.paused ? qsTr("Play (Space)") : qsTr("Pause (Space)")
            }
            IconButton {
                iconName: "stop"
                onClicked: Tv.stop()
                tip: qsTr("Stop (X)")
            }
            ToolButton {
                visible: controls.canSeek && controls.player.duration <= 0 && controls.player.behindLive >= 3
                text: qsTr("Live")
                onClicked: controls.player.goLive()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Back to live (End)")
            }
            IconButton {
                visible: Tv.playingFile === "" && Tv.currentChannel >= 0
                iconName: "record"
                iconColor: Tv.recordingCurrent ? "#ff4040" : palette.buttonText
                onClicked: Tv.toggleRecording()
                tip: Tv.recordingCurrent ? qsTr("Stop recording (R)") : qsTr("Record (R)")
            }

            IconButton {
                id: audioButton
                iconName: "audio"
                tip: qsTr("Audio (A)")
                enabled: controls.player.audioTracks.length > 0
                onClicked: audioMenu.open()
                Menu {
                    id: audioMenu
                    y: audioButton.height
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
            IconButton {
                id: subButton
                iconName: "subtitles"
                tip: qsTr("Subtitles (S)")
                enabled: controls.player.subtitleTracks.length > 0
                onClicked: subMenu.open()
                Menu {
                    id: subMenu
                    y: subButton.height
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
            IconButton {
                id: pictureButton
                iconName: "picture"
                tip: qsTr("Picture")
                onClicked: pictureMenu.open()
                Menu {
                    id: pictureMenu
                    y: pictureButton.height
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
            IconButton {
                iconName: controls.player.muted ? "mute" : "volume"
                onClicked: controls.player.muted = !controls.player.muted
                tip: controls.player.muted ? qsTr("Unmute (M)") : qsTr("Mute (M)")
            }
            Slider {
                from: 0
                to: 130
                value: controls.player.volume
                onMoved: controls.player.volume = value
                Layout.preferredWidth: 110
            }
            IconButton {
                iconName: "guide"
                onClicked: controls.guideClicked()
                tip: qsTr("Guide (G)")
            }
            IconButton {
                iconName: "info"
                onClicked: controls.infoClicked()
                tip: qsTr("Stream info (D)")
            }
            IconButton {
                visible: Tv.teletext.available
                iconName: "teletext"
                onClicked: controls.teletextClicked()
                tip: qsTr("Teletext (T)")
            }
            IconButton {
                id: windowButton
                iconName: "window"
                tip: qsTr("Window")
                onClicked: windowMenu.open()
                Menu {
                    id: windowMenu
                    y: windowButton.height
                    MenuItem {
                        text: qsTr("Full screen")
                        onTriggered: controls.fullScreenClicked()
                    }
                    MenuItem {
                        text: qsTr("Always on top")
                        checkable: true
                        checked: controls.stayOnTop
                        onTriggered: controls.stayOnTopClicked()
                    }
                    MenuItem {
                        text: qsTr("Small window")
                        onTriggered: controls.miniClicked()
                    }
                }
            }
        }
    }
}
