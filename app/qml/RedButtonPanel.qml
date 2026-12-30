// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// The channel's HbbTV pages over the picture, with the keys of a remote.
// The page is a native view and covers everything of this window under it.
Item {
    id: panel
    visible: false

    // Without the buttons, as in full screen.
    property bool bare: false
    // Something else is in front.
    property bool blocked: false
    readonly property bool available: page.supported && Tv.hasApplications && Tv.playingFile === ""
    readonly property bool active: visible && page.active
    readonly property bool playing: page.playing
    property alias volume: page.volume
    // Where the live picture belongs.
    readonly property rect picture: Qt.rect(page.x + page.picture.x * page.width, page.y + page.picture.y * page.height,
                                            page.picture.width * page.width, page.picture.height * page.height)
    property string message: ""
    signal doubleClicked()

    function open() {
        if (!available || visible)
            return
        message = qsTr("Loading…")
        visible = true
        forceActiveFocus()
        waitTimer.interval = 15000
        waitTimer.restart()
        if (!show())
            Tv.requestApplications()
    }
    function close() {
        visible = false
        waitTimer.stop()
        page.close()
    }
    function show() {
        if (!page.open(Tv.applications))
            return false
        waitTimer.stop()
        message = ""
        return true
    }
    function fail() {
        message = qsTr("The page could not be loaded")
        waitTimer.interval = 4000
        waitTimer.restart()
    }

    onBlockedChanged: if (!blocked && visible) Qt.callLater(panel.forceActiveFocus)

    Connections {
        target: Tv
        function onCurrentChannelChanged() { panel.close() }
        function onPlayingFileChanged() { panel.close() }
        function onApplicationsChanged() {
            if (panel.visible && !page.active && Tv.applications.apps !== undefined && !panel.show())
                panel.fail()
        }
    }
    Timer {
        id: waitTimer
        onTriggered: interval > 5000 ? panel.fail() : panel.close()
    }

    readonly property var keyMap: ({
        [Qt.Key_Up]: HbbTv.Up, [Qt.Key_Down]: HbbTv.Down, [Qt.Key_Left]: HbbTv.Left, [Qt.Key_Right]: HbbTv.Right,
        [Qt.Key_Return]: HbbTv.Enter, [Qt.Key_Enter]: HbbTv.Enter, [Qt.Key_Select]: HbbTv.Enter,
        [Qt.Key_Red]: HbbTv.Red, [Qt.Key_Green]: HbbTv.Green, [Qt.Key_Yellow]: HbbTv.Yellow, [Qt.Key_Blue]: HbbTv.Blue,
        [Qt.Key_F1]: HbbTv.Red, [Qt.Key_F2]: HbbTv.Green, [Qt.Key_F3]: HbbTv.Yellow, [Qt.Key_F4]: HbbTv.Blue,
        [Qt.Key_R]: HbbTv.Red, [Qt.Key_G]: HbbTv.Green, [Qt.Key_Y]: HbbTv.Yellow, [Qt.Key_B]: HbbTv.Blue,
        [Qt.Key_Backspace]: HbbTv.Back, [Qt.Key_Back]: HbbTv.Back,
        [Qt.Key_Space]: HbbTv.PlayPause, [Qt.Key_MediaTogglePlayPause]: HbbTv.PlayPause,
        [Qt.Key_MediaPlay]: HbbTv.Play, [Qt.Key_Play]: HbbTv.Play, [Qt.Key_MediaPause]: HbbTv.Pause,
        [Qt.Key_MediaStop]: HbbTv.Stop, [Qt.Key_AudioRewind]: HbbTv.Rewind, [Qt.Key_AudioForward]: HbbTv.FastForward
    })
    Keys.onPressed: (event) => {
        const k = event.key
        if (k === Qt.Key_Escape)
            close()
        else if (k >= Qt.Key_0 && k <= Qt.Key_9)
            page.press(HbbTv.Zero + k - Qt.Key_0)
        else if (keyMap[k] !== undefined)
            page.press(keyMap[k])
        else
            return
        event.accepted = true
    }

    MouseArea {
        anchors.fill: parent
        onClicked: panel.forceActiveFocus()
        onDoubleClicked: panel.doubleClicked()
    }

    HbbTv {
        id: page
        readonly property real space: panel.height - (panel.bare ? 0 : buttons.height + 16)
        // Whole pixels both ways.
        width: Math.floor(Math.min(panel.width, space * 16 / 9) / 16) * 16
        height: width * 9 / 16
        x: (panel.width - width) / 2
        y: (space - height) / 2
        visible: !panel.blocked
        onFailed: panel.fail()
        onActiveChanged: if (!active && panel.message === "") Qt.callLater(() => { if (!page.active && panel.message === "") panel.close() })
    }

    Label {
        anchors.centerIn: page
        visible: text !== "" && !panel.blocked
        text: panel.message
        color: "white"
        font.pixelSize: 18
        style: Text.Outline
        styleColor: "#80000000"
    }

    component KeyButton: Button {
        property int key
        focusPolicy: Qt.NoFocus
        enabled: page.active
        Layout.preferredHeight: 36
        Layout.fillWidth: true
        Layout.minimumWidth: 24
        Layout.preferredWidth: 52
        leftPadding: 2
        rightPadding: 2
        onClicked: page.press(key)
        ToolTip.visible: hovered && ToolTip.text !== ""
    }

    RowLayout {
        id: buttons
        visible: !panel.bare
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 16, 640)
        spacing: 6
        Repeater {
            model: [["#d02020", qsTr("Red"), HbbTv.Red, "R"], ["#20a020", qsTr("Green"), HbbTv.Green, "G"],
                    ["#c0a000", qsTr("Yellow"), HbbTv.Yellow, "Y"], ["#2040d0", qsTr("Blue"), HbbTv.Blue, "B"]]
            KeyButton {
                required property var modelData
                key: modelData[2]
                text: " "
                palette.button: modelData[0]
                Accessible.name: modelData[1]
                ToolTip.text: modelData[1] + " (" + modelData[3] + ")"
            }
        }
        KeyButton { text: "◀"; key: HbbTv.Left; Accessible.name: qsTr("Left") }
        KeyButton { text: "▲"; key: HbbTv.Up; Accessible.name: qsTr("Up") }
        KeyButton { text: "▼"; key: HbbTv.Down; Accessible.name: qsTr("Down") }
        KeyButton { text: "▶"; key: HbbTv.Right; Accessible.name: qsTr("Right") }
        KeyButton { text: "OK"; key: HbbTv.Enter }
        KeyButton { text: qsTr("Back"); key: HbbTv.Back; Layout.preferredWidth: 72 }
        CloseButton { onClicked: panel.close() }
    }
}
