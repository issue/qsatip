// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Shapes

// A small line icon on a 24×24 grid, drawn in the given colour.
Item {
    id: icon
    property string name
    property color color: "black"
    implicitWidth: 20
    implicitHeight: 20

    readonly property var shapes: ({
        // Three sliders.
        "settings": { stroke: "M4 6H20 M4 12H20 M4 18H20", fill: "M7 6m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0-5 0"
                      + " M16 12m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0-5 0"
                      + " M10 18m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0-5 0" },
        // A dot in a ring.
        "record": { stroke: "M12 12m-8.5 0a8.5 8.5 0 1 0 17 0a8.5 8.5 0 1 0-17 0",
                    fill: "M12 12m-4.5 0a4.5 4.5 0 1 0 9 0a4.5 4.5 0 1 0-9 0" },
        "more": { stroke: "", fill: "M12 5m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0 M12 12m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0"
                  + " M12 19m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0" },
        "play": { stroke: "", fill: "M8 5L19 12L8 19Z" },
        "pause": { stroke: "", fill: "M7 5H10.5V19H7Z M13.5 5H17V19H13.5Z" },
        "stop": { stroke: "", fill: "M6.5 6.5H17.5V17.5H6.5Z" },
        // A speaker, with waves or crossed out.
        "volume": { stroke: "M15.5 9a4 4 0 0 1 0 6 M18 6.5a7.5 7.5 0 0 1 0 11", fill: "M4 9.5H7.5L12 5.5V18.5L7.5 14.5H4Z" },
        "mute": { stroke: "M15.5 9.5L20.5 14.5 M20.5 9.5L15.5 14.5", fill: "M4 9.5H7.5L12 5.5V18.5L7.5 14.5H4Z" },
        // A note.
        "audio": { stroke: "M9.5 17.5V5.5L19 3.5V15.5", fill: "M7 17.5m-2.5 0a2.5 2.5 0 1 0 5.0 0a2.5 2.5 0 1 0-5.0 0 M16.5 15.5m-2.5 0a2.5 2.5 0 1 0 5.0 0a2.5 2.5 0 1 0-5.0 0" },
        // A screen with two lines of text.
        "subtitles": { stroke: "M3.5 5.5H20.5V18.5H3.5Z M7 12.5H11 M13 12.5H17 M7 15.5H14", fill: "" },
        // A frame with corner marks.
        "picture": { stroke: "M3.5 6.5H20.5V17.5H3.5Z M7 9.5V12 M7 9.5H9.5 M17 14.5V12 M17 14.5H14.5", fill: "" },
        // A grid of programmes.
        "guide": { stroke: "M3.5 5.5H20.5V18.5H3.5Z M3.5 10H20.5 M3.5 14.5H20.5 M10 5.5V10 M14 10V14.5 M8 14.5V18.5", fill: "" },
        // A dish on a stand.
        "dish": { stroke: "M5 6.5a8 8 0 0 0 11.5 11.5Z M10.75 12.25L15 8 M9 16L6.5 20.5H13", fill: "M15.8 7.2m-1.7 0a1.7 1.7 0 1 0 3.4 0a1.7 1.7 0 1 0-3.4 0" },
        // A frame with a hill and a sun.
        "image": { stroke: "M3.5 5.5H20.5V18.5H3.5Z M3.5 16L9 11L14 15.5L16.5 13.5L20.5 17", fill: "M16 9m-1.6 0a1.6 1.6 0 1 0 3.2 0a1.6 1.6 0 1 0-3.2 0" },
        "info": { stroke: "M12 12m-8.5 0a8.5 8.5 0 1 0 17.0 0a8.5 8.5 0 1 0-17.0 0 M12 11V16.5", fill: "M12 7.8m-1.2 0a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0-2.4 0" },
        // A page with lines.
        "teletext": { stroke: "M5.5 3.5H18.5V20.5H5.5Z M8.5 7.5H15.5 M8.5 11H15.5 M8.5 14.5H13", fill: "" },
        // A wide key with rounded ends.
        "redbutton": { stroke: "", fill: "M7.5 7.5H16.5a4.5 4.5 0 0 1 0 9H7.5a4.5 4.5 0 0 1 0-9Z" },
        // Corners of a full screen.
        "window": { stroke: "M4 9V4H9 M15 4H20V9 M20 15V20H15 M9 20H4V15", fill: "" },
        "close": { stroke: "M6 6L18 18 M18 6L6 18", fill: "" },
        // A screen on a stand.
        "tv": { stroke: "M3.5 5.5H20.5V16.5H3.5Z M8 20.5H16 M12 16.5V20.5", fill: "" },
        "edit": { stroke: "M4.5 19.5H8.5L19 9L15 5L4.5 15.5Z", fill: "" },
        // A panel on the left of a frame.
        "sidebar": { stroke: "M3.5 4.5H20.5V19.5H3.5Z M9.5 4.5V19.5", fill: "" },
        "down": { stroke: "M7 10L12 15L17 10", fill: "" },
        "list": { stroke: "M4 6H20 M4 12H14 M4 18H17", fill: "" },
        "filter": { stroke: "M4 7H20 M7 12H17 M10 17H14", fill: "" },
        "search": { stroke: "M11 11m-6.5 0a6.5 6.5 0 1 0 13 0a6.5 6.5 0 1 0-13 0 M16 16L20 20", fill: "" },
        "lock": { stroke: "M5.5 11H18.5V20H5.5Z M8.5 11V8a3.5 3.5 0 0 1 7 0V11", fill: "" },
        "plus": { stroke: "M12 5V19 M5 12H19", fill: "" },
        // Two boxes on top of each other.
        "server": { stroke: "M3.5 4.5H20.5V10.5H3.5Z M3.5 13.5H20.5V19.5H3.5Z", fill: "M7 7.5m-1 0a1 1 0 1 0 2 0a1 1 0 1 0-2 0 M7 16.5m-1 0a1 1 0 1 0 2 0a1 1 0 1 0-2 0" },
        // A small picture in a big one.
        "mini": { stroke: "M3.5 5.5H20.5V18.5H3.5Z", fill: "M12 11H18.5V16.5H12Z" },
        // An arrow out of a box.
        "expand": { stroke: "M11 4.5H4.5V19.5H19.5V13 M14 4.5H19.5V10 M19.5 4.5L11.5 12.5", fill: "" }
    })
    readonly property var current: shapes[name] || { stroke: "", fill: "" }

    // Smooth edges also where the curve renderer is missing (Qt before 6.6).
    layer.enabled: true
    layer.samples: 4

    Shape {
        id: shape
        readonly property real size: Math.min(icon.width, icon.height)
        x: (icon.width - shape.size) / 2
        y: (icon.height - shape.size) / 2
        transform: Scale { xScale: shape.size / 24; yScale: shape.size / 24 }

        ShapePath {
            strokeColor: icon.current.stroke ? icon.color : "transparent"
            strokeWidth: 1.8
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: icon.current.stroke || "M0 0" }
        }
        ShapePath {
            strokeColor: "transparent"
            fillColor: icon.color
            PathSvg { path: icon.current.fill || "M0 0" }
        }
    }
}
