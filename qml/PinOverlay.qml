// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

import QtQuick

Item {
    id: root
    property rect screenRect: Qt.rect(0, 0, 0, 0)
    clip: true

    // Square theme-colored buttons with the shell's glyphs, as the toolbar.
    component PinButton: Rectangle {
        id: pinButton
        property string glyph
        property bool hot: area.containsMouse
        signal activated()
        width: 28
        height: 28
        radius: theme.radius
        color: hot ? theme.selected : theme.background
        border.color: theme.border
        Accessible.role: Accessible.Button
        Accessible.onPressAction: pinButton.activated()
        Text {
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: pinButton.glyph
            color: pinButton.hot ? theme.selectedText : theme.foreground
            font.family: "monospace"
            font.pixelSize: 16
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: pinButton.activated()
        }
    }

    Repeater {
        model: pinnedImages
        delegate: Item {
            id: pin
            required property int imageId
            required property rect imageRect
            required property string imageSource
            required property int stackingOrder
            required property size imageSize
            readonly property rect controls: pinnedImages.controlBounds(imageRect, root.screenRect)
            objectName: "pin_" + imageId
            x: imageRect.x - root.screenRect.x
            y: imageRect.y - root.screenRect.y
            width: imageRect.width
            height: imageRect.height
            z: stackingOrder
            // Tiles keep long screenshots under GPU texture limits; only
            // on-screen tiles are loaded. Below natural size they load at the
            // power-of-two fraction of it just above the displayed size, so
            // wheel zooming reloads once per octave. Screen.devicePixelRatio
            // never undercuts the window's, so this stays native.
            readonly property int tileSize: 4096
            readonly property int columns: Math.ceil(imageSize.width / tileSize)
            readonly property real level: Math.min(1, Math.pow(2, Math.ceil(Math.log2(
                width * Screen.devicePixelRatio / imageSize.width))))

            HoverHandler { id: pinHover }
            Repeater {
                model: pin.columns * Math.ceil(pin.imageSize.height / pin.tileSize)
                delegate: Image {
                    required property int index
                    readonly property int tileX: index % pin.columns * pin.tileSize
                    readonly property int tileY: Math.floor(index / pin.columns) * pin.tileSize
                    readonly property int tileWidth: Math.min(pin.tileSize, pin.imageSize.width - tileX)
                    readonly property int tileHeight: Math.min(pin.tileSize, pin.imageSize.height - tileY)
                    readonly property real sx: pin.width / pin.imageSize.width
                    readonly property real sy: pin.height / pin.imageSize.height
                    objectName: "pinTile_" + pin.imageId + "_" + index
                    x: tileX * sx
                    y: tileY * sy
                    width: tileWidth * sx
                    height: tileHeight * sy
                    readonly property bool onScreen: pin.x + x < root.width && pin.y + y < root.height &&
                                                      pin.x + x + width > 0 && pin.y + y + height > 0
                    // Not sourceSize: Qt multiplies it by the window's
                    // device pixel ratio, rounding away native pixels.
                    source: onScreen ? [pin.imageSource, tileX, tileY, tileWidth, tileHeight, pin.level].join("/") : ""
                    cache: false
                    smooth: true
                    mipmap: true
                }
            }
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: 1
                border.color: theme.border
            }
            MouseArea {
                id: dragArea
                objectName: "pinDrag_" + pin.imageId
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                hoverEnabled: true
                preventStealing: true
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                function desktopPoint(mouse) {
                    const point = mapToItem(root, mouse.x, mouse.y)
                    return Qt.point(point.x + root.screenRect.x, point.y + root.screenRect.y)
                }
                onPressed: mouse => pinnedImages.beginDrag(pin.imageId, desktopPoint(mouse))
                onPositionChanged: mouse => {
                    if (pressed) pinnedImages.moveDrag(desktopPoint(mouse))
                }
                onReleased: pinnedImages.endDrag()
                onCanceled: pinnedImages.endDrag()
                // Wheel zooms around the pointer. Scaled by the delta, so
                // touchpads' many small events add up to one 120-unit notch.
                onWheel: wheel => {
                    const notches = wheel.angleDelta.y / 120
                    if (notches !== 0)
                        pinnedImages.zoom(pin.imageId, Math.pow(1.1, notches), desktopPoint(wheel))
                }
            }
            PinButton {
                objectName: "pinCopy_" + pin.imageId
                // Outside the pin it takes input, so it must show there.
                visible: x < 0 || y < 0 || x + width > pin.width || y + height > pin.height ||
                         pinHover.hovered || hot || closeButton.hot
                readonly property rect placement: pinnedImages.copyRect(pin.controls, root.screenRect)
                x: placement.x - pin.imageRect.x
                y: placement.y - pin.imageRect.y
                // A check mark confirms a finished copy for a moment.
                glyph: copiedTimer.running ? "\u{F012C}" : "\u{F018F}"
                Accessible.name: "Copy pinned screenshot"
                Timer { id: copiedTimer; interval: 900 }
                Connections {
                    target: pinnedImages
                    function onCopied(id, ok) {
                        if (ok && id === pin.imageId)
                            copiedTimer.restart()
                    }
                }
                onActivated: {
                    copiedTimer.stop()
                    pinnedImages.copy(pin.imageId)
                }
            }
            PinButton {
                id: closeButton
                objectName: "pinClose_" + pin.imageId
                readonly property rect placement: pinnedImages.closeRect(pin.controls)
                x: placement.x - pin.imageRect.x
                y: placement.y - pin.imageRect.y
                glyph: "\u{F0156}"
                Accessible.name: "Close pinned screenshot"
                onActivated: pinnedImages.close(pin.imageId)
            }
        }
    }
}
