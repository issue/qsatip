// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QSatip

// Teletext over the picture: digits pick a page, up and down go through the
// pages that came in, left and right through subpages, the colour keys follow
// the page's links.
FocusScope {
    id: panel

    component BarButton: ToolButton {
        font.pixelSize: 18
        focusPolicy: Qt.NoFocus
        Layout.preferredHeight: 44
        Layout.minimumWidth: 44
    }
    visible: false

    property string typed: ""
    property bool mix: false

    function open() {
        visible = true
        forceActiveFocus()
    }
    function close() {
        visible = false
        typed = ""
    }
    function go(number) {
        if (number >= 0x100 && number <= 0x8ff)
            view.page = number
    }
    function link(index) {
        const links = Tv.teletext.links(view.page)
        if (links[index] > 0)
            go(links[index])
    }
    function subpage(direction) {
        const subs = Tv.teletext.subpages(view.page)
        if (subs.length < 2)
            return
        const current = view.subpage < 0 ? subs.length - 1 : subs.indexOf(view.subpage)
        view.subpage = subs[(current + direction + subs.length) % subs.length]
    }
    function digit(d) {
        typed += d
        // Pages start at 1, there is no magazine 9 or 0.
        if (typed.length === 1 && (d === 0 || d === 9)) {
            typed = ""
            return
        }
        if (typed.length === 3) {
            go(parseInt(typed, 16))
            typed = ""
        }
    }

    Keys.onPressed: (event) => {
        const k = event.key
        if (k >= Qt.Key_0 && k <= Qt.Key_9) digit(k - Qt.Key_0)
        else if (k === Qt.Key_Up || k === Qt.Key_PageUp) go(Tv.teletext.nextPage(view.page, 1))
        else if (k === Qt.Key_Down || k === Qt.Key_PageDown) go(Tv.teletext.nextPage(view.page, -1))
        else if (k === Qt.Key_Right) subpage(1)
        else if (k === Qt.Key_Left) subpage(-1)
        else if (k === Qt.Key_Red || k === Qt.Key_F1) link(0)
        else if (k === Qt.Key_Green || k === Qt.Key_F2) link(1)
        else if (k === Qt.Key_Yellow || k === Qt.Key_F3) link(2)
        else if (k === Qt.Key_Blue || k === Qt.Key_F4) link(3)
        else if (k === Qt.Key_Home) go(0x100)
        else if (k === Qt.Key_M) mix = !mix
        else if (k === Qt.Key_R) view.reveal = !view.reveal
        else if (k === Qt.Key_Escape || k === Qt.Key_Back || k === Qt.Key_T || k === Qt.Key_Backspace) close()
        else return
        event.accepted = true
    }

    Rectangle {
        anchors.fill: parent
        color: panel.mix ? "transparent" : "#c0000000"
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        TeletextView {
            id: view
            model: Tv.teletext
            mix: panel.mix
            numberText: panel.typed === "" ? "" : (panel.typed + "--").slice(0, 3)
            // 4:3 with 40 by 25 cells, as large as fits.
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: true
            Layout.preferredWidth: Math.min(parent.width, height * 4 / 3)
            Layout.maximumWidth: parent.width

            Label {
                anchors.centerIn: parent
                visible: !view.pageReceived
                color: "white"
                style: Text.Outline
                text: Tv.teletext.pageCount === 0 ? qsTr("Waiting for teletext…")
                                                  : qsTr("Page %1 has not come in yet").arg(view.page.toString(16))
            }
            MouseArea {
                anchors.fill: parent
                onClicked: panel.forceActiveFocus()
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 8
            Repeater {
                model: [["#d02020", qsTr("Red")], ["#20a020", qsTr("Green")], ["#c0a000", qsTr("Yellow")], ["#2040d0", qsTr("Blue")]]
                Button {
                    required property var modelData
                    required property int index
                    readonly property int target: { Tv.teletext.pageCount; view.page; return Tv.teletext.links(view.page)[index] }
                    text: target > 0 ? target.toString(16) : " "
                    enabled: target > 0
                    font.pixelSize: 16
                    Layout.preferredHeight: 44
                    Layout.minimumWidth: 72
                    focusPolicy: Qt.NoFocus
                    palette.button: modelData[0]
                    palette.buttonText: "white"
                    onClicked: panel.go(target)
                    ToolTip.visible: hovered
                    ToolTip.text: modelData[1] + " (F" + (index + 1) + ")"
                }
            }
            BarButton { text: "▲"; onClicked: panel.go(Tv.teletext.nextPage(view.page, 1)) }
            BarButton { text: "▼"; onClicked: panel.go(Tv.teletext.nextPage(view.page, -1)) }
            Label {
                color: "white"
                readonly property var subs: { Tv.teletext.pageCount; return Tv.teletext.subpages(view.page) }
                visible: subs.length > 1
                text: qsTr("%1 subpages").arg(subs.length)
            }
            BarButton { text: qsTr("Mix"); checkable: true; checked: panel.mix; onToggled: panel.mix = checked }
            BarButton {
                text: "✕  " + qsTr("Close")
                palette.button: "#505050"
                flat: false
                onClicked: panel.close()
            }
        }
    }
}
