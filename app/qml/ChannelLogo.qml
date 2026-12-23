// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls

// A channel's logo, or its initials when there is none. Logos of the
// collection are made for a dark background, so they always get one.
Rectangle {
    id: tile
    property string logo
    property string name
    property string initials
    property bool round: false

    implicitWidth: 44
    implicitHeight: 32
    radius: round ? height / 2 : 6
    color: logo !== "" && image.status === Image.Ready ? "#202020"
         : Qt.hsla((name.charCodeAt(0) * 37 % 360) / 360, 0.45, 0.45, 1)

    Image {
        id: image
        anchors.fill: parent
        anchors.margins: 3
        source: tile.logo
        visible: status === Image.Ready
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        smooth: true
        mipmap: true
        sourceSize.height: 128
    }
    Label {
        anchors.centerIn: parent
        visible: !image.visible
        text: tile.initials
        color: "white"
        font.bold: true
        font.pixelSize: Math.round(tile.height * 0.38)
    }
}
