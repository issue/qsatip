// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Programme guide: a grid of the channels of the sidebar's view against
// time, a now-and-next list and a search, with the details of the selected
// programme on the right.
Pane {
    id: grid
    padding: 0
    visible: false
    // 0: grid, 1: now and next. A search shows its results over both.
    property int view: 0
    readonly property bool searching: searchField.text.length > 1
    property var results: []
    property bool closeButton: false

    signal channelInfoRequested(int channelIndex)

    readonly property real pxPerMinute: 4
    readonly property int nameWidth: 190
    readonly property int rowHeight: 58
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
        const origin = d.getTime() - 3600 * 1000
        endMs = origin + days * 24 * 3600 * 1000
        originMs = origin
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
        searchField.text = ""
        visible = false
    }
    // Selects a programme from the list or the search.
    function pick(e, channelIndex, channelName) {
        const copy = Object.assign({}, e)
        copy.channelIndex = channelIndex
        copy.channelName = channelName
        selected = copy
    }
    function dayStart(offset) {
        const d = new Date(nowMs)
        d.setHours(0, 0, 0, 0)
        d.setDate(d.getDate() + offset)
        return d.getTime()
    }
    // The day the grid shows at its left edge, 0 for today.
    readonly property int shownDay: {
        const ms = originMs + Math.max(0, list.contentX) / pxPerMinute * 60000
        return Math.max(0, Math.floor((ms - dayStart(0)) / 86400000))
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

    background: Rectangle { color: Theme.ground }

    component Chip: AbstractButton {
        id: chip
        property bool current: false
        implicitHeight: 32
        leftPadding: 13
        rightPadding: 13
        hoverEnabled: true
        font.pixelSize: 13
        font.weight: Font.Medium
        background: Rectangle {
            radius: height / 2
            color: chip.current ? Theme.dark ? "#e9eaee" : "#1d1d20" : chip.hovered ? Theme.selected : "transparent"
            border.width: chip.current ? 0 : 1
            border.color: Theme.line
        }
        contentItem: Label {
            text: chip.text
            font: chip.font
            color: chip.current ? Theme.dark ? "#0d0e11" : "white" : palette.windowText
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
    component Segment: AbstractButton {
        id: segment
        property bool current: false
        implicitHeight: 30
        leftPadding: 14
        rightPadding: 14
        hoverEnabled: true
        font.pixelSize: 13
        font.weight: Font.Medium
        background: Rectangle {
            radius: 8
            color: segment.current ? Theme.selected : "transparent"
        }
        contentItem: Label {
            text: segment.text
            font: segment.font
            color: segment.current ? palette.windowText : Theme.muted
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Toolbar.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.bottomMargin: 14
            spacing: 10
            Label {
                text: qsTr("Programme guide")
                font.pixelSize: 19
                font.weight: Font.DemiBold
                Layout.rightMargin: 6
            }
            Rectangle {
                implicitWidth: segments.implicitWidth + 6
                implicitHeight: segments.implicitHeight + 6
                radius: 10
                color: Theme.raised
                RowLayout {
                    id: segments
                    anchors.centerIn: parent
                    spacing: 2
                    Segment { text: qsTr("Grid"); current: grid.view === 0 && !grid.searching; onClicked: { searchField.text = ""; grid.view = 0 } }
                    Segment { text: qsTr("Now and next"); current: grid.view === 1 && !grid.searching; onClicked: { searchField.text = ""; grid.view = 1 } }
                }
            }
            RowLayout {
                visible: grid.view === 0 && !grid.searching
                spacing: 6
                Repeater {
                    model: grid.days
                    Chip {
                        required property int index
                        current: grid.shownDay === index
                        text: index === 0 ? qsTr("Today") : index === 1 ? qsTr("Tomorrow")
                              : new Date(grid.dayStart(index)).toLocaleDateString(Qt.locale(), "ddd d.")
                        onClicked: index === 0 ? grid.scrollTo(grid.nowMs - 30 * 60000)
                                               : grid.scrollTo(grid.dayStart(index) + 18 * 3600000)
                    }
                }
            }
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
            Label {
                visible: Tv.guideUpdate.running
                text: Tv.guideUpdate.status
                color: Theme.muted
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.maximumWidth: 260
            }
            RowLayout {
                visible: grid.view === 0 && !grid.searching
                spacing: 0
                Button { text: qsTr("20:15"); flat: true; onClicked: grid.primeTime() }
                Button { text: "−3 h"; flat: true; onClicked: list.contentX = Math.max(0, list.contentX - 180 * grid.pxPerMinute) }
                Button { text: "+3 h"; flat: true; onClicked: list.contentX = Math.min(list.contentWidth - list.width, list.contentX + 180 * grid.pxPerMinute) }
            }
            TextField {
                id: searchField
                Layout.fillWidth: true
                Layout.minimumWidth: 120
                Layout.maximumWidth: 240
                leftPadding: 32
                placeholderText: qsTr("Title or description")
                onTextChanged: searchTimer.restart()
                Keys.onEscapePressed: text !== "" ? text = "" : grid.close()
                background: Rectangle {
                    implicitHeight: 34
                    radius: 10
                    color: Theme.raised
                    border.width: searchField.activeFocus ? 1 : 0
                    border.color: Theme.accent
                }
                Icon {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: 15
                    height: 15
                    name: "search"
                    color: Theme.muted
                }
                Timer {
                    id: searchTimer
                    interval: 300
                    onTriggered: grid.results = grid.searching ? Tv.searchGuide(searchField.text) : []
                }
            }
            IconButton {
                visible: grid.closeButton
                iconName: "close"
                tip: qsTr("Close (Esc)")
                onClicked: grid.close()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

        // The grid, the list or the search, in a card.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 20
            radius: 16
            color: Theme.surface
            border.width: 1
            border.color: Theme.line
            clip: true

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 1
            visible: grid.view === 0 && !grid.searching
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
                height: 36
                Rectangle { anchors.fill: parent; color: Theme.surface }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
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
                        font.pixelSize: 12
                        font.features: { "tnum": 1 }
                        color: Theme.muted
                        opacity: index % 2 === 0 ? 1 : 0.6
                    }
                }
                Rectangle {
                    x: grid.xOf(grid.nowMs)
                    width: 2
                    height: parent.height
                    color: Theme.accentText
                }
                // Corner over the channel column.
                Rectangle {
                    x: list.contentX
                    width: grid.nameWidth
                    height: parent.height - 1
                    color: Theme.surface
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 16
                        color: Theme.muted
                        text: new Date(grid.originMs + Math.max(0, list.contentX) / grid.pxPerMinute * 60000)
                              .toLocaleDateString(Qt.locale(), "ddd d MMM")
                        font.pixelSize: 12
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
                    color: row.channelIndex === Tv.currentChannel ? grid.tint(Theme.accent, 0.07) : "transparent"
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
                        readonly property bool isSelected: grid.selected !== null && grid.selected.startMs === modelData.startMs
                                                           && grid.selected.channelIndex === row.channelIndex
                        x: startX + 2
                        y: 5
                        width: Math.max(2, endX - startX - 4)
                        height: row.height - 10
                        visible: onScreen
                        radius: 10
                        color: isSelected ? grid.tint(Theme.accent, Theme.dark ? 0.22 : 0.16)
                             : cellMouse.containsMouse ? Theme.selected
                             : modelData.running ? (Theme.dark ? "#1f232b" : "#e9ebf0") : (Theme.dark ? "#181b21" : "#f0f1f4")
                        border.color: isSelected ? Theme.accentText : "transparent"
                        border.width: 1

                        Column {
                            // Keep the text in view when the programme started off the left edge.
                            x: Math.max(10, list.contentX + grid.nameWidth - cell.x + 10)
                            width: cell.width - x - 8
                            spacing: 2
                            anchors.verticalCenter: parent.verticalCenter
                            visible: width > 12
                            Label {
                                width: parent.width
                                text: cell.modelData.title
                                elide: Text.ElideRight
                                font.pixelSize: 13
                                font.weight: Font.Medium
                            }
                            Label {
                                width: parent.width
                                text: (cell.planned ? "<font color=\"#ff7a70\">● " + qsTr("Planned") + "</font>  " : "") + cell.modelData.timeText
                                textFormat: Text.StyledText
                                elide: Text.ElideRight
                                font.pixelSize: 11
                                color: Theme.muted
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
                    color: Theme.accentText
                }

                // Channel column, fixed on the left.
                Rectangle {
                    x: list.contentX
                    width: grid.nameWidth
                    height: parent.height
                    color: grid.selectedRow === row.index ? Theme.selected : Theme.surface
                    z: 2
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 10
                        Label {
                            text: row.number > 0 ? row.number : ""
                            color: Theme.muted
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignRight
                            Layout.preferredWidth: 22
                        }
                        ChannelLogo {
                            logo: row.logo
                            name: row.name
                            initials: Tv.channels.initials(row.name)
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 30
                        }
                        Label { text: row.name; elide: Text.ElideRight; Layout.fillWidth: true; font.pixelSize: 13; font.weight: Font.Medium }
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
                    color: Theme.line
                }
            }

            Label {
                anchors.centerIn: parent
                width: parent.width - 60
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.muted
                text: qsTr("No channels in this view.")
            }
        }

        // Now and next of every channel.
        ListView {
            id: nowNext
            anchors.fill: parent
            anchors.margins: 1
            visible: grid.view === 1 && !grid.searching
            clip: true
            model: visible ? Tv.channels : null
            ScrollBar.vertical: ScrollBar {}
            header: Rectangle {
                width: ListView.view.width
                height: 40
                color: Theme.surface
                z: 2
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 16
                    Label { text: qsTr("Channel"); color: Theme.muted; font.pixelSize: 12; Layout.preferredWidth: 220 }
                    Label { text: qsTr("Now"); color: Theme.muted; font.pixelSize: 12; Layout.fillWidth: true; Layout.preferredWidth: 1 }
                    Label { text: qsTr("Next"); color: Theme.muted; font.pixelSize: 12; Layout.fillWidth: true; Layout.preferredWidth: 1 }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
            }
            headerPositioning: ListView.OverlayHeader
            delegate: ItemDelegate {
                id: nnRow
                required property int channelIndex
                required property string name
                required property string logo
                readonly property var events: { grid.revision; return Tv.guideRange(channelIndex, grid.nowMs, grid.nowMs + 6 * 3600000) }
                readonly property var now: events.length > 0 && events[0].running ? events[0] : null
                readonly property var next: now ? events[1] ?? null : events[0] ?? null
                readonly property bool nextPlanned: { Tv.recorder.recordings; return next !== null && Tv.isPlanned(channelIndex, next.startMs) }
                width: ListView.view.width
                height: 60
                padding: 0
                leftPadding: 16
                rightPadding: 16
                onClicked: if (now) grid.pick(now, channelIndex, name)
                onDoubleClicked: { Tv.play(channelIndex); grid.close() }
                background: Rectangle {
                    color: nnRow.hovered ? Theme.selected : "transparent"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
                }
                contentItem: RowLayout {
                    spacing: 16
                    RowLayout {
                        Layout.preferredWidth: 220
                        Layout.maximumWidth: 220
                        spacing: 10
                        ChannelLogo {
                            logo: nnRow.logo
                            name: nnRow.name
                            initials: Tv.channels.initials(nnRow.name)
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 30
                        }
                        Label { text: nnRow.name; font.weight: Font.Medium; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: 5
                        Label {
                            text: nnRow.now ? nnRow.now.title : "–"
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Rectangle {
                            visible: nnRow.now !== null
                            Layout.fillWidth: true
                            Layout.preferredHeight: 3
                            radius: 1.5
                            color: Theme.line
                            Rectangle {
                                width: parent.width * Math.max(0, nnRow.now ? nnRow.now.progress : 0)
                                height: parent.height
                                radius: 1.5
                                color: Theme.accentText
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        textFormat: Text.StyledText
                        elide: Text.ElideRight
                        color: Theme.muted
                        text: nnRow.next ? nnRow.next.startTime + "  <font color=\"" + palette.windowText + "\">" + nnRow.next.title + "</font>"
                                           + (nnRow.nextPlanned ? "  <font color=\"#ff7a70\">● " + qsTr("Planned") + "</font>" : "") : ""
                    }
                }
            }
        }

        // Search results.
        ListView {
            id: resultList
            anchors.fill: parent
            anchors.margins: 1
            visible: grid.searching
            clip: true
            model: grid.results
            ScrollBar.vertical: ScrollBar {}
            header: Label {
                width: ListView.view.width
                visible: !searchTimer.running
                padding: 16
                color: Theme.muted
                font.pixelSize: 12
                text: qsTr("%n programme(s) for “%1”, from now on", "", grid.results.length).arg(searchField.text)
            }
            delegate: ItemDelegate {
                id: resultRow
                required property var modelData
                readonly property bool planned: { Tv.recorder.recordings; return Tv.isPlanned(modelData.channelIndex, modelData.startMs) }
                width: ListView.view.width
                leftPadding: 16
                rightPadding: 16
                topPadding: 10
                bottomPadding: 10
                onClicked: grid.pick(modelData, modelData.channelIndex, modelData.channelName)
                onDoubleClicked: if (modelData.running) { Tv.play(modelData.channelIndex); grid.close() }
                background: Rectangle {
                    color: resultRow.hovered ? Theme.selected : "transparent"
                    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.line }
                }
                contentItem: RowLayout {
                    spacing: 16
                    Label {
                        text: resultRow.modelData.day + " " + resultRow.modelData.startTime
                        color: Theme.muted
                        font.pixelSize: 12
                        Layout.preferredWidth: 150
                        elide: Text.ElideRight
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: resultRow.modelData.title; font.weight: Font.Medium; elide: Text.ElideRight; Layout.fillWidth: true }
                        Label { text: resultRow.modelData.channelName; color: Theme.muted; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                    }
                    Label {
                        visible: resultRow.planned
                        text: "● " + qsTr("Planned")
                        color: "#ff7a70"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: resultList.count === 0 && !searchTimer.running
                color: Theme.muted
                text: qsTr("Nothing found")
            }
        }
        }

        // Details of the selected programme.
        Rectangle {
            visible: grid.selected !== null
            Layout.fillHeight: true
            Layout.preferredWidth: 340
            color: Theme.surface
            Rectangle { width: 1; height: parent.height; color: Theme.line }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 22
                anchors.leftMargin: 23
                spacing: 14

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: {
                            const m = grid.selected
                            if (!m) return ""
                            let parts = [m.channelName, m.day + " " + m.timeText]
                            if (m.genre) parts.push(m.genre)
                            if (m.age > 0) parts.push(qsTr("from %1").arg(m.age))
                            return parts.join(" · ")
                        }
                        color: Theme.muted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    IconButton { iconName: "close"; iconColor: Theme.muted; tip: qsTr("Close"); onClicked: grid.selected = null }
                }
                Label {
                    text: grid.selected ? grid.selected.title : ""
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    ActionButton {
                        readonly property bool planned: {
                            Tv.recorder.recordings
                            return grid.selected !== null && Tv.isPlanned(grid.selected.channelIndex, grid.selected.startMs)
                        }
                        Layout.fillWidth: true
                        text: planned ? "● " + qsTr("Planned") : qsTr("Record")
                        danger: !planned
                        enabled: grid.selected !== null && !planned
                        onClicked: Tv.recordEvent(grid.selected.channelIndex, grid.selected)
                    }
                    ActionButton {
                        visible: grid.selected !== null && grid.selected.running
                        primary: true
                        Layout.fillWidth: true
                        text: qsTr("Watch")
                        onClicked: { Tv.play(grid.selected.channelIndex); grid.close() }
                    }
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        lineHeight: 1.25
                        color: Theme.dark ? "#c3c6cd" : "#3a3d44"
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
}
