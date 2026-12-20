// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

import QtQuick

Rectangle {
    id: root
    color: theme.background
    property alias sheet: sheet
    property real zoom: 1
    onZoomChanged: if (visible) document.canvasZoom = zoom
    property real panX: 0
    property real panY: 0
    readonly property real fit: Math.min(1, width / Math.max(1, sheet.width),
                                        height / Math.max(1, sheet.height))
    onVisibleChanged: if (visible) {
        zoom = 1
        document.canvasZoom = zoom
        panX = 0
        panY = 0
    }

    function pan(x, y) {
        panX = Math.max(0, Math.min(x, sheet.width * zoom - width))
        panY = Math.max(0, Math.min(y, sheet.height * zoom - height))
    }

    CanvasViewport {
        id: viewport
        objectName: "canvasViewport"
        anchors.fill: parent
        clip: true
        annotations: document
        image: exporter.canvas
        targetRect: Qt.rect(sheet.x, sheet.y, sheet.width * root.zoom, sheet.height * root.zoom)

        // The original picker and text input live in unscaled document coordinates.
        Item {
            id: sheet
            objectName: "canvasSheet"
            width: document.selection.width
            height: document.selection.height
            transformOrigin: Item.TopLeft
            scale: root.zoom
            x: Math.max(0, (viewport.width - width * scale) / 2) - root.panX
            y: Math.max(0, (viewport.height - height * scale) / 2) - root.panY
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.MiddleButton
            preventStealing: true
            property point origin
            onPressed: mouse => origin = Qt.point(root.panX + mouse.x, root.panY + mouse.y)
            onPositionChanged: mouse => {
                if (pressed) root.pan(origin.x - mouse.x, origin.y - mouse.y)
            }
            onWheel: wheel => {
                const delta = (wheel.pixelDelta.x || wheel.pixelDelta.y) ? wheel.pixelDelta : wheel.angleDelta
                if (wheel.modifiers & Qt.ControlModifier) {
                    const point = mapToItem(sheet, wheel.x, wheel.y)
                    root.zoom = Math.max(root.fit, Math.min(4, root.zoom * Math.pow(1.15, wheel.angleDelta.y / 120)))
                    root.pan(point.x * root.zoom - wheel.x, point.y * root.zoom - wheel.y)
                } else if (wheel.modifiers & Qt.ShiftModifier || sheet.height * root.zoom <= height) {
                    root.pan(root.panX - (delta.x || delta.y), root.panY)
                } else {
                    root.pan(root.panX - delta.x, root.panY - delta.y)
                }
            }
        }
    }
}
