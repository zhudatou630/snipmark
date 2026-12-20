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
            objectName: "pin_" + imageId
            x: imageRect.x - root.screenRect.x
            y: imageRect.y - root.screenRect.y
            width: imageRect.width
            height: imageRect.height
            z: stackingOrder
            readonly property bool onScreen: x < root.width && y < root.height &&
                                              x + width > 0 && y + height > 0

            HoverHandler { id: pinHover }
            Image {
                objectName: "pinImage_" + pin.imageId
                anchors.fill: parent
                source: pin.onScreen ? pin.imageSource : ""
                cache: false
                smooth: true
                mipmap: true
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
                visible: (pinHover.hovered || hot) && pin.width >= 84 && pin.height >= 28
                x: pin.width - 28 - width - 4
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
                objectName: "pinClose_" + pin.imageId
                // Matches PinnedImages::closeRect().
                x: pin.width <= width && pin.height <= height ? pin.width : pin.width - width
                glyph: "\u{F0156}"
                Accessible.name: "Close pinned screenshot"
                onActivated: pinnedImages.close(pin.imageId)
            }
        }
    }
}
