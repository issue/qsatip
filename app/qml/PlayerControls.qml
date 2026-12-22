// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Audio, subtitles, volume and full screen; shown while the mouse moves.
Rectangle {
    id: controls
    required property MpvItem player
    signal fullScreenClicked()
    signal guideClicked()
    signal infoClicked()

    width: row.implicitWidth + 16
    height: row.implicitHeight + 12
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
        onTriggered: if (!audioMenu.opened && !subMenu.opened && !hover.hovered) controls.opacity = 0
    }
    HoverHandler { id: hover; onHoveredChanged: if (hovered) controls.show() }

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 4

        ToolButton {
            id: audioButton
            text: qsTr("Audio")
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
        ToolButton {
            id: subButton
            text: qsTr("Subtitles")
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
        ToolButton {
            text: controls.player.muted ? qsTr("Unmute") : qsTr("Mute")
            onClicked: controls.player.muted = !controls.player.muted
        }
        Slider {
            from: 0
            to: 130
            value: controls.player.volume
            onMoved: controls.player.volume = value
            Layout.preferredWidth: 110
        }
        ToolButton {
            text: qsTr("Guide")
            onClicked: controls.guideClicked()
        }
        ToolButton {
            text: qsTr("Info")
            onClicked: controls.infoClicked()
        }
        ToolButton {
            text: qsTr("Full screen")
            onClicked: controls.fullScreenClicked()
        }
    }
}
