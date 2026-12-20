// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

import QtQuick

// A shell-styled panel with the seconds left and a line that runs out with
// them. The transparent margin keeps the surface's corners see-through.
Item {
    id: root
    width: 200
    height: 200
    property int seconds: 5
    property real elapsed: 0
    readonly property int remaining: Math.max(1, Math.ceil(seconds - elapsed))
    signal finished()

    function start() {
        if (!countdown.running) countdown.start()
    }

    SequentialAnimation {
        id: countdown
        NumberAnimation {
            target: root
            property: "elapsed"
            from: 0
            to: root.seconds
            duration: root.seconds * 1000
        }
        NumberAnimation {
            target: root
            property: "opacity"
            to: 0
            duration: 120
            easing.type: Easing.OutCubic
        }
        ScriptAction { script: root.finished() }
    }

    Rectangle {
        anchors.centerIn: parent
        width: 140
        height: 140
        radius: theme.radius
        color: theme.background
        border.color: theme.border

        Text {
            objectName: "countdownNumber"
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: root.remaining
            color: theme.foreground
            font.family: "monospace"
            font.pixelSize: 64
        }

        Rectangle {
            x: 1
            y: parent.height - height - 1
            width: (parent.width - 2) * (1 - root.elapsed / root.seconds)
            height: 2
            color: theme.foreground
            opacity: 0.6
        }
    }
}
