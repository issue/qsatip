// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// The bar on the left: TV, guide, recordings and settings.
Rectangle {
    id: rail
    property bool guideOpen: false
    property bool recordingsOpen: false
    signal tvClicked()
    signal guideClicked()
    signal recordingsClicked()
    signal settingsClicked()

    implicitWidth: 64
    color: Theme.ground

    component RailButton: AbstractButton {
        id: button
        property string iconName
        property string tip
        property bool current: false
        property bool badge: false
        implicitWidth: 44
        implicitHeight: 44
        hoverEnabled: true
        Layout.alignment: Qt.AlignHCenter
        Accessible.name: tip
        background: Rectangle {
            radius: 12
            color: button.current ? Theme.selected : button.hovered ? Qt.rgba(Theme.selected.r, Theme.selected.g, Theme.selected.b, 0.6) : "transparent"
        }
        contentItem: Item {
            Icon {
                anchors.centerIn: parent
                width: 22
                height: 22
                name: button.iconName
                color: button.current ? Theme.accentText : Theme.muted
            }
            Rectangle {
                visible: button.badge
                x: parent.width - 15
                y: 7
                width: 9
                height: 9
                radius: 4.5
                color: "#ff5a4f"
                border.width: 2
                border.color: Theme.ground
            }
        }
        ToolTip.visible: hovered
        ToolTip.text: tip
    }

    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: Theme.line
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 16
        anchors.bottomMargin: 16
        spacing: 6

        Image {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 14
            Layout.preferredWidth: 36
            Layout.preferredHeight: 36
            source: "qrc:/icons/qsatip-256.png"
            sourceSize: Qt.size(72, 72)
            smooth: true
            mipmap: true
        }
        RailButton {
            iconName: "tv"
            tip: qsTr("TV")
            current: !rail.guideOpen && !rail.recordingsOpen
            onClicked: rail.tvClicked()
        }
        RailButton {
            iconName: "guide"
            tip: qsTr("Programme guide (G)")
            current: rail.guideOpen
            onClicked: rail.guideClicked()
        }
        RailButton {
            iconName: "record"
            tip: Tv.recorder.activeCount > 0 ? qsTr("Recordings (%1 running)").arg(Tv.recorder.activeCount) : qsTr("Recordings")
            badge: Tv.recorder.activeCount > 0
            current: rail.recordingsOpen
            onClicked: rail.recordingsClicked()
        }
        Item { Layout.fillHeight: true }
        RailButton {
            iconName: "settings"
            tip: qsTr("Settings")
            onClicked: rail.settingsClicked()
        }
    }
}
