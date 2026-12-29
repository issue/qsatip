// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QSatip

// Server choice, channel views and the channel list, with editing.
Rectangle {
    id: sidebar
    color: Theme.surface

    signal scanRequested()
    signal serverDetailsRequested()
    signal tvModeRequested()
    signal hideRequested()

    readonly property ChannelModel channels: Tv.channels
    readonly property bool editing: channels.editing
    readonly property int favouriteList: channels.view - 3 // -1 and below: not a favourites view

    component HeaderButton: ToolButton {
        id: button
        property string iconName
        property color iconColor: Theme.muted
        property string tip
        implicitWidth: 34
        implicitHeight: 34
        Accessible.name: tip
        contentItem: Icon {
            name: button.iconName
            color: button.iconColor
            opacity: button.enabled ? 1 : 0.4
            implicitWidth: 19
            implicitHeight: 19
        }
        ToolTip.visible: hovered && tip !== ""
        ToolTip.text: tip
    }

    // A flat button with a rounded field look, for the server and the list.
    component FieldButton: AbstractButton {
        id: field
        property alias label: fieldLabel.text
        property string iconName: "down"
        property bool dot: false
        implicitHeight: 34
        hoverEnabled: true
        leftPadding: 12
        rightPadding: 10
        background: Rectangle {
            radius: 10
            color: field.down || field.hovered ? Theme.selected : Theme.raised
        }
        contentItem: RowLayout {
            spacing: 6
            Label {
                id: fieldLabel
                elide: Text.ElideRight
                font.weight: Font.Medium
                Layout.fillWidth: true
            }
            Rectangle {
                visible: field.dot
                width: 6
                height: 6
                radius: 3
                color: Theme.accentText
            }
            Icon {
                name: field.iconName
                color: Theme.muted
                implicitWidth: 15
                implicitHeight: 15
            }
        }
    }

    function focusSearch() {
        search.forceActiveFocus()
    }

    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: Theme.line
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.rightMargin: 1
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Layout.bottomMargin: 10
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: qsTr("Channels")
                    font.pixelSize: 19
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                HeaderButton {
                    iconName: "edit"
                    iconColor: sidebar.editing ? Theme.accentText : Theme.muted
                    tip: sidebar.editing ? qsTr("Finish editing") : qsTr("Edit channel list")
                    enabled: Tv.currentServer >= 0
                    onClicked: sidebar.channels.editing = !sidebar.editing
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
                        MenuItem {
                            text: qsTr("Load the server's channel list")
                            onTriggered: Tv.askForOrder() ? orderDialog.open() : Tv.importServerList()
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: Tv.guideUpdate.running ? qsTr("Stop updating the guide") : qsTr("Update programme guide")
                            enabled: sidebar.channels.totalCount > 0
                            onTriggered: Tv.guideUpdate.running ? Tv.guideUpdate.cancel() : Tv.updateGuide()
                        }
                        MenuSeparator {}
                        MenuItem { text: qsTr("Sort by number"); onTriggered: sidebar.channels.sortByNumber() }
                        MenuItem { text: qsTr("Sort by name"); onTriggered: sidebar.channels.sortByName() }
                        MenuItem {
                            text: sidebar.editing ? qsTr("Finish editing") : qsTr("Edit channel list")
                            onTriggered: sidebar.channels.editing = !sidebar.editing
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
                        MenuItem { text: qsTr("TV mode (F10)"); onTriggered: sidebar.tvModeRequested() }
                    }
                }
                HeaderButton {
                    iconName: "sidebar"
                    tip: qsTr("Hide the channel list")
                    onClicked: sidebar.hideRequested()
                }
            }

            // The server, with a list of all of them.
            AbstractButton {
                id: serverButton
                Layout.fillWidth: true
                implicitHeight: 56
                hoverEnabled: true
                padding: 10
                onClicked: serverPopup.opened ? serverPopup.close() : serverPopup.open()
                Accessible.name: qsTr("Server: %1").arg(serverName.text)
                background: Rectangle {
                    radius: 12
                    color: serverButton.hovered || serverPopup.opened ? Theme.selected : Theme.raised
                    border.width: 1
                    border.color: Theme.line
                }
                contentItem: RowLayout {
                    spacing: 10
                    Rectangle {
                        Layout.preferredWidth: 34
                        Layout.preferredHeight: 34
                        radius: 9
                        color: Theme.selected
                        Icon {
                            anchors.centerIn: parent
                            name: "server"
                            color: Theme.accentText
                            width: 18
                            height: 18
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            id: serverName
                            text: Tv.servers.count === 0 ? qsTr("Looking for servers…")
                                  : Tv.currentServer < 0 ? qsTr("Pick a server")
                                  : (Tv.servers.count, Tv.serverDetails(Tv.currentServer).name)
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: Tv.currentServer >= 0 && sidebar.channels.totalCount > 0
                            text: qsTr("%n channel(s)", "", sidebar.channels.totalCount)
                            color: Theme.muted
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    Icon {
                        name: "down"
                        color: Theme.muted
                        implicitWidth: 16
                        implicitHeight: 16
                    }
                }

                Popup {
                    id: serverPopup
                    y: serverButton.height + 6
                    width: serverButton.width
                    padding: 6
                    background: Rectangle {
                        radius: 12
                        color: Theme.raised
                        border.width: 1
                        border.color: Theme.line
                    }
                    contentItem: ColumnLayout {
                        spacing: 0
                        Repeater {
                            model: Tv.servers
                            ItemDelegate {
                                id: serverRow
                                required property int index
                                required property string name
                                required property string host
                                Layout.fillWidth: true
                                padding: 8
                                onClicked: { serverPopup.close(); Tv.selectServer(index) }
                                background: Rectangle {
                                    radius: 8
                                    color: serverRow.hovered ? Theme.selected : "transparent"
                                }
                                contentItem: RowLayout {
                                    spacing: 10
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1
                                        Label { text: serverRow.name; elide: Text.ElideRight; Layout.fillWidth: true }
                                        Label {
                                            text: serverRow.host
                                            color: Theme.muted
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }
                                    Label {
                                        visible: serverRow.index === Tv.currentServer
                                        text: "✓"
                                        color: Theme.accentText
                                    }
                                }
                            }
                        }
                        MenuSeparator { Layout.fillWidth: true }
                        ItemDelegate {
                            Layout.fillWidth: true
                            text: qsTr("Server details…")
                            enabled: Tv.currentServer >= 0
                            onClicked: { serverPopup.close(); sidebar.serverDetailsRequested() }
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FieldButton {
                    id: viewButton
                    Layout.fillWidth: true
                    label: sidebar.channels.viewNames[sidebar.channels.view] ?? ""
                    onClicked: viewMenu.open()

                    Menu {
                        id: viewMenu
                        y: viewButton.height + 4
                        Repeater {
                            model: sidebar.channels.viewNames.slice(0, 3)
                            MenuItem {
                                required property int index
                                required property string modelData
                                text: modelData
                                checkable: true
                                checked: sidebar.channels.view === index
                                onTriggered: sidebar.channels.view = index
                            }
                        }
                        MenuSeparator { visible: sidebar.channels.favouriteNames.length > 0 }
                        Repeater {
                            model: sidebar.channels.favouriteNames
                            MenuItem {
                                required property int index
                                required property string modelData
                                text: modelData
                                checkable: true
                                checked: sidebar.channels.view === index + 3
                                onTriggered: sidebar.channels.view = index + 3
                            }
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
                FieldButton {
                    id: filterButton
                    readonly property bool active: sidebar.channels.hdOnly || sidebar.channels.access !== ChannelModel.AnyAccess
                    label: qsTr("Filter")
                    iconName: "filter"
                    dot: active
                    onClicked: filterPopup.open()

                    Popup {
                        id: filterPopup
                        y: filterButton.height + 4
                        x: filterButton.width - width
                        padding: 14
                        background: Rectangle {
                            radius: 12
                            color: Theme.raised
                            border.width: 1
                            border.color: Theme.line
                        }
                        contentItem: ColumnLayout {
                            spacing: 6
                            Switch {
                                text: qsTr("HD only")
                                checked: sidebar.channels.hdOnly
                                onToggled: sidebar.channels.hdOnly = checked
                            }
                            MenuSeparator { Layout.fillWidth: true }
                            RadioButton {
                                text: qsTr("Free and encrypted")
                                checked: sidebar.channels.access === ChannelModel.AnyAccess
                                onClicked: sidebar.channels.access = ChannelModel.AnyAccess
                            }
                            RadioButton {
                                text: qsTr("Free only")
                                checked: sidebar.channels.access === ChannelModel.FreeOnly
                                onClicked: sidebar.channels.access = ChannelModel.FreeOnly
                            }
                            RadioButton {
                                text: qsTr("Encrypted only")
                                checked: sidebar.channels.access === ChannelModel.ScrambledOnly
                                onClicked: sidebar.channels.access = ChannelModel.ScrambledOnly
                            }
                        }
                    }
                }
            }

            TextField {
                id: search
                Layout.fillWidth: true
                leftPadding: 34
                placeholderText: qsTr("Search channels")
                text: sidebar.channels.filter
                onTextChanged: sidebar.channels.filter = text
                Keys.onDownPressed: { channelList.forceActiveFocus(); channelList.currentIndex = 0 }
                Keys.onReturnPressed: if (channelList.count > 0) Tv.play(sidebar.channels.channelOfRow(0))
                Keys.onEscapePressed: text = ""
                background: Rectangle {
                    implicitHeight: 34
                    radius: 10
                    color: Theme.raised
                    border.width: search.activeFocus ? 1 : 0
                    border.color: Theme.accent
                }
                Icon {
                    anchors.left: parent.left
                    anchors.leftMargin: 11
                    anchors.verticalCenter: parent.verticalCenter
                    width: 15
                    height: 15
                    name: "search"
                    color: Theme.muted
                }
            }

            // Shown while editing.
            Rectangle {
                Layout.fillWidth: true
                visible: sidebar.editing
                radius: 10
                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.14)
                implicitHeight: editRow.implicitHeight + 16
                RowLayout {
                    id: editRow
                    anchors.fill: parent
                    anchors.margins: 8
                    anchors.leftMargin: 12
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
                        highlighted: true
                        onClicked: sidebar.channels.editing = false
                    }
                }
            }
        }

        ListView {
            id: channelList
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            clip: true
            spacing: 2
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
                readonly property bool playing: channelIndex === Tv.currentChannel
                width: ListView.view.width
                enabled: playable || sidebar.editing
                opacity: hidden ? 0.45 : 1
                padding: 8
                onClicked: if (!sidebar.editing) Tv.play(channelIndex)
                onDoubleClicked: if (sidebar.editing) Tv.play(channelIndex)
                background: Rectangle {
                    radius: 12
                    color: row.playing ? Theme.selected
                         : row.hovered || row.ListView.isCurrentItem && channelList.activeFocus ? Qt.rgba(Theme.selected.r, Theme.selected.g, Theme.selected.b, 0.55)
                         : "transparent"
                }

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
                        color: Theme.muted
                        Layout.preferredWidth: 16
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
                        color: Theme.muted
                        font.pixelSize: 12
                        font.features: { "tnum": 1 }
                        horizontalAlignment: Text.AlignRight
                        Layout.preferredWidth: 26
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
                        spacing: 2
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Label {
                                text: row.name
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Label {
                                visible: row.playing && Tv.recordingCurrent
                                text: "● " + qsTr("REC")
                                color: "#ff7a70"
                                font.pixelSize: 10
                                font.bold: true
                            }
                            Icon {
                                visible: row.scrambled
                                name: "lock"
                                color: Theme.muted
                                implicitWidth: 13
                                implicitHeight: 13
                            }
                            Label {
                                visible: row.hd
                                text: "HD"
                                color: Theme.muted
                                font.pixelSize: 9
                                font.bold: true
                            }
                            Label {
                                visible: row.favourite
                                text: "★"
                                color: Theme.muted
                                font.pixelSize: 11
                            }
                        }
                        // The programme on now, from the guide.
                        Label {
                            visible: row.nowTitle !== "" && !sidebar.editing
                            text: row.nowTitle
                            color: Theme.muted
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Rectangle {
                            visible: row.nowProgress >= 0 && !sidebar.editing
                            Layout.fillWidth: true
                            Layout.preferredHeight: 3
                            radius: 1.5
                            color: Theme.line
                            Rectangle {
                                width: parent.width * Math.max(0, row.nowProgress)
                                height: parent.height
                                radius: 1.5
                                color: row.playing ? Theme.accentText : Theme.muted
                            }
                        }
                    }
                    Button {
                        visible: sidebar.editing
                        text: row.hidden ? qsTr("Show") : qsTr("Hide")
                        font.pixelSize: 12
                        flat: true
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
                    color: Theme.muted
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

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.line
            visible: footer.visible
        }
        ColumnLayout {
            id: footer
            Layout.fillWidth: true
            Layout.margins: 16
            Layout.topMargin: 10
            Layout.bottomMargin: 12
            spacing: 6
            visible: Tv.guideUpdate.running || countLabel.visible

            // Guide update in progress.
            RowLayout {
                Layout.fillWidth: true
                visible: Tv.guideUpdate.running
                Label {
                    text: Tv.guideUpdate.status
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Button {
                    text: qsTr("Stop")
                    flat: true
                    font.pixelSize: 12
                    onClicked: Tv.guideUpdate.cancel()
                }
            }
            Rectangle {
                visible: Tv.guideUpdate.running
                Layout.fillWidth: true
                Layout.preferredHeight: 3
                radius: 1.5
                color: Theme.line
                Rectangle {
                    width: parent.width * Tv.guideUpdate.progress
                    height: parent.height
                    radius: 1.5
                    color: Theme.accentText
                }
            }
            Label {
                id: countLabel
                Layout.fillWidth: true
                visible: Tv.currentServer >= 0 && sidebar.channels.totalCount > 0
                font.pixelSize: 12
                color: Theme.muted
                elide: Text.ElideRight
                text: (sidebar.channels.source === "scan" ? qsTr("%n channel(s), from a search", "", sidebar.channels.totalCount)
                                                         : qsTr("%n channel(s), from the server's list", "", sidebar.channels.totalCount))
            }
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

    Dialog {
        id: orderDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Load the server's channel list")
        width: Math.min(parent.width - 40, Math.max(460, footer.implicitWidth))
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            // Empty while closed, else wrapping gives a binding loop.
            text: orderDialog.visible ? qsTr("Keep your channel order, or use the order of the server's list? You can change this in the settings.") : ""
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Keep my order")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTr("Use the server's order")
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: { orderDialog.close(); Tv.channelOrder = 2; Tv.importServerList() }
            }
            Button {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: { Tv.channelOrder = 1; Tv.importServerList() }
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
