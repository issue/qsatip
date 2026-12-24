// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// The next programmes of the channel that plays, under the picture.
ColumnLayout {
    id: upNext
    signal guideClicked()
    signal eventClicked()

    spacing: 10
    visible: events.length > 0
    property var events: []

    function refresh() {
        events = Tv.currentChannel >= 0 ? Tv.guideEvents(Tv.currentChannel).filter(e => !e.running).slice(0, 4) : []
    }
    Component.onCompleted: refresh()
    Connections {
        target: Tv
        function onCurrentChannelChanged() { upNext.refresh() }
        function onNowNextChanged() { upNext.refresh() }
        function onGuideChanged() { upNext.refresh() }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: qsTr("Up next on %1").arg(Tv.channelName)
            font.pixelSize: 15
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
        Label {
            text: "<a href=\"#\">" + qsTr("Open guide") + "</a>"
            linkColor: Theme.accentText
            font.pixelSize: 13
            onLinkActivated: upNext.guideClicked()
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Repeater {
            model: upNext.events
            AbstractButton {
                id: card
                required property var modelData
                readonly property bool planned: { Tv.recorder.recordings; return Tv.isPlanned(Tv.currentChannel, modelData.startMs) }
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                hoverEnabled: true
                padding: 12
                leftPadding: 14
                rightPadding: 14
                onClicked: upNext.eventClicked()
                ToolTip.visible: hovered && modelData.shortText !== ""
                ToolTip.text: modelData.shortText
                ToolTip.delay: 600
                background: Rectangle {
                    radius: 12
                    color: card.hovered ? Theme.selected : Theme.surface
                    border.width: 1
                    border.color: Theme.line
                }
                contentItem: ColumnLayout {
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: card.modelData.day === qsTr("Today") ? card.modelData.startTime
                                  : card.modelData.day + ", " + card.modelData.startTime
                            color: Theme.muted
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: card.planned
                            text: "● " + qsTr("Planned")
                            color: "#ff7a70"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                    Label {
                        text: card.modelData.title
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: card.modelData.genre !== "" ? card.modelData.genre : qsTr("%n min", "", card.modelData.minutes)
                        color: Theme.muted
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }
        }
        // Keeps cards at a quarter of the width when there are fewer.
        Repeater {
            model: Math.max(0, 4 - upNext.events.length)
            Item { Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
    }
}
