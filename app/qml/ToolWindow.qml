// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QSatip

// A window of its own for settings, recordings and setup, so it can be moved,
// resized and closed like any other. Opens centred on the main window.
ApplicationWindow {
    id: window
    flags: Qt.Dialog
    color: Theme.ground
    property bool closeOnEscape: true

    signal aboutToOpen()

    function open() {
        aboutToOpen()
        if (!visible && transientParent) {
            x = transientParent.x + (transientParent.width - width) / 2
            y = transientParent.y + (transientParent.height - height) / 2
        }
        show()
        raise()
        requestActivate()
    }

    Shortcut {
        sequences: [StandardKey.Cancel, StandardKey.Close]
        enabled: window.closeOnEscape
        onActivated: window.close()
    }
}
