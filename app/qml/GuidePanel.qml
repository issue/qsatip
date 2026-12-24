// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Programme guide: the programmes of one channel, and a search over all.
Pane {
    id: panel
    padding: 0
    visible: false

    property int channelIndex: -1
    property var events: []
    property var results: []
    property int expanded: -1

    function open() {
        openFor(Tv.currentChannel)
    }
    function openFor(index) {
        channelIndex = index
        refresh()
        visible = true
        tabs.currentIndex === 1 ? searchField.forceActiveFocus() : eventList.forceActiveFocus()
    }
    function close() {
        visible = false
    }
    function refresh() {
        events = Tv.guideEvents(channelIndex)
        expanded = -1
        if (searchField.text.length > 1)
            results = Tv.searchGuide(searchField.text)
    }
    // The previous or next channel of the sidebar's view.
    function browse(delta) {
        const row = Tv.channels.rowOfChannel(channelIndex)
        const next = Tv.channels.channelOfRow(row + delta)
        if (next >= 0) {
            channelIndex = next
            refresh()
        }
    }

    Connections {
        target: Tv
        // New guide data while the panel is open.
        function onNowNextChanged() { if (panel.visible && panel.expanded < 0) panel.events = Tv.guideEvents(panel.channelIndex) }
    }

    Keys.onEscapePressed: close()
    Keys.onLeftPressed: browse(-1)
    Keys.onRightPressed: browse(1)

    background: Rectangle {
        radius: 16
        color: "#eb0f1115"
        border.width: 1
        border.color: "#14ffffff"
    }
    palette.windowText: "#e9eaee"
    palette.text: "#e9eaee"

    component Tab: AbstractButton {
        id: tab
        property bool current: false
        Layout.fillWidth: true
        implicitHeight: 30
        hoverEnabled: true
        font.pixelSize: 13
        font.weight: Font.Medium
        background: Rectangle { radius: 8; color: tab.current ? "#262a33" : "transparent" }
        contentItem: Label {
            text: tab.text
            font: tab.font
            color: tab.current ? "#e9eaee" : "#8d93a0"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                id: tabs
                property int currentIndex: 0
                onCurrentIndexChanged: if (currentIndex === 1) searchField.forceActiveFocus()
                Layout.fillWidth: true
                implicitHeight: 36
                radius: 10
                color: "#1c1f26"
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 3
                    spacing: 2
                    Tab { text: qsTr("Channel"); current: tabs.currentIndex === 0; onClicked: tabs.currentIndex = 0 }
                    Tab { text: qsTr("Search"); current: tabs.currentIndex === 1; onClicked: tabs.currentIndex = 1 }
                }
            }
            IconButton { iconName: "close"; iconColor: "#8d93a0"; tip: qsTr("Close"); onClicked: panel.close() }
        }

        // One channel.
        ColumnLayout {
            visible: tabs.currentIndex === 0
            Layout.fillWidth: true
            Layout.fillHeight: true

            RowLayout {
                Layout.fillWidth: true
                ToolButton { text: "‹"; font.pixelSize: 20; onClicked: panel.browse(-1) }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    font.weight: Font.DemiBold
                    font.pixelSize: 16
                    elide: Text.ElideRight
                    text: Tv.nameOf(panel.channelIndex)
                }
                ToolButton { text: "›"; font.pixelSize: 20; onClicked: panel.browse(1) }
            }

            ListView {
                id: eventList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: panel.events
                ScrollBar.vertical: ScrollBar {}
                delegate: EventRow {
                    width: ListView.view.width
                    showDay: index === 0 || panel.events[index - 1].day !== modelData.day
                    expanded: panel.expanded === index
                    onToggleRequested: panel.expanded = panel.expanded === index ? -1 : index
                    onWatch: Tv.play(panel.channelIndex)
                    planned: { Tv.recorder.recordings; return Tv.isPlanned(panel.channelIndex, modelData.startMs) }
                    onRecord: Tv.recordEvent(panel.channelIndex, modelData)
                }

                Label {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: eventList.count === 0
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    opacity: 0.6
                    text: Tv.hasGuide(panel.channelIndex)
                          ? qsTr("No programme data yet. It comes in while a channel of this transmitter plays.")
                          : qsTr("This channel is not known to the guide yet. Watch it for a moment, or search for channels.")
                }
            }
        }

        // Search over all channels.
        ColumnLayout {
            visible: tabs.currentIndex === 1
            Layout.fillWidth: true
            Layout.fillHeight: true

            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("Title or description")
                onTextChanged: searchTimer.restart()
                Keys.onEscapePressed: panel.close()
                Timer {
                    id: searchTimer
                    interval: 300
                    onTriggered: {
                        panel.expanded = -1
                        panel.results = searchField.text.length > 1 ? Tv.searchGuide(searchField.text) : []
                    }
                }
            }
            ListView {
                id: resultList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: panel.results
                ScrollBar.vertical: ScrollBar {}
                delegate: EventRow {
                    width: ListView.view.width
                    showDay: index === 0 || panel.results[index - 1].day !== modelData.day
                    channelName: modelData.channelName
                    expanded: panel.expanded === index
                    onToggleRequested: panel.expanded = panel.expanded === index ? -1 : index
                    onWatch: Tv.play(modelData.channelIndex)
                    planned: { Tv.recorder.recordings; return Tv.isPlanned(modelData.channelIndex, modelData.startMs) }
                    onRecord: Tv.recordEvent(modelData.channelIndex, modelData)
                }
                Label {
                    anchors.centerIn: parent
                    visible: resultList.count === 0 && searchField.text.length > 1
                    opacity: 0.6
                    text: qsTr("Nothing found")
                }
            }
        }
    }

    component EventRow: ItemDelegate {
        id: eventRow
        required property var modelData
        required property int index
        property bool showDay: false
        property bool expanded: false
        property string channelName: ""
        property bool planned: false
        signal toggleRequested()
        signal watch()
        signal record()

        onClicked: toggleRequested()
        padding: 8
        leftPadding: 10
        rightPadding: 10
        background: Rectangle {
            radius: 10
            color: eventRow.expanded ? "#1c1f26" : eventRow.hovered ? "#171a20" : "transparent"
        }

        contentItem: ColumnLayout {
            spacing: 3
            Label {
                visible: eventRow.showDay
                text: eventRow.modelData.day
                font.pixelSize: 11
                font.weight: Font.DemiBold
                font.capitalization: Font.AllUppercase
                color: "#8d93a0"
                topPadding: eventRow.index === 0 ? 0 : 10
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    text: eventRow.modelData.startTime
                    font.features: { "tnum": 1 }
                    color: eventRow.modelData.running ? "#e9eaee" : "#8d93a0"
                    Layout.preferredWidth: 64
                    Layout.alignment: Qt.AlignTop
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        visible: eventRow.channelName !== ""
                        text: eventRow.channelName
                        font.pixelSize: 11
                        opacity: 0.6
                    }
                    Label {
                        text: (eventRow.planned ? "<font color=\"#ff7a70\">●</font> " : "") + eventRow.modelData.title
                        textFormat: Text.StyledText
                        font.weight: eventRow.modelData.running ? Font.DemiBold : Font.Normal
                        wrapMode: eventRow.expanded ? Text.Wrap : Text.NoWrap
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: !eventRow.expanded && eventRow.modelData.shortText !== ""
                        text: eventRow.modelData.shortText
                        font.pixelSize: 12
                        color: "#8d93a0"
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        visible: eventRow.modelData.running
                        Layout.fillWidth: true
                        Layout.preferredHeight: 3
                        Layout.topMargin: 3
                        radius: 1.5
                        color: "#2a2e37"
                        Rectangle {
                            width: parent.width * Math.max(0, Math.min(1, eventRow.modelData.progress))
                            height: parent.height
                            radius: 1.5
                            color: Theme.accentText
                        }
                    }

                    // Details.
                    ColumnLayout {
                        visible: eventRow.expanded
                        Layout.fillWidth: true
                        spacing: 4
                        Label {
                            text: {
                                const m = eventRow.modelData
                                let parts = [m.timeText, qsTr("%1 min").arg(m.minutes)]
                                if (m.genre) parts.push(m.genre)
                                if (m.age > 0) parts.push(qsTr("from %1").arg(m.age))
                                return parts.join("  ·  ")
                            }
                            font.pixelSize: 12
                            color: "#8d93a0"
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: text !== ""
                            text: eventRow.modelData.shortText
                            font.italic: true
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: text !== ""
                            text: eventRow.modelData.longText
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            Layout.topMargin: 4
                            spacing: 8
                            ActionButton {
                                visible: eventRow.modelData.running
                                primary: true
                                text: qsTr("Watch")
                                onClicked: eventRow.watch()
                            }
                            ActionButton {
                                text: eventRow.planned ? "● " + qsTr("Planned") : qsTr("Record")
                                danger: !eventRow.planned
                                enabled: !eventRow.planned
                                onClicked: eventRow.record()
                            }
                        }
                    }
                }
            }
        }
    }
}
