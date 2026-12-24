// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Running, planned and finished recordings.
ToolWindow {
    id: dialog
    title: qsTr("Recordings")
    width: 680
    height: 540
    minimumWidth: 480
    minimumHeight: 320

    property var editing: null

    function play(file) {
        Tv.playFile(file)
        close()
        if (transientParent) {
            transientParent.raise()
            transientParent.requestActivate()
        }
    }

    function sizeText(bytes) {
        if (bytes >= 1e9) return qsTr("%1 GB").arg((bytes / 1e9).toFixed(1))
        return qsTr("%1 MB").arg(Math.round(bytes / 1e6))
    }
    function timeText(r) {
        const s = new Date(r.startMs), e = new Date(r.endMs)
        return s.toLocaleDateString(Qt.locale(), Locale.ShortFormat) + " "
               + s.toLocaleTimeString(Qt.locale(), Locale.ShortFormat) + "–" + e.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }
    function stateText(r) {
        switch (r.state) {
        case "recording": return r.waiting ? qsTr("Waiting for a tuner") : qsTr("Recording, %1").arg(sizeText(r.bytes))
        case "scheduled": return qsTr("Planned")
        case "done": return sizeText(r.bytes) + (r.error ? "  ·  " + r.error : "")
        case "missed": return qsTr("Missed") + (r.error ? ": " + r.error : "")
        default: return qsTr("Failed") + (r.error ? ": " + r.error : "")
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 22
        spacing: 6

        Label {
            text: qsTr("Recordings")
            font.pixelSize: 21
            font.weight: Font.DemiBold
        }
        Label {
            text: qsTr("Recordings only run while the app is open.")
            font.pixelSize: 12
            color: Theme.muted
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Layout.bottomMargin: 10
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 8
            model: Tv.recorder.recordings
            ScrollBar.vertical: ScrollBar {}

            delegate: ItemDelegate {
                id: item
                required property var modelData
                readonly property bool live: modelData.state === "recording" && !modelData.waiting
                width: ListView.view.width
                padding: 14
                leftPadding: 16
                onDoubleClicked: if (modelData.state === "done") dialog.play(modelData.file)
                background: Rectangle {
                    radius: 12
                    color: item.hovered ? Theme.selected : Theme.surface
                    border.width: 1
                    border.color: item.live ? "#66ff5a4f" : Theme.line
                }

                contentItem: RowLayout {
                    spacing: 14
                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        radius: 10
                        color: item.live ? "#33ff5a4f" : Theme.raised
                        Icon {
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            name: item.modelData.state === "done" ? "play" : item.modelData.state === "scheduled" ? "guide" : "record"
                            color: item.live ? "#ff7a70" : Theme.muted
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: item.modelData.title
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: item.modelData.channel + " · " + dialog.timeText(item.modelData)
                            font.pixelSize: 12
                            color: Theme.muted
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: dialog.stateText(item.modelData)
                            font.pixelSize: 12
                            font.weight: item.live ? Font.DemiBold : Font.Normal
                            color: item.modelData.state === "failed" || item.modelData.waiting ? "#ff7a70"
                                 : item.live ? "#ff7a70" : Theme.muted
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    Button {
                        visible: item.modelData.state === "done"
                        highlighted: true
                        text: qsTr("Play")
                        onClicked: dialog.play(item.modelData.file)
                    }
                    Button {
                        visible: item.modelData.state === "recording" && item.modelData.waiting
                        text: qsTr("Retry")
                        onClicked: Tv.recorder.retry(item.modelData.id)
                    }
                    Button {
                        visible: item.modelData.state === "recording"
                        text: qsTr("Stop")
                        onClicked: Tv.recorder.stop(item.modelData.id)
                    }
                    IconButton {
                        visible: item.modelData.state !== "recording"
                        iconName: "more"
                        iconColor: Theme.muted
                        onClicked: menu.popup()
                        Menu {
                            id: menu
                            MenuItem {
                                text: qsTr("Rename…")
                                enabled: item.modelData.state !== "scheduled"
                                onTriggered: { dialog.editing = item.modelData; nameField.text = item.modelData.title; renameDialog.open() }
                            }
                            MenuItem {
                                text: item.modelData.state === "scheduled" ? qsTr("Cancel") : qsTr("Remove from list")
                                onTriggered: Tv.recorder.remove(item.modelData.id, false)
                            }
                            MenuItem {
                                visible: item.modelData.file !== ""
                                height: visible ? implicitHeight : 0
                                text: qsTr("Delete the file")
                                onTriggered: { dialog.editing = item.modelData; deleteDialog.open() }
                            }
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: list.count === 0
                text: qsTr("No recordings yet. Press R while watching, or plan one from the guide.")
                color: Theme.muted
                wrapMode: Text.Wrap
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    Dialog {
        id: renameDialog
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, dialog.width - 40)
        title: qsTr("Rename recording")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: if (!Tv.recorder.rename(dialog.editing.id, nameField.text)) renameFailed.open()
        TextField {
            id: nameField
            width: parent.width
            selectByMouse: true
            onAccepted: renameDialog.accept()
        }
    }
    Dialog {
        id: renameFailed
        modal: true
        anchors.centerIn: parent
        title: qsTr("Could not rename the file")
        standardButtons: Dialog.Ok
        Label { text: qsTr("A file with that name may exist already.") }
    }
    Dialog {
        id: deleteDialog
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, dialog.width - 40)
        title: qsTr("Delete recording")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: Tv.recorder.remove(dialog.editing.id, true)
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: dialog.editing ? qsTr("Delete “%1” from the disk?").arg(dialog.editing.title) : ""
        }
    }
}
