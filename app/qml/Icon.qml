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
                  + " M12 19m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0" }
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
