// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Qt.labs.platform as Platform
import QSatip

// Keeps the app reachable while the window is hidden, so recordings go on.
Platform.SystemTrayIcon {
    id: tray

    signal showRequested()
    signal recordingsRequested()
    signal quitRequested()

    readonly property var pending: {
        const list = Tv.recorder.recordings.filter(r => r.state === "scheduled" || r.state === "recording")
        return list.sort((a, b) => a.startMs - b.startMs)
    }
    readonly property string summary: {
        if (Tv.recorder.activeCount > 0)
            return qsTr("Recording: %1").arg(pending.filter(r => r.state === "recording").map(r => r.title).join(", "))
        if (pending.length > 0)
            return qsTr("Next recording: %1, %2").arg(pending[0].title)
                       .arg(new Date(pending[0].startMs).toLocaleString(Qt.locale(), Locale.ShortFormat))
        return qsTr("No recordings planned")
    }

    icon.source: Qt.platform.os === "osx" ? "qrc:/icons/qsatip-tray.png" : "qrc:/icons/qsatip-64.png"
    // A template image on macOS: the menu bar colours it.
    icon.mask: Qt.platform.os === "osx"
    tooltip: Qt.application.displayName + "\n" + summary

    onActivated: (reason) => {
        if (reason === Platform.SystemTrayIcon.Trigger || reason === Platform.SystemTrayIcon.DoubleClick)
            tray.showRequested()
    }

    menu: Platform.Menu {
        Platform.MenuItem {
            text: qsTr("Show %1").arg(Qt.application.displayName)
            onTriggered: tray.showRequested()
        }
        Platform.MenuItem {
            text: tray.summary
            enabled: false
        }
        Platform.MenuItem {
            text: qsTr("Recordings…")
            onTriggered: tray.recordingsRequested()
        }
        Platform.MenuSeparator {}
        Platform.MenuItem {
            text: qsTr("Quit")
            onTriggered: tray.quitRequested()
        }
    }
}
