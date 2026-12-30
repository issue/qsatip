// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QSatip

ToolWindow {
    id: dialog
    title: qsTr("Settings")
    width: 820
    height: 640
    minimumWidth: 700
    minimumHeight: 440

    required property TvPlayer player
    signal serverDetailsRequested(int row)
    signal scanRequested()

    property var languages: player.languageChoices()
    property var audioDevices: []

    onAboutToOpen: audioDevices = player.audioDevices()

    function indexOfCode(list, code) {
        for (let i = 0; i < list.length; ++i)
            if (list[i].code === code) return i
        return -1
    }

    // A page that scrolls when its content is taller than the window.
    component Page: ScrollView {
        id: page
        default property alias content: column.data
        contentWidth: availableWidth
        ColumnLayout {
            width: page.availableWidth
            spacing: 16
            Label {
                text: dialog.sections[page.StackLayout.index] ?? ""
                font.pixelSize: 21
                font.weight: Font.DemiBold
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.rightMargin: 12
                Layout.bottomMargin: 4
                implicitHeight: column.implicitHeight + 40
                radius: 14
                color: Theme.surface
                border.width: 1
                border.color: Theme.line
                ColumnLayout {
                    id: column
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10
                }
            }
        }
    }
    // A heading inside a page, with a line above when it is not the first.
    component Section: Label {
        readonly property bool first: parent && parent.children[0] === this
        Layout.fillWidth: true
        font.pixelSize: 11
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 0.6
        color: Theme.muted
        topPadding: first ? 0 : 18
        bottomPadding: 2
        Rectangle {
            visible: !parent.first
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    component Note: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: 12
        color: Theme.muted
    }

    readonly property var sections: [qsTr("General"), qsTr("Playback"), qsTr("Servers"), qsTr("Search for channels"),
                                      qsTr("Recording"), qsTr("Logos"), qsTr("Logging"), qsTr("About")]
    readonly property var sectionIcons: ["settings", "play", "server", "search", "record", "image", "list", "info"]

    // Parts of the app from elsewhere; files name texts in the licenses folder.
    readonly property var qtVersion: Tv.versions().qt
    readonly property var licensedParts: [
        { section: "QSatIP", name: "QSatIP and libsatip", version: Tv.versions().app, license: "GPL-3.0-or-later",
          source: "https://github.com/issue/qsatip", files: ["GPL-3.0"] },
        { section: qsTr("Qt"), name: "Qt", version: qtVersion, license: "LGPL-3.0-only",
          source: "https://download.qt.io/archive/qt/",
          note: qsTr("Qt's libraries are separate files in the app and can be replaced with a changed build of the same version."),
          files: ["LGPL-3.0", "GPL-3.0"] },
    ].concat([
        ["BLAKE2", "blake2"], ["Double Conversion", "doubleconversion"], ["Easing Equations", "easing"],
        ["forkfd", "forkfd"], ["MD4", "md4"], ["MD5", "md5"], ["PCRE2", "pcre2"], ["PCRE2 sljit", "pcre2-sljit"],
        ["Core Foundation event dispatcher", "qeventdispatcher-cf"], ["SHA-384, SHA-512 (RFC 6234)", "rfc6234"],
        ["SHA-1", "sha1"], ["SHA-3 endian", "sha3-endian"], ["SHA-3 Keccak", "sha3-keccak"], ["SipHash", "siphash"],
        ["Apache Tika MIME types", "tika-mimetypes"], ["TinyCBOR", "tinycbor"], ["tl::expected", "tlexpected"],
        ["Unicode Character Database", "unicode-character-database"], ["Unicode CLDR", "unicode-cldr"],
        ["zlib", "zlib"], ["libpsl", "libpsl"], ["Public Suffix List", "psl-data"], ["SQLite", "sqlite"],
        ["Adobe Glyph List For New Fonts", "aglfn"], ["Cocoa platform plugin", "cocoa-platform-plugin"],
        ["D3D12 Memory Allocator", "d3d12memoryallocator"], ["DejaVu Fonts", "dejayvu"],
        ["Emoji Segmenter", "emoji-segmenter"], ["FreeType", "freetype"], ["FreeType BDF support", "freetype-bdf"],
        ["FreeType PCF support", "freetype-pcf"], ["FreeType zlib", "freetype-zlib"],
        ["FreeType anti-aliasing rasterizer", "grayraster"], ["HarfBuzz", "harfbuzz-ng"],
        ["sRGB colour profile", "icc-srgb-color-profile"], ["libjpeg-turbo", "libjpeg"], ["libpng", "libpng"],
        ["MD4C", "md4c"], ["OpenGL ES 2 headers", "opengl-es2-headers"], ["OpenGL headers", "opengl-headers"],
        ["Pixman", "pixman"], ["D3D12 mipmap generator", "rhi-miniengine-d3d12-mipmap"],
        ["Smooth scaling algorithm", "smooth-scaling-algorithm"], ["Vulkan API Registry", "vulkan-xml-spec"],
        ["Vulkan Memory Allocator", "vulkanmemoryallocator"], ["WebGradients", "webgradients"],
        ["Wintab API", "wintab"], ["XCB-XInput", "xcb-xinput"], ["X Server helper", "xserverhelper"],
        ["JavaScriptCore Macro Assembler", "masm"], ["Yoga", "yoga"],
        ["Shadow values from Angular Material", "shadow-angular-material"],
    ].map(p => ({ section: qsTr("Qt"), name: p[0], version: qsTr("in Qt"), license: qsTr("see text"), source: "",
                  files: ["qt-" + p[1]] }))).concat([
        { section: qsTr("Playback"), name: "FFmpeg", version: player.ffmpegVersion(), license: "LGPL-2.1-or-later",
          source: "https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz",
          note: qsTr("Built without its GPL parts, by packaging/build-ffmpeg.sh."), files: ["ffmpeg", "LGPL-2.1"] },
        { section: qsTr("Playback"), name: "miniaudio", version: "0.11.26", license: "Unlicense or MIT-0",
          source: "https://github.com/mackron/miniaudio", files: ["miniaudio"] },
        { section: qsTr("Data"), name: "dtv-scan-tables", version: qsTr("snapshot of 2026-06-28"),
          license: "GPL-2.0 and LGPL-2.1", source: "https://git.linuxtv.org/dtv-scan-tables.git",
          note: qsTr("Tuning data for the channel search."), files: ["GPL-2.0", "LGPL-2.1"] },
    ]).concat(Updater.available && Qt.platform.os === "windows" ? [
        { section: qsTr("Updates"), name: "sigupdate", version: "0.1.1", license: "MIT",
          source: "https://github.com/issue/sigupdate", files: ["sigupdate"] },
    ] : []).concat(Qt.platform.os === "windows" ? [
        { section: qsTr("Playback"), name: "WebView2 SDK", version: "1.0.4443.33", license: "BSD-3-Clause",
          source: "https://www.nuget.org/packages/Microsoft.Web.WebView2", files: ["webview2"] },
    ] : []).concat(Qt.platform.os === "osx" || Qt.platform.os === "windows" ? [
        { section: qsTr("Playback"), name: "dash.js", version: "5.3.0", license: "BSD-3-Clause",
          source: "https://github.com/Dash-Industry-Forum/dash.js", files: ["dashjs", "Apache-2.0"] },
    ] : []).concat(Updater.available && Qt.platform.os === "osx" ? [
        { section: qsTr("Updates"), name: "Sparkle", version: "2.11.1", license: "MIT",
          source: "https://github.com/sparkle-project/Sparkle", files: ["sparkle"] },
    ] : [])

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Section list on the left.
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 200
            color: Theme.surface
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }

            ListView {
                id: tabs
                anchors.fill: parent
                anchors.margins: 12
                anchors.topMargin: 16
                model: dialog.sections
                currentIndex: 0
                spacing: 2
                focus: true
                delegate: ItemDelegate {
                    id: tab
                    required property int index
                    required property string modelData
                    readonly property bool current: ListView.isCurrentItem
                    width: ListView.view.width
                    height: 38
                    leftPadding: 12
                    onClicked: tabs.currentIndex = index
                    background: Rectangle {
                        radius: 9
                        color: tab.current ? Theme.selected : tab.hovered ? Qt.rgba(Theme.selected.r, Theme.selected.g, Theme.selected.b, 0.5) : "transparent"
                    }
                    contentItem: Row {
                        spacing: 11
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18
                            height: 18
                            name: dialog.sectionIcons[tab.index]
                            color: tab.current ? Theme.accentText : Theme.muted
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: tab.modelData
                            font.pixelSize: 13
                            font.weight: tab.current ? Font.DemiBold : Font.Normal
                            color: tab.current ? palette.windowText : Theme.muted
                        }
                    }
                }
                Keys.onUpPressed: decrementCurrentIndex()
                Keys.onDownPressed: incrementCurrentIndex()
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 28
            Layout.topMargin: 22
            Layout.bottomMargin: 12
            currentIndex: tabs.currentIndex

            // General.
            Page {
                Section { text: qsTr("Appearance") }
                RowLayout {
                    Label { text: qsTr("Theme") }
                    ComboBox {
                        implicitContentWidthPolicy: ComboBox.WidestText
                        model: [qsTr("Like the system"), qsTr("Light"), qsTr("Dark")]
                        currentIndex: Theme.mode
                        onActivated: (index) => Theme.mode = index
                    }
                }
                RowLayout {
                    Label { text: qsTr("Language") }
                    ComboBox {
                        implicitContentWidthPolicy: ComboBox.WidestText
                        id: languageBox
                        // Language names stay in their own language.
                        readonly property var codes: ["", "en", "de"]
                        property string startLanguage
                        Component.onCompleted: startLanguage = uiSettings.language
                        model: [qsTr("Like the system"), "English", "Deutsch"]
                        currentIndex: Math.max(0, codes.indexOf(uiSettings.language))
                        onActivated: (index) => uiSettings.language = codes[index]
                    }
                    Label {
                        visible: uiSettings.language !== languageBox.startLanguage
                        text: qsTr("Takes effect at the next start.")
                        opacity: 0.6
                    }
                }
                RowLayout {
                    Label { text: qsTr("Accent colour") }
                    Repeater {
                        model: Theme.accents
                        Rectangle {
                            required property color modelData
                            width: 26
                            height: 26
                            radius: 13
                            color: modelData
                            border.width: Qt.colorEqual(Theme.accent, modelData) ? 3 : 0
                            border.color: palette.windowText
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Theme.accent = parent.modelData
                            }
                        }
                    }
                }
                Section { text: qsTr("Tray") }
                Switch {
                    text: qsTr("Keep running in the tray when the window is closed")
                    checked: uiSettings.tray
                    onToggled: uiSettings.tray = checked
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    opacity: 0.7
                    text: qsTr("Planned recordings then go on without the window. To record after logging in, start the app with --hidden.")
                }
                Section { text: qsTr("About") }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    linkColor: palette.highlight
                    text: qsTr("%1 %2 · GPL-3.0-or-later · %3")
                        .arg(Qt.application.displayName).arg(Qt.application.version)
                        .arg("<a href=\"https://github.com/issue/qsatip\">github.com/issue/qsatip</a>")
                    onLinkActivated: (link) => Qt.openUrlExternally(link)
                }
                Label { text: "© 2026 Baris Altuncay" }
                Item { Layout.fillHeight: true }
            }

            // Playback.
            Page {
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 10
                    Label { text: qsTr("Audio language") }
                    ComboBox {
                        Layout.fillWidth: true
                        model: [qsTr("System language")].concat(dialog.languages.map(l => l.name))
                        currentIndex: dialog.player.audioLanguage === "" ? 0
                                      : dialog.indexOfCode(dialog.languages, dialog.player.audioLanguage) + 1
                        onActivated: (index) => dialog.player.audioLanguage = index === 0 ? "" : dialog.languages[index - 1].code
                    }
                    Label { text: qsTr("Subtitles") }
                    ComboBox {
                        Layout.fillWidth: true
                        model: [qsTr("Only when the broadcast asks")].concat(dialog.languages.map(l => l.name))
                        currentIndex: dialog.player.subtitleLanguage === "" ? 0
                                      : dialog.indexOfCode(dialog.languages, dialog.player.subtitleLanguage) + 1
                        onActivated: (index) => dialog.player.subtitleLanguage = index === 0 ? "" : dialog.languages[index - 1].code
                    }
                    Label { text: qsTr("Audio output") }
                    ComboBox {
                        Layout.fillWidth: true
                        model: dialog.audioDevices.map(d => d.name === "auto" ? qsTr("System default") : d.description || d.name)
                        currentIndex: Math.max(0, dialog.audioDevices.findIndex(d => d.name === dialog.player.audioDevice))
                        onActivated: (index) => dialog.player.audioDevice = dialog.audioDevices[index].name
                    }
                    Label { text: qsTr("Deinterlacing") }
                    ComboBox {
                        Layout.fillWidth: true
                        readonly property var values: ["auto", "yes", "no"]
                        model: [qsTr("Automatic"), qsTr("On"), qsTr("Off")]
                        currentIndex: values.indexOf(dialog.player.deinterlace)
                        onActivated: (index) => dialog.player.deinterlace = values[index]
                    }
                    Label { text: qsTr("Hardware decoding") }
                    Switch {
                        checked: dialog.player.hardwareDecoding
                        onToggled: dialog.player.hardwareDecoding = checked
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // Servers.
            Page {
                Section { text: qsTr("Receiving") }
                ComboBox {
                    Layout.fillWidth: true
                    model: [qsTr("RTP over UDP (the default)"), qsTr("RTP over the RTSP connection (TCP)"), qsTr("HTTP")]
                    currentIndex: Tv.transport
                    onActivated: (index) => Tv.transport = index
                }
                Note {
                    text: qsTr("TCP and HTTP get through firewalls and VPNs that drop UDP, and lose nothing on a "
                               + "busy network, but react later to a weak signal. Applies from the next channel.")
                }
                Section { text: qsTr("Servers") }
                ListView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 150)
                    clip: true
                    model: Tv.servers
                    delegate: ItemDelegate {
                        required property int index
                        required property string name
                        required property string host
                        required property string tuners
                        required property bool manual
                        width: ListView.view.width
                        text: name + "  ·  " + host + (manual ? "  ·  " + qsTr("added by hand") : "")
                              + (tuners ? "\n" + tuners : "")
                        onClicked: dialog.serverDetailsRequested(index)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: addressField
                        Layout.fillWidth: true
                        placeholderText: qsTr("Add a server: IP address, host:port or the URL of desc.xml")
                        selectByMouse: true
                        onAccepted: addButton.clicked()
                    }
                    Button {
                        id: addButton
                        text: qsTr("Add")
                        enabled: addressField.text.trim() !== ""
                        onClicked: { Tv.addServer(addressField.text.trim()); addressField.text = "" }
                    }
                }
                Section { text: qsTr("Several servers") }
                Switch {
                    text: qsTr("When a server has no free tuner, use another one")
                    checked: Tv.useOtherServers
                    onToggled: Tv.useOtherServers = checked
                }
                Note {
                    text: qsTr("Only servers whose tuners can receive the channel's system are tried. For satellite, "
                               + "the inputs (src) of the servers must lead to the same satellites.")
                }
                GridLayout {
                    id: pinGrid
                    visible: Tv.currentServer >= 0
                    columns: 2
                    Layout.fillWidth: true
                    readonly property var pin: { Tv.currentServer; Tv.useOtherServers; return Tv.serverPin(Tv.currentServer) }
                    readonly property int frontends: { Tv.currentServer; return Tv.serverFrontends(Tv.currentServer) }
                    Label { text: qsTr("Tuner of this server") }
                    ComboBox {
                        Layout.fillWidth: true
                        model: {
                            let list = [qsTr("Any free one")]
                            for (let i = 1; i <= pinGrid.frontends; ++i)
                                list.push(qsTr("Always tuner %1").arg(i))
                            return list
                        }
                        currentIndex: pinGrid.pin.frontend || 0
                        onActivated: (index) => Tv.setServerPin(Tv.currentServer, index, pinGrid.pin.only)
                    }
                    CheckBox {
                        Layout.columnSpan: 2
                        text: qsTr("Keep this server's channels on this server")
                        checked: pinGrid.pin.only || false
                        enabled: Tv.useOtherServers
                        onToggled: Tv.setServerPin(Tv.currentServer, pinGrid.pin.frontend || 0, checked)
                    }
                }
                Section { text: qsTr("Added by hand"); visible: Tv.manualServers.length > 0 }
                Repeater {
                    model: Tv.manualServers
                    RowLayout {
                        required property string modelData
                        Layout.fillWidth: true
                        Label { text: modelData; Layout.fillWidth: true; elide: Text.ElideMiddle }
                        Button { text: qsTr("Remove"); onClicked: Tv.removeManualServer(modelData) }
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // Channel search and what it uses.
            Page {
                Note { text: qsTr("Finds what the server's antenna or cable receives. TV stops during the search.") }
                Button {
                    text: qsTr("Search for channels…")
                    highlighted: true
                    enabled: Tv.currentServer >= 0
                    onClicked: dialog.scanRequested()
                }
                Section { text: qsTr("Order after loading the server's list"); visible: Tv.channelOrder !== 0 }
                ComboBox {
                    visible: Tv.channelOrder !== 0
                    implicitContentWidthPolicy: ComboBox.WidestText
                    model: [qsTr("My order"), qsTr("The server's order")]
                    currentIndex: Math.max(0, Tv.channelOrder - 1)
                    onActivated: (index) => Tv.channelOrder = index + 1
                }
                Section { text: qsTr("Antenna"); visible: Tv.scan.systems.includes("dvbs") }
                AntennaSetup {
                    visible: Tv.scan.systems.includes("dvbs")
                    Layout.fillWidth: true
                }
                Section { text: qsTr("Tuning data") }
                Note {
                    textFormat: Text.StyledText
                    onLinkActivated: (link) => Qt.openUrlExternally(link)
                    text: qsTr("Known transponders and transmitters from <a href=\"https://git.linuxtv.org/dtv-scan-tables.git\">dtv-scan-tables</a> "
                               + "(GPL-2.0 and LGPL-2.1). The search follows the network from there, so old data is usually fine.")
                }
                RowLayout {
                    Label { text: Tv.scan.tablesInfo; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
                    Button {
                        visible: Tv.scan.canUpdateTables
                        text: qsTr("Update")
                        enabled: !Tv.scan.updatingTables
                        onClicked: Tv.scan.updateTables()
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // Recording.
            Page {
                Section { text: qsTr("Timeshift") }
                RowLayout {
                    Label { text: qsTr("Keep the last") }
                    SpinBox {
                        from: 0; to: 240; stepSize: 15
                        value: dialog.player ? dialog.player.timeshiftMinutes : 0
                        onValueModified: dialog.player.timeshiftMinutes = value
                    }
                    Label { text: qsTr("minutes of live TV on disk") }
                }
                Note {
                    text: qsTr("Pause and rewind live TV with Space, ← and →; End goes back to live. An hour of an HD channel "
                               + "takes about 5 GB in the cache folder, at most half of the free space. 0 keeps a short buffer in memory. "
                               + "Applies from the next channel.")
                }
                Section { text: qsTr("Folder") }
                RowLayout {
                    TextField {
                        id: folderField
                        text: Tv.recorder.folder
                        selectByMouse: true
                        Layout.fillWidth: true
                        onEditingFinished: Tv.recorder.folder = text
                    }
                    Button { text: qsTr("Choose…"); onClicked: folderDialog.open() }
                }
                FolderDialog {
                    id: folderDialog
                    currentFolder: "file://" + Tv.recorder.folder
                    onAccepted: Tv.recorder.folder = decodeURIComponent(selectedFolder.toString().replace(/^file:\/\//, ""))
                }
                Section { text: qsTr("Extra time") }
                GridLayout {
                    columns: 3
                    Label { text: qsTr("Start earlier by") }
                    SpinBox { from: 0; to: 60; value: Tv.recorder.padBefore; onValueModified: Tv.recorder.padBefore = value }
                    Label { text: qsTr("min") }
                    Label { text: qsTr("End later by") }
                    SpinBox { from: 0; to: 120; value: Tv.recorder.padAfter; onValueModified: Tv.recorder.padAfter = value }
                    Label { text: qsTr("min") }
                }
                Note {
                    text: qsTr("Programmes rarely run exactly on time. A recording keeps every stream of the channel, "
                               + "with the programme details in a .json file next to it. Recordings only run while the app is open.")
                }
                Item { Layout.fillHeight: true }
            }

            // Logos.
            Page {
                Switch {
                    text: qsTr("Load logos from the tv-logos collection")
                    checked: Tv.logos.enabled
                    onToggled: Tv.logos.enabled = checked
                }
                Note {
                    textFormat: Text.StyledText
                    onLinkActivated: (link) => Qt.openUrlExternally(link)
                    text: qsTr("Logos come from the <a href=\"https://github.com/tv-logo/tv-logos\">tv-logos</a> collection, "
                               + "free for personal use, and are saved on this computer. They are trademarks of their "
                               + "channels. Right-click a channel to choose another logo.")
                }
                RowLayout {
                    visible: Tv.logos.enabled
                    Label {
                        Layout.fillWidth: true
                        font.pixelSize: 12
                        text: Tv.logos.status !== "" ? Tv.logos.status
                            : Tv.logos.ready ? qsTr("%1 logos in the list").arg(Tv.logos.logoCount) : ""
                    }
                    Button { text: qsTr("Reload"); onClicked: Tv.logos.clearCache() }
                }
                RowLayout {
                    visible: Tv.logos.enabled && Tv.logos.ready
                    Label { text: qsTr("Logos of") }
                    ComboBox {
                        id: logoCountryBox
                        implicitContentWidthPolicy: ComboBox.WidestText
                        textRole: "name"
                        valueRole: "code"
                        model: {
                            if (!Tv.logos.ready)
                                return []
                            const auto = Tv.logos.automaticCountry
                            const name = Tv.logos.countries().find(c => c.code === auto)?.name ?? auto
                            return [{ code: "", name: auto !== "" ? qsTr("Automatic (%1)").arg(name) : qsTr("Automatic") }]
                                .concat(Tv.logos.countries())
                        }
                        currentIndex: Math.max(0, indexOfValue(Tv.logos.country))
                        onActivated: Tv.logos.country = currentValue
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // Logging.
            Page {
                Switch {
                    text: qsTr("Detailed log of the protocol and the app")
                    checked: logSettings.debug
                    onToggled: { logSettings.debug = checked; Tv.setDetailedLog(checked) }
                }
                Switch {
                    text: qsTr("Write the log to a file")
                    checked: logSettings.file
                    onToggled: { logSettings.file = checked; Tv.setLogFile(checked) }
                }
                Note { text: qsTr("Turn on the detailed log only when asked for it. The file is written anew at each start:") }
                RowLayout {
                    Label {
                        text: Tv.logFilePath()
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                    Button {
                        text: qsTr("Open folder")
                        onClicked: Qt.openUrlExternally("file://" + Tv.logFilePath().replace(/\/[^\/]*$/, ""))
                    }
                }
                Item { Layout.fillHeight: true }
            }

            // About.
            Page {
                Label {
                    text: "QSatIP " + Tv.versions().app
                    font.pixelSize: 20
                    font.bold: true
                }
                Note {
                    text: qsTr("A SAT>IP client. Copyright 2026 Baris Altuncay. Free software under the GNU General Public License, version 3 or later.")
                }
                Label {
                    text: "<a href=\"https://github.com/issue/qsatip\">github.com/issue/qsatip</a>"
                    onLinkActivated: link => Qt.openUrlExternally(link)
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
                Section { text: qsTr("New versions") }
                Switch {
                    text: qsTr("Tell me about new versions")
                    checked: UpdateCheck.choice === UpdateCheck.Yes
                    onToggled: UpdateCheck.choice = checked ? UpdateCheck.Yes : UpdateCheck.No
                }
                Note { text: qsTr("Asks GitHub once a day.") }
                RowLayout {
                    spacing: 12
                    Button {
                        text: qsTr("Check now")
                        enabled: !UpdateCheck.checking
                        onClicked: { Updater.clearStatus(); UpdateCheck.check() }
                    }
                    Button {
                        visible: UpdateCheck.newVersion !== ""
                        enabled: !Updater.waiting && !Updater.busy
                        text: Updater.available ? qsTr("Install update") : qsTr("Open download page")
                        onClicked: Updater.available ? Updater.install() : Qt.openUrlExternally(UpdateCheck.page)
                    }
                    Label { text: Updater.status || UpdateCheck.status; Layout.fillWidth: true; wrapMode: Text.Wrap }
                }
                Section { text: qsTr("Licences") }
                Note { text: qsTr("QSatIP is built with these parts from others. Click one for its licence.") }
                Repeater {
                    model: dialog.licensedParts
                    ColumnLayout {
                        id: entry
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0
                        Section {
                            visible: entry.index === 0 || dialog.licensedParts[entry.index - 1].section !== entry.modelData.section
                            text: entry.modelData.section
                            opacity: 0.7
                        }
                        ItemDelegate {
                            Layout.fillWidth: true
                            onClicked: licenseWindow.show(entry.modelData)
                            contentItem: ColumnLayout {
                                spacing: 2
                                Label {
                                    text: entry.modelData.name + (entry.modelData.version ? "  ·  " + entry.modelData.version : "")
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                    opacity: 0.7
                                    text: entry.modelData.license + (entry.modelData.note ? " — " + entry.modelData.note : "")
                                          + (entry.modelData.source ? "\n" + entry.modelData.source : "")
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    LicenseWindow {
        id: licenseWindow
        transientParent: dialog
    }

    QtObject {
        id: logSettings
        property bool debug: false
        property bool file: false
    }
    Settings {
        id: uiSettings
        category: "ui"
        property string language
        property bool tray: false
    }

    Settings {
        category: "log"
        property alias debug: logSettings.debug
        property alias file: logSettings.file
    }
}
