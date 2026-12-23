// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Programme guide as a grid: the channels of the sidebar's view against time.
Pane {
    id: grid
    padding: 0
    visible: false

    signal channelInfoRequested(int channelIndex)

    readonly property real pxPerMinute: 4
    readonly property int nameWidth: 170
    readonly property int rowHeight: 48
    readonly property int days: 3
    // The grid starts at the full hour before now.
    property double originMs: 0
    property double endMs: 0
    property double nowMs: Date.now()
    property int revision: 0
    property var selected: null

    function tint(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
    function xOf(ms) { return nameWidth + (ms - originMs) / 60000 * pxPerMinute }

    function open() {
        const d = new Date()
        d.setMinutes(0, 0, 0)
        originMs = d.getTime() - 3600 * 1000
        endMs = originMs + days * 24 * 3600 * 1000
        nowMs = Date.now()
        visible = true
        scrollTo(nowMs - 30 * 60000)
        const row = Tv.channels.rowOfChannel(Tv.currentChannel)
        if (row >= 0)
            list.positionViewAtIndex(row, ListView.Center)
        list.forceActiveFocus()
    }
    function close() {
        selected = null
        selectedRow = -1
        visible = false
    }
    // Keyboard selection: the programme of a row at a time, or the one before
    // or after it (direction -1 or 1).
    function select(row, ms, direction) {
        if (row < 0 || row >= list.count)
            return
        const channelIndex = Tv.channels.channelOfRow(row)
        const events = Tv.guideRange(channelIndex, originMs, endMs)
        let pick = null
        for (const e of events) {
            if (direction === 0 && e.startMs <= ms && ms < e.endMs)
                pick = e
            else if (direction > 0 && e.startMs >= ms && pick === null)
                pick = e
            else if (direction < 0 && e.endMs <= ms)
                pick = e // the last one that ends before
        }
        // A row without a programme at that time keeps the time for the next row.
        if (!pick && direction !== 0)
            return
        list.currentIndex = row
        list.positionViewAtIndex(row, ListView.Contain)
        if (!pick) {
            selected = null
            selectedRow = row
            selectedMs = ms
            return
        }
        const e = Object.assign({}, pick)
        e.channelIndex = channelIndex
        e.channelName = Tv.nameOf(channelIndex)
        selected = e
        selectedRow = row
        selectedMs = Math.max(e.startMs, Math.min(ms, e.endMs - 1))
        // Keep it on screen.
        const left = xOf(e.startMs) - nameWidth
        if (left < list.contentX || left > list.contentX + list.width - nameWidth - 120)
            scrollTo(Math.max(e.startMs, originMs) - 15 * 60000)
    }
    property int selectedRow: -1
    property double selectedMs: 0
    function moveSelection(rows, direction) {
        if (selectedRow < 0) {
            const row = Math.max(0, Tv.channels.rowOfChannel(Tv.currentChannel))
            select(row, Math.max(nowMs, originMs + list.contentX / pxPerMinute * 60000), 0)
            return
        }
        if (rows !== 0) {
            select(Math.max(0, Math.min(list.count - 1, selectedRow + rows)), selectedMs, 0)
        } else if (selected) {
            const before = selected.startMs
            select(selectedRow, direction > 0 ? selected.endMs : selected.startMs, direction)
            // Nothing before or after: move through the time instead.
            if (selected && selected.startMs === before) {
                selectedMs += direction * 30 * 60000
                scrollTo(selectedMs - 30 * 60000)
            }
        } else {
            // A channel without a guide: move through the time.
            select(selectedRow, Math.max(originMs, Math.min(endMs - 1, selectedMs + direction * 30 * 60000)), 0)
            scrollTo(selectedMs - 30 * 60000)
        }
    }
    function activateSelection() {
        if (!selected) {
            // A channel without a guide can still be watched.
            if (selectedRow >= 0) {
                Tv.play(Tv.channels.channelOfRow(selectedRow))
                close()
            }
            return
        }
        if (selected.running) {
            Tv.play(selected.channelIndex)
            close()
        } else {
            Tv.recordEvent(selected.channelIndex, selected)
        }
    }
    function scrollTo(ms) {
        list.contentX = Math.max(0, Math.min(xOf(ms) - nameWidth, list.contentWidth - list.width))
    }
    // Prime time on the day shown, or the next day once it is past.
    function primeTime() {
        const d = new Date(Math.max(nowMs, originMs + (list.contentX) / pxPerMinute * 60000))
        d.setHours(20, 15, 0, 0)
        if (d.getTime() < nowMs)
            d.setDate(d.getDate() + 1)
        scrollTo(d.getTime() - 15 * 60000)
    }

    Timer {
        interval: 30000
        running: grid.visible
        repeat: true
        onTriggered: grid.nowMs = Date.now()
    }
    Connections {
        target: Tv
        function onGuideChanged() { if (grid.visible) grid.revision++ }
    }

    Keys.onEscapePressed: close()

    background: Rectangle { color: palette.window }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Toolbar.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 6
            Label {
                text: qsTr("Programme guide")
                font.bold: true
                font.pixelSize: 16
                Layout.leftMargin: 6
            }
            Item { Layout.fillWidth: true }
            Label {
                visible: Tv.guideUpdate.running
                text: Tv.guideUpdate.status
                opacity: 0.7
                font.pixelSize: 12
            }
            Button { text: qsTr("Now"); flat: true; onClicked: grid.scrollTo(grid.nowMs - 30 * 60000) }
            Button { text: qsTr("20:15"); flat: true; onClicked: grid.primeTime() }
            Button { text: "−3 h"; flat: true; onClicked: list.contentX = Math.max(0, list.contentX - 180 * grid.pxPerMinute) }
            Button { text: "+3 h"; flat: true; onClicked: list.contentX = Math.min(list.contentWidth - list.width, list.contentX + 180 * grid.pxPerMinute) }
            ToolButton { text: "✕"; onClicked: grid.close() }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: Tv.channels
            contentWidth: grid.xOf(grid.endMs)
            flickableDirection: Flickable.HorizontalAndVerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            headerPositioning: ListView.OverlayHeader
            ScrollBar.vertical: ScrollBar {}
            ScrollBar.horizontal: ScrollBar {}

            Keys.onLeftPressed: grid.moveSelection(0, -1)
            Keys.onRightPressed: grid.moveSelection(0, 1)
            Keys.onUpPressed: grid.moveSelection(-1, 0)
            Keys.onDownPressed: grid.moveSelection(1, 0)
            Keys.onReturnPressed: grid.activateSelection()
            Keys.onEnterPressed: grid.activateSelection()
            Keys.onSelectPressed: grid.activateSelection()
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_R || event.key === Qt.Key_MediaRecord) {
                    if (grid.selected) Tv.recordEvent(grid.selected.channelIndex, grid.selected)
                } else if (event.key === Qt.Key_PageUp) {
                    grid.moveSelection(-8, 0)
                } else if (event.key === Qt.Key_PageDown) {
                    grid.moveSelection(8, 0)
                } else if (event.key === Qt.Key_Back || event.key === Qt.Key_Guide) {
                    grid.close()
                } else {
                    return
                }
                event.accepted = true
            }

            // Time line: hours and half hours.
            header: Item {
                z: 3
                width: list.contentWidth
                height: 28
                Rectangle { anchors.fill: parent; color: palette.base }
                Repeater {
                    model: grid.days * 48
                    Label {
                        required property int index
                        readonly property double ms: grid.originMs + index * 30 * 60000
                        x: grid.xOf(ms) + 4
                        anchors.verticalCenter: parent.verticalCenter
                        // Only what is near the screen.
                        visible: x > list.contentX + grid.nameWidth - 60 && x < list.contentX + list.width
                        text: {
                            const d = new Date(ms)
                            const time = d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                            return d.getHours() === 0 && d.getMinutes() === 0
                                   ? d.toLocaleDateString(Qt.locale(), "ddd d.M.") + " " + time : time
                        }
                        font.pixelSize: 11
                        opacity: index % 2 === 0 ? 0.9 : 0.5
                    }
                }
                Rectangle {
                    x: grid.xOf(grid.nowMs)
                    width: 2
                    height: parent.height
                    color: "#e53935"
                }
                // Corner over the channel column.
                Rectangle {
                    x: list.contentX
                    width: grid.nameWidth
                    height: parent.height
                    color: palette.base
                    Label {
                        anchors.centerIn: parent
                        text: new Date(grid.originMs + Math.max(0, list.contentX) / grid.pxPerMinute * 60000)
                              .toLocaleDateString(Qt.locale(), "dddd")
                        font.pixelSize: 11
                        opacity: 0.7
                    }
                }
            }

            delegate: Item {
                id: row
                required property int index
                required property int channelIndex
                required property string name
                required property int number
                required property string logo
                width: list.contentWidth
                height: grid.rowHeight

                property var events: []
                function load() {
                    events = Tv.guideRange(channelIndex, grid.originMs, grid.endMs)
                }
                Component.onCompleted: load()
                Connections {
                    target: grid
                    function onRevisionChanged() { row.load() }
                    function onOriginMsChanged() { row.load() }
                }

                Rectangle {
                    anchors.fill: parent
                    color: row.channelIndex === Tv.currentChannel ? grid.tint(palette.highlight, 0.12) : "transparent"
                }

                Repeater {
                    model: row.events
                    Rectangle {
                        id: cell
                        required property var modelData
                        readonly property real startX: Math.max(grid.xOf(modelData.startMs), grid.nameWidth)
                        readonly property real endX: grid.xOf(modelData.endMs)
                        readonly property bool planned: { Tv.recorder.recordings; return onScreen && Tv.isPlanned(row.channelIndex, modelData.startMs) }
                        readonly property bool onScreen: endX > list.contentX + grid.nameWidth && startX < list.contentX + list.width
                        x: startX
                        y: 2
                        width: Math.max(2, endX - startX - 2)
                        height: row.height - 4
                        visible: onScreen
                        radius: 4
                        color: modelData.running ? grid.tint(palette.highlight, Theme.dark ? 0.35 : 0.22) : (cellMouse.containsMouse ? palette.midlight : palette.button)
                        border.color: grid.selected && grid.selected.startMs === modelData.startMs
                                      && grid.selected.channelIndex === row.channelIndex ? palette.highlight : "transparent"
                        border.width: 2

                        Column {
                            // Keep the text in view when the programme started off the left edge.
                            x: Math.max(6, list.contentX + grid.nameWidth - cell.x + 6)
                            width: cell.width - x - 4
                            anchors.verticalCenter: parent.verticalCenter
                            visible: width > 12
                            Label {
                                width: parent.width
                                text: (cell.planned ? "<font color=\"#e04040\">●</font> " : "") + cell.modelData.title
                                textFormat: Text.StyledText
                                elide: Text.ElideRight
                                font.pixelSize: 12
                                font.bold: cell.modelData.running
                            }
                            Label {
                                width: parent.width
                                text: cell.modelData.startTime
                                elide: Text.ElideRight
                                font.pixelSize: 10
                                opacity: 0.6
                            }
                        }
                        MouseArea {
                            id: cellMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                const e = Object.assign({}, cell.modelData)
                                e.channelIndex = row.channelIndex
                                e.channelName = row.name
                                grid.selected = e
                                grid.selectedRow = row.index
                                grid.selectedMs = e.startMs
                            }
                            onDoubleClicked: if (cell.modelData.running) Tv.play(row.channelIndex)
                        }
                    }
                }

                // Now line.
                Rectangle {
                    x: grid.xOf(grid.nowMs)
                    width: 2
                    height: parent.height
                    color: "#e53935"
                    opacity: 0.8
                }

                // Channel column, fixed on the left.
                Rectangle {
                    x: list.contentX
                    width: grid.nameWidth
                    height: parent.height
                    color: grid.selectedRow === row.index ? grid.tint(palette.highlight, 0.45) : palette.window
                    z: 2
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 6
                        Label { text: row.number > 0 ? row.number : ""; opacity: 0.5; font.pixelSize: 11; Layout.preferredWidth: 22 }
                        ChannelLogo {
                            visible: row.logo !== ""
                            logo: row.logo
                            name: row.name
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 28
                        }
                        Label { text: row.name; elide: Text.ElideRight; Layout.fillWidth: true; font.pixelSize: 13 }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: Tv.play(row.channelIndex)
                        onPressAndHold: grid.channelInfoRequested(row.channelIndex)
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: grid.tint(palette.windowText, 0.1)
                }
            }

            Label {
                anchors.centerIn: parent
                width: parent.width - 60
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                opacity: 0.6
                text: qsTr("No channels in this view.")
            }
        }

        // Details of the selected programme.
        Pane {
            visible: grid.selected !== null
            Layout.fillWidth: true
            Layout.maximumHeight: grid.height * 0.4
            background: Rectangle { color: palette.base }
            ColumnLayout {
                anchors.fill: parent
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: grid.selected ? grid.selected.title : ""
                        font.bold: true
                        font.pixelSize: 16
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Button {
                        visible: grid.selected !== null && grid.selected.running
                        text: qsTr("Watch")
                        highlighted: true
                        onClicked: { Tv.play(grid.selected.channelIndex); grid.close() }
                    }
                    Button {
                        readonly property bool planned: {
                            Tv.recorder.recordings
                            return grid.selected !== null && Tv.isPlanned(grid.selected.channelIndex, grid.selected.startMs)
                        }
                        text: planned ? qsTr("Planned") : qsTr("Record")
                        enabled: grid.selected !== null && !planned
                        onClicked: Tv.recordEvent(grid.selected.channelIndex, grid.selected)
                    }
                    ToolButton { text: "✕"; onClicked: grid.selected = null }
                }
                Label {
                    text: {
                        const m = grid.selected
                        if (!m) return ""
                        let parts = [m.channelName, m.day + " " + m.timeText, qsTr("%1 min").arg(m.minutes)]
                        if (m.genre) parts.push(m.genre)
                        if (m.age > 0) parts.push(qsTr("from %1").arg(m.age))
                        return parts.join("  ·  ")
                    }
                    opacity: 0.7
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: {
                            const m = grid.selected
                            if (!m) return ""
                            return [m.shortText, m.longText].filter(t => t).join("\n\n")
                        }
                    }
                }
            }
        }
    }
}
