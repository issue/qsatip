// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QSatip

// Server choice, channel views and the channel list, with editing.
Pane {
    id: sidebar
    padding: 8

    signal scanRequested()
    signal settingsRequested()
    signal serverDetailsRequested()
    signal recordingsRequested()
    signal tvModeRequested()

    readonly property ChannelModel channels: Tv.channels
    readonly property bool editing: channels.editing
    readonly property int favouriteList: channels.view - 3 // -1 and below: not a favourites view

    component HeaderButton: ToolButton {
        id: button
        property string iconName
        property color iconColor: palette.buttonText
        property string tip
        implicitWidth: 36
        implicitHeight: 36
        contentItem: Icon {
            name: button.iconName
            color: button.iconColor
            opacity: button.enabled ? 1 : 0.4
            implicitWidth: 20
            implicitHeight: 20
        }
        ToolTip.visible: hovered && tip !== ""
        ToolTip.text: tip
    }

    function focusSearch() {
        search.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            ComboBox {
                id: serverBox
                Layout.fillWidth: true
                model: Tv.servers
                textRole: "name"
                currentIndex: Tv.currentServer
                displayText: count === 0 ? qsTr("Looking for servers…") : currentText
                onActivated: (index) => Tv.selectServer(index)
            }
            HeaderButton {
                iconName: "record"
                iconColor: Tv.recorder.activeCount > 0 ? "#e04040" : sidebar.palette.buttonText
                onClicked: sidebar.recordingsRequested()
                tip: Tv.recorder.activeCount > 0 ? qsTr("Recordings (%1 running)").arg(Tv.recorder.activeCount) : qsTr("Recordings")
            }
            HeaderButton {
                iconName: "settings"
                onClicked: sidebar.settingsRequested()
                tip: qsTr("Settings")
            }
            HeaderButton {
                id: menuButton
                iconName: "more"
                tip: qsTr("Channel list")
                enabled: Tv.currentServer >= 0
                onClicked: mainMenu.open()

                Menu {
                    id: mainMenu
                    y: menuButton.height
                    MenuItem { text: qsTr("Search for channels…"); onTriggered: sidebar.scanRequested() }
                    MenuItem { text: qsTr("Server details…"); onTriggered: sidebar.serverDetailsRequested() }
                    MenuItem { text: qsTr("TV mode (F10)"); onTriggered: sidebar.tvModeRequested() }
                    MenuItem {
                        text: sidebar.editing ? qsTr("Finish editing") : qsTr("Edit channel list")
                        onTriggered: sidebar.channels.editing = !sidebar.editing
                    }
                    MenuSeparator {}
                    MenuItem { text: qsTr("Sort by number"); onTriggered: sidebar.channels.sortByNumber() }
                    MenuItem { text: qsTr("Sort by name"); onTriggered: sidebar.channels.sortByName() }
                    MenuItem {
                        text: Tv.guideUpdate.running ? qsTr("Stop updating the guide") : qsTr("Update programme guide")
                        enabled: sidebar.channels.totalCount > 0
                        onTriggered: Tv.guideUpdate.running ? Tv.guideUpdate.cancel() : Tv.updateGuide()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Load the server's channel list")
                        onTriggered: Tv.importServerList()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Export for other players (M3U)…")
                        enabled: sidebar.channels.totalCount > 0
                        onTriggered: exportDialog.openFor(true)
                    }
                    MenuItem {
                        text: qsTr("Back up the channel list…")
                        enabled: sidebar.channels.totalCount > 0
                        onTriggered: exportDialog.openFor(false)
                    }
                    MenuItem {
                        text: qsTr("Import a channel list…")
                        onTriggered: importDialog.open()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("New favourites list…")
                        onTriggered: textDialog.ask(qsTr("New favourites list"), qsTr("Favourites"), (name) => {
                            sidebar.channels.view = sidebar.channels.addFavouriteList(name)
                        })
                    }
                    MenuItem {
                        text: qsTr("Rename this favourites list…")
                        enabled: sidebar.favouriteList >= 0
                        onTriggered: {
                            const list = sidebar.favouriteList
                            textDialog.ask(qsTr("Rename favourites list"), sidebar.channels.favouriteNames[list],
                                           (name) => sidebar.channels.renameFavouriteList(list, name))
                        }
                    }
                    MenuItem {
                        text: qsTr("Delete this favourites list")
                        enabled: sidebar.favouriteList >= 0
                        onTriggered: sidebar.channels.removeFavouriteList(sidebar.favouriteList)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            ComboBox {
                id: viewBox
                Layout.fillWidth: true
                model: sidebar.channels.viewNames
                currentIndex: sidebar.channels.view
                onActivated: (index) => sidebar.channels.view = index
            }
            ToolButton {
                id: filterButton
                readonly property bool active: sidebar.channels.hdOnly || sidebar.channels.access !== ChannelModel.AnyAccess
                text: active ? qsTr("Filter •") : qsTr("Filter")
                onClicked: filterMenu.open()
                Menu {
                    id: filterMenu
                    y: filterButton.height
                    MenuItem {
                        text: qsTr("HD only")
                        checkable: true
                        checked: sidebar.channels.hdOnly
                        onTriggered: sidebar.channels.hdOnly = checked
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Free and encrypted")
                        checkable: true
                        checked: sidebar.channels.access === ChannelModel.AnyAccess
                        onTriggered: sidebar.channels.access = ChannelModel.AnyAccess
                    }
                    MenuItem {
                        text: qsTr("Free only")
                        checkable: true
                        checked: sidebar.channels.access === ChannelModel.FreeOnly
                        onTriggered: sidebar.channels.access = ChannelModel.FreeOnly
                    }
                    MenuItem {
                        text: qsTr("Encrypted only")
                        checkable: true
                        checked: sidebar.channels.access === ChannelModel.ScrambledOnly
                        onTriggered: sidebar.channels.access = ChannelModel.ScrambledOnly
                    }
                }
            }
        }

        TextField {
            id: search
            Layout.fillWidth: true
            placeholderText: qsTr("Search channels")
            text: sidebar.channels.filter
            onTextChanged: sidebar.channels.filter = text
            Keys.onDownPressed: { channelList.forceActiveFocus(); channelList.currentIndex = 0 }
            Keys.onReturnPressed: if (channelList.count > 0) Tv.play(sidebar.channels.channelOfRow(0))
            Keys.onEscapePressed: text = ""
        }

        // Shown while editing.
        Frame {
            Layout.fillWidth: true
            visible: sidebar.editing
            padding: 6
            RowLayout {
                anchors.fill: parent
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                    text: sidebar.channels.canReorder ? qsTr("Drag ≡ to move a channel. Right-click for more.")
                          : sidebar.channels.view === 1 || sidebar.channels.view === 2
                            ? qsTr("Switch to all channels or a favourites list to change the order.")
                            : qsTr("Clear the search to change the order.")
                }
                Button {
                    text: qsTr("Done")
                    onClicked: sidebar.channels.editing = false
                }
            }
        }

        ListView {
            id: channelList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: sidebar.channels
            currentIndex: sidebar.channels.rowOfChannel(Tv.currentChannel)
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar {}
            keyNavigationEnabled: true
            moveDisplaced: Transition { NumberAnimation { properties: "y"; duration: 120 } }

            delegate: ItemDelegate {
                id: row
                required property int index
                required property int number
                required property string name
                required property string initials
                required property string logo
                required property int channelIndex
                required property bool playable
                required property bool hidden
                required property bool radio
                required property bool hd
                required property bool scrambled
                required property bool favourite
                required property string nowTitle
                required property double nowProgress
                width: ListView.view.width
                enabled: playable || sidebar.editing
                highlighted: channelIndex === Tv.currentChannel
                opacity: hidden ? 0.45 : 1
                onClicked: if (!sidebar.editing) Tv.play(channelIndex)
                onDoubleClicked: if (sidebar.editing) Tv.play(channelIndex)

                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: rowMenu.openFor(row)
                }
                onPressAndHold: rowMenu.openFor(row)

                contentItem: RowLayout {
                    spacing: 10

                    // Drag handle: moves the row while the mouse moves.
                    Label {
                        visible: sidebar.channels.canReorder
                        text: "≡"
                        font.pixelSize: 18
                        opacity: 0.7
                        Layout.preferredWidth: 18
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -6
                            cursorShape: Qt.SizeVerCursor
                            preventStealing: true
                            onPositionChanged: (mouse) => {
                                const p = mapToItem(channelList.contentItem, mouse.x, mouse.y)
                                const to = channelList.indexAt(10, p.y)
                                if (to >= 0 && to !== row.index)
                                    sidebar.channels.moveRow(row.index, to)
                            }
                        }
                    }
                    Label {
                        text: row.hidden ? "–" : row.number
                        opacity: 0.6
                        horizontalAlignment: Text.AlignRight
                        Layout.preferredWidth: 32
                    }
                    ChannelLogo {
                        logo: row.logo
                        name: row.name
                        initials: row.initials
                        round: row.radio && row.logo === ""
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 32
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            text: row.name
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        // The programme on now, from the guide.
                        Label {
                            visible: row.nowTitle !== "" && !sidebar.editing
                            text: row.nowTitle
                            elide: Text.ElideRight
                            font.pixelSize: 11
                            opacity: 0.6
                            Layout.fillWidth: true
                        }
                        Rectangle {
                            visible: row.nowProgress >= 0 && !sidebar.editing
                            Layout.fillWidth: true
                            Layout.preferredHeight: 2
                            color: Qt.rgba(0.5, 0.5, 0.5, 0.3)
                            Rectangle {
                                width: parent.width * Math.max(0, row.nowProgress)
                                height: parent.height
                                color: palette.highlight
                            }
                        }
                    }
                    Label {
                        visible: row.scrambled
                        text: "🔒"
                        font.pixelSize: 11
                        opacity: 0.7
                    }
                    Label {
                        visible: row.hd
                        text: "HD"
                        font.pixelSize: 10
                        font.bold: true
                        opacity: 0.6
                    }
                    Label {
                        visible: row.favourite
                        text: "★"
                        opacity: 0.8
                    }
                    ToolButton {
                        visible: sidebar.editing
                        text: row.hidden ? qsTr("Show") : qsTr("Hide")
                        font.pixelSize: 11
                        onClicked: sidebar.channels.setHidden(row.channelIndex, !row.hidden)
                    }
                }
            }

            Keys.onReturnPressed: Tv.play(sidebar.channels.channelOfRow(currentIndex))
            Keys.onPressed: (event) => {
                // Ctrl+Up/Down moves the selected channel while editing.
                if (!sidebar.channels.canReorder || !(event.modifiers & Qt.ControlModifier))
                    return
                const to = event.key === Qt.Key_Up ? currentIndex - 1 : event.key === Qt.Key_Down ? currentIndex + 1 : -1
                if (to >= 0 && to < count) {
                    sidebar.channels.moveRow(currentIndex, to)
                    currentIndex = to
                    event.accepted = true
                }
            }

            BusyIndicator {
                anchors.centerIn: parent
                running: Tv.loadingChannels
            }
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 32
                visible: !Tv.loadingChannels && channelList.count === 0
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    opacity: 0.6
                    text: Tv.servers.count === 0 ? qsTr("No servers found yet. Add one in the settings.")
                          : search.text ? qsTr("No channel matches")
                          : sidebar.favouriteList >= 0 ? qsTr("This list is empty. Right-click a channel to add it.")
                          : qsTr("No channels")
                }
                Button {
                    Layout.alignment: Qt.AlignHCenter
                    visible: Tv.currentServer >= 0 && sidebar.channels.totalCount === 0
                    text: qsTr("Search for channels…")
                    onClicked: sidebar.scanRequested()
                }
            }
        }

        // Guide update in progress.
        RowLayout {
            Layout.fillWidth: true
            visible: Tv.guideUpdate.running
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: Tv.guideUpdate.status
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                ProgressBar { value: Tv.guideUpdate.progress; Layout.fillWidth: true }
            }
            IconButton { iconName: "close"; onClicked: Tv.guideUpdate.cancel() }
        }

        Label {
            Layout.fillWidth: true
            visible: Tv.currentServer >= 0 && sidebar.channels.totalCount > 0
            font.pixelSize: 11
            opacity: 0.5
            text: (sidebar.channels.source === "scan" ? qsTr("%n channel(s), from a search", "", sidebar.channels.totalCount)
                                                     : qsTr("%n channel(s), from the server's list", "", sidebar.channels.totalCount))
        }
    }

    // One menu for all rows, opened for the row that was clicked.
    Menu {
        id: rowMenu
        property int channelIndex: -1
        property string channelName
        property bool channelHidden
        property bool channelPlayable

        function openFor(r) {
            channelIndex = r.channelIndex
            channelName = r.name
            channelHidden = r.hidden
            channelPlayable = r.playable
            popup()
        }

        MenuItem { text: qsTr("Play"); enabled: rowMenu.channelPlayable; onTriggered: Tv.play(rowMenu.channelIndex) }
        MenuSeparator {}
        Menu {
            id: favMenu
            title: qsTr("Favourites")
            Repeater {
                model: sidebar.channels.favouriteNames
                MenuItem {
                    required property int index
                    required property string modelData
                    text: modelData
                    checkable: true
                    // Re-read when the menu opens.
                    checked: rowMenu.visible && sidebar.channels.isFavourite(rowMenu.channelIndex, index)
                    onTriggered: sidebar.channels.setFavourite(rowMenu.channelIndex, index, checked)
                }
            }
            MenuSeparator { visible: sidebar.channels.favouriteNames.length > 0 }
            MenuItem {
                text: qsTr("New list…")
                onTriggered: {
                    const channel = rowMenu.channelIndex
                    textDialog.ask(qsTr("New favourites list"), qsTr("Favourites"), (name) => {
                        const view = sidebar.channels.addFavouriteList(name)
                        sidebar.channels.setFavourite(channel, view - 3, true)
                    })
                }
            }
        }
        MenuItem {
            text: qsTr("Remove from this list")
            visible: sidebar.favouriteList >= 0
            height: visible ? implicitHeight : 0
            onTriggered: sidebar.channels.setFavourite(rowMenu.channelIndex, sidebar.favouriteList, false)
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Rename…")
            onTriggered: {
                const channel = rowMenu.channelIndex
                textDialog.ask(qsTr("Rename channel"), rowMenu.channelName, (name) => sidebar.channels.rename(channel, name),
                               qsTr("Leave it empty for the broadcast name."))
            }
        }
        MenuItem {
            text: qsTr("Choose logo…")
            onTriggered: logoDialog.openFor(rowMenu.channelIndex, rowMenu.channelName)
        }
        MenuItem {
            text: rowMenu.channelHidden ? qsTr("Show") : qsTr("Hide")
            onTriggered: sidebar.channels.setHidden(rowMenu.channelIndex, !rowMenu.channelHidden)
        }
        MenuItem {
            text: qsTr("Delete")
            onTriggered: sidebar.channels.removeChannel(rowMenu.channelIndex)
        }
    }

    TextDialog {
        id: textDialog
        parent: Overlay.overlay
    }

    LogoDialog {
        id: logoDialog
        parent: Overlay.overlay
    }

    FileDialog {
        id: exportDialog
        property bool m3u: true
        fileMode: FileDialog.SaveFile
        title: m3u ? qsTr("Export channels as M3U") : qsTr("Back up the channel list")
        nameFilters: m3u ? [qsTr("M3U playlists (*.m3u *.m3u8)")] : [qsTr("Channel lists (*.json)")]
        defaultSuffix: m3u ? "m3u" : "json"
        function openFor(asM3u) {
            m3u = asM3u
            selectedFile = Tv.suggestedExportName(asM3u)
            open()
        }
        onAccepted: Tv.exportChannels(selectedFile)
    }

    FileDialog {
        id: importDialog
        fileMode: FileDialog.OpenFile
        title: qsTr("Import a channel list")
        nameFilters: [qsTr("Channel lists (*.json *.m3u *.m3u8)"), qsTr("All files (*)")]
        onAccepted: {
            if (sidebar.channels.totalCount === 0)
                Tv.importChannels(selectedFile)
            else
                confirmImport.open()
        }
    }

    Dialog {
        id: confirmImport
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Replace the channel list?")
        standardButtons: Dialog.Yes | Dialog.Cancel
        Label {
            width: 340
            wrapMode: Text.Wrap
            text: qsTr("The list of this server is replaced by the imported one. A backup (.json) brings back its favourites too; for an M3U list, channels that are in both keep their names and hidden state.")
        }
        onAccepted: Tv.importChannels(importDialog.selectedFile)
    }
}
