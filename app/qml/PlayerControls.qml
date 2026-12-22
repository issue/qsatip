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
    signal stayOnTopClicked()
    signal miniClicked()
    property bool stayOnTop: false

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
        onTriggered: if (!audioMenu.opened && !subMenu.opened && !pictureMenu.opened && !windowMenu.opened && !hover.hovered) controls.opacity = 0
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
            id: pictureButton
            text: qsTr("Picture")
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
            id: windowButton
            text: qsTr("Window")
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
