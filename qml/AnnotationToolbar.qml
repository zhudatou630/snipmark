// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

import QtQuick

Item {
    id: root
    property bool toolbarVisible: true
    property bool editingCanvas: false
    readonly property real barHeight: toolbar.height
    property rect selectionRect: Qt.rect(0, 0, 0, 0)
    property alias colorPanelVisible: colorPanel.visible
    property string toolbarTooltipText: ""
    property string toolbarTooltipKey: ""
    property real toolbarTooltipX: 0
    property real toolbarTooltipY: 0
    property bool toolbarTooltipVisible: false
    property var scroll: null
    property bool scrollPanelVisible: false
    readonly property int scrollPanelWidth: 176
    readonly property int scrollPanelHeight: 422
    readonly property int scrollPanelGap: 8
    readonly property int scrollPanelMargin: 8
    signal commitRequested()
    signal focusRequested()
    signal scrollRequested()

    // Grouped: tools, color, history, output; `group` starts a new group
    // after a divider. Icons are the shell's Nerd Font glyphs.
    readonly property var actions: allActions.filter(item => !editingCanvas || item.action !== "scroll")
    readonly property var allActions: [
        {key: "V", action: "select", icon: "\u{F01BF}", hint: "Select"},
        {key: "R", action: "rect", icon: "\u{F0763}", hint: "Rectangle"},
        {key: "E", action: "ellipse", icon: "\u{F0766}", hint: "Ellipse"},
        {key: "A", action: "arrow", icon: "\u{F005C}", hint: "Arrow"},
        {key: "D", action: "pen", icon: "\u{F0CB6}", hint: "Pen"},
        {key: "T", action: "text", icon: "\u{F0E32}", hint: "Text"},
        {key: "G", action: "redact", icon: "\u{F0764}", hint: "Redact"},
        {key: "B", action: "marker", icon: "\u{F0CA1}", hint: "Number"},
        {key: "Q", action: "color", icon: "\u{F0765}", hint: "Color and size", group: true},
        {key: "Z", action: "undo", icon: "\u{F054C}", hint: "Undo", group: true},
        {key: "X", action: "redo", icon: "\u{F044E}", hint: "Redo"},
        {key: "P", action: "pin", icon: "\u{F0931}", hint: "Pin", group: true},
        {key: "L", action: "scroll", icon: "\u{F084F}", hint: "Scroll"},
        {key: "S", action: "save", icon: "\u{F0120}", hint: "Save"},
        {key: "C", action: "copy", icon: "\u{F018F}", hint: "Copy"}
    ]
    // Open, filled and double heads, and a plain line, as Annotation::ArrowStyle.
    readonly property var arrowIcons: ["\u{F005C}", "\u{F09C6}", "\u{F0E77}", "\u{F055E}"]
    readonly property int buttonSize: 28
    readonly property int groupGap: 9
    // The color button also shows the size, so it is wider.
    readonly property int colorButtonWidth: buttonSize + 20
    readonly property real contentWidth: actions.length * buttonSize +
        colorButtonWidth - buttonSize + actions.filter(entry => entry.group).length * groupGap

    // The shell's popup surface and control states (see qs.Commons.Style).
    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
    readonly property color panelSurface: theme.background
    readonly property color toolbarInk: theme.foreground
    readonly property color panelBorder: theme.border
    readonly property color toolbarHover: alpha(toolbarInk, theme.hoverAlpha)
    readonly property color dividerColor: alpha(toolbarInk, 0.12)

    function showToolbarTooltip(hint, button, key) {
        let point = button.mapToItem(root, button.width / 2, 0)
        toolbarTooltipText = hint
        toolbarTooltipKey = key || ""
        toolbarTooltipX = point.x
        toolbarTooltipY = point.y
        toolbarTooltipVisible = false
        tooltipDelay.restart()
    }

    function hideToolbarTooltip() {
        tooltipDelay.stop()
        toolbarTooltipVisible = false
    }

    // Closes popups left open by the previous capture in a reused process.
    function closePopups() {
        colorPanel.visible = false
        hideToolbarTooltip()
    }

    Timer {
        id: tooltipDelay
        interval: 450
        onTriggered: root.toolbarTooltipVisible = true
    }

    // Choosing the arrow again steps through its styles.
    function chooseTool(tool) {
        if (tool === "arrow" && document.tool === "arrow")
            document.cycleArrowStyle()
        else
            document.tool = tool
    }

    // Finish a polyline before export, but let undo discard the draft.
    function trigger(action) {
        hideToolbarTooltip()
        root.commitRequested()
        colorPanel.visible = action === "color" && !colorPanel.visible
        switch (action) {
        case "color": break
        case "undo": document.undo(); break
        case "redo": document.redo(); break
        case "scroll": root.scrollRequested(); break
        case "copy": case "save": case "pin":
            document.finishPolyline()
            exporter[action]()
            break
        default: root.chooseTool(action)
        }
        root.focusRequested()
    }

    function handleShortcut(event) {
        if (colorPanel.visible && event.key === Qt.Key_Q) {
            colorPanel.visible = false
            root.focusRequested()
            event.accepted = true
            return true
        }
        if (!document.selected) return false
        const key = event.key
        const modifiers = event.modifiers & ~Qt.KeypadModifier
        const plain = modifiers === Qt.NoModifier
        const shift = modifiers === Qt.ShiftModifier
        const ctrl = modifiers === Qt.ControlModifier
        let action = plain ? actions.find(entry => entry.key.charCodeAt(0) === key)?.action : ""
        if ((plain || ctrl) && (key === Qt.Key_Return || key === Qt.Key_Enter))
            action = "copy"
        else if (ctrl && key === Qt.Key_C) action = "copy"
        else if (ctrl && key === Qt.Key_S) action = "save"
        else if (ctrl && key === Qt.Key_T) action = "pin"
        else if (ctrl && key === Qt.Key_Z) action = "undo"
        else if ((ctrl && key === Qt.Key_Y) ||
                 (modifiers === (Qt.ControlModifier | Qt.ShiftModifier) && key === Qt.Key_Z))
            action = "redo"
        if (action) {
            root.trigger(action)
            event.accepted = true
            return true
        }
        if (document.tool === "select" && (plain || shift) &&
            (key === Qt.Key_Up || key === Qt.Key_Down ||
             key === Qt.Key_Left || key === Qt.Key_Right))
            document.adjustSelectionEdge(key, shift)
        else if (plain && (key === Qt.Key_BracketLeft || key === Qt.Key_BracketRight))
            document.adjustSize(key === Qt.Key_BracketRight ? 1 : -1)
        else if (plain && (key === Qt.Key_Delete || key === Qt.Key_Backspace))
            document.deleteSelectedMark()
        else return false
        colorPanel.visible = false
        event.accepted = true
        return true
    }

    component ToolButton: Item {
        id: entry
        required property var modelData
        property bool forScroll: false
        function activate() {
            if (forScroll) {
                root.hideToolbarTooltip()
                root.scroll[modelData.action]()
            } else {
                root.trigger(modelData.action)
            }
        }
        readonly property bool divided: !forScroll && modelData.group === true
        readonly property bool selected: document.tool === modelData.action
        objectName: forScroll ? "scroll_" + modelData.action
                    : modelData.action === "color" ? "colorButton" : "tool_" + modelData.action
        enabled: modelData.action === "undo" ? document.canUndo === true
                 : modelData.action === "redo" ? document.canRedo === true : true
        readonly property int faceWidth: modelData.action === "color"
                                         ? root.colorButtonWidth : root.buttonSize
        width: (divided ? root.groupGap : 0) + faceWidth
        height: root.buttonSize
        Accessible.role: Accessible.Button
        Accessible.name: modelData.hint
        Accessible.onPressAction: activate()

        Rectangle {
            visible: entry.divided
            x: (root.groupGap - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 16
            color: root.dividerColor
        }
        Rectangle {
            x: entry.divided ? root.groupGap : 0
            width: entry.faceWidth
            height: root.buttonSize
            radius: theme.radius
            opacity: entry.enabled ? 1 : 0.35
            color: entry.selected ? theme.selected
                   : button.containsMouse ? root.toolbarHover : "transparent"
            // One button for the palette: the color dot and the size,
            // a dash where the tool has none.
            Row {
                visible: entry.modelData.action === "color"
                anchors.centerIn: parent
                spacing: 5
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: entry.modelData.icon
                    color: document.annotationColor
                    font.family: "monospace"
                    font.pixelSize: 14
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: document.size > 0 ? Math.round(document.size) : "–"
                    color: root.toolbarInk
                    opacity: document.size > 0 ? 1 : 0.5
                    font.family: "monospace"
                    font.pixelSize: 13
                }
            }
            Text {
                visible: entry.modelData.action !== "color"
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: entry.modelData.action === "arrow"
                      ? root.arrowIcons[document.arrowStyle] || entry.modelData.icon
                      : entry.modelData.icon
                font.family: "monospace"
                font.pixelSize: 16
                color: entry.selected ? theme.selectedText : root.toolbarInk
            }
            MouseArea {
                id: button
                anchors.fill: parent
                hoverEnabled: true
                onEntered: root.showToolbarTooltip(entry.modelData.hint, button,
                                                   entry.modelData.key)
                onExited: root.hideToolbarTooltip()
                onClicked: entry.activate()
            }
        }
    }

    Rectangle {
        id: toolbar
        objectName: "toolbar"
        visible: root.toolbarVisible
        onVisibleChanged: if (!visible) {
            root.hideToolbarTooltip()
            colorPanel.visible = false
        }
        z: 10
        width: toolsRow.width + 8
        height: toolsRow.height + 8
        radius: theme.radius
        color: root.panelSurface
        border.color: root.panelBorder
        x: root.editingCanvas ? (root.width - width) / 2
           : Math.max(8, Math.min(root.selectionRect.x + root.selectionRect.width - width,
                                root.width - width - 8))
        y: root.editingCanvas ? root.height - height - 8
           : root.selectionRect.y + root.selectionRect.height + height + 8 < root.height
           ? root.selectionRect.y + root.selectionRect.height + 8
           : Math.max(8, root.selectionRect.y - height - 8)

        // Keeps clicks on gaps and disabled buttons from drawing beneath.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }

        Flow {
            id: toolsRow
            anchors.centerIn: parent
            width: Math.max(root.buttonSize, Math.min(root.width - 24, root.contentWidth))
            height: childrenRect.height
            Repeater {
                id: toolbarRepeater
                model: root.actions
                delegate: ToolButton {}
            }
        }
    }

    // Reserve room outside the capture. The panel grows upwards from a stable button row.
    readonly property bool scrollPanelFits: scrollPanelRect.width > 0
    readonly property rect scrollPanelRect: {
        const s = selectionRect, gap = scrollPanelGap, m = scrollPanelMargin
        const w = scrollPanelWidth, h = Math.min(scrollPanelHeight, height - 2 * m)
        const minHeight = 122
        const sideY = Math.max(m, Math.min(s.y + s.height - h, height - h - m))
        const right = width - s.x - s.width - gap - m
        const left = s.x - gap - m
        if (h >= minHeight && right >= w)
            return Qt.rect(s.x + s.width + gap, sideY, right, h)
        if (h >= minHeight && left >= w)
            return Qt.rect(m, sideY, left, h)
        const below = height - s.y - s.height - gap - m
        const above = s.y - gap - m
        if (width >= w + 2 * m && Math.max(above, below) >= minHeight) {
            const available = Math.min(h, Math.max(above, below))
            const y = below >= above ? s.y + s.height + gap : s.y - gap - available
            return Qt.rect(m, y, width - 2 * m, available)
        }
        return Qt.rect(0, 0, 0, 0)
    }

    Rectangle {
        id: scrollPanel
        objectName: "scrollPanel"
        visible: root.scrollPanelVisible && root.scroll !== null
        onVisibleChanged: if (!visible) root.hideToolbarTooltip()
        z: 10
        readonly property rect slot: root.scrollPanelRect
        readonly property real aspect: visible && root.scroll.ready
            ? root.scroll.imageWidth / Math.max(1, root.scroll.imageHeight)
            : root.selectionRect.width / Math.max(1, root.selectionRect.height)
        readonly property int controlsHeight: 62 + (scrollStatus.visible ? scrollStatus.height + 4 : 0)
        x: Math.max(slot.x, Math.min(root.selectionRect.x + root.selectionRect.width - width,
                                     slot.x + slot.width - width))
        y: slot.y + slot.height - height
        width: Math.min(slot.width, Math.max(root.scrollPanelWidth, Math.min(376, Math.round(80 * aspect) + 16)))
        height: Math.min(slot.height, controlsHeight + Math.max(1, Math.round((width - 16) / Math.max(0.01, aspect))))
        radius: theme.radius
        color: root.panelSurface
        border.color: root.panelBorder

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
        }

        Column {
            x: 8
            y: 8
            width: Math.max(0, scrollPanel.width - 16)
            spacing: 4
            Rectangle {
                width: parent.width
                height: Math.max(0, scrollPanel.height - scrollPanel.controlsHeight)
                color: root.alpha(root.toolbarInk, 0.06)
                Image {
                    objectName: "scrollPreview"
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignHCenter
                    verticalAlignment: Image.AlignTop
                    cache: false
                    source: scrollPanel.visible && root.scroll.ready
                            ? "image://scroll/preview?" + root.scroll.revision : ""
                }
            }
            Text {
                objectName: "scrollSize"
                width: parent.width
                height: 14
                textFormat: Text.PlainText
                text: scrollPanel.visible && root.scroll.ready
                      ? root.scroll.imageWidth + " × " + root.scroll.imageHeight : ""
                color: root.toolbarInk
                font.family: "monospace"
                font.pixelSize: 11
            }
            Text {
                id: scrollStatus
                objectName: "scrollStatus"
                visible: text.length > 0
                width: parent.width
                clip: true
                textFormat: Text.PlainText
                text: scrollPanel.visible ? root.scroll.status : ""
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: root.toolbarInk
                opacity: 0.75
                font.pixelSize: 11
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                Repeater {
                    model: [{action: "cancel", icon: "\u{F0156}", hint: "Back to selection"},
                            {action: "edit", icon: "\u{F03EB}", hint: "Edit", key: "E"},
                            ...root.actions.filter(item => ["pin", "save", "copy"].includes(item.action))]
                    delegate: ToolButton {
                        forScroll: true
                        enabled: scrollPanel.visible && (modelData.action === "cancel" || root.scroll.ready)
                    }
                }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        z: 9
        visible: colorPanel.visible
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: colorPanel.visible = false
    }

    Rectangle {
        id: colorPanel
        objectName: "colorPanel"
        property real hue: 0
        property real saturation: 1
        property real brightness: 1
        visible: false
        z: 20
        width: 260
        height: 246
        radius: theme.radius
        color: root.panelSurface
        border.color: root.panelBorder
        x: Math.max(8, Math.min(toolbar.x, root.width - width - 8))
        // Below the toolbar when there is no room above, but never off screen.
        y: Math.max(8, Math.min(toolbar.y - height - 8 >= 8
                                ? toolbar.y - height - 8
                                : toolbar.y + toolbar.height + 8,
                                root.height - height - 8))

        function loadColor() {
            let color = document.annotationColor
            let r = parseInt(color.slice(1, 3), 16) / 255
            let g = parseInt(color.slice(3, 5), 16) / 255
            let b = parseInt(color.slice(5, 7), 16) / 255
            let highest = Math.max(r, g, b)
            let lowest = Math.min(r, g, b)
            let delta = highest - lowest
            let h = 0
            if (delta > 0) {
                if (highest === r) h = ((g - b) / delta) % 6
                else if (highest === g) h = (b - r) / delta + 2
                else h = (r - g) / delta + 4
                h = (h / 6 + 1) % 1
            }
            hue = h
            saturation = highest === 0 ? 0 : delta / highest
            brightness = highest
        }

        function chooseColor(h, s, v) {
            hue = Math.max(0, Math.min(1, h))
            saturation = Math.max(0, Math.min(1, s))
            brightness = Math.max(0, Math.min(1, v))
            document.setAnnotationColorFromHsv(hue, saturation, brightness)
        }

        onVisibleChanged: {
            if (visible) {
                loadColor()
                root.hideToolbarTooltip()
            } else document.saveSettings()
        }
        onHueChanged: saturationValueField.requestPaint()

        Column {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 10

            Item {
                width: 238
                height: 26
                // The size, as the wheel and [ ] set it.
                Text {
                    visible: sizeSlider.visible
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: Math.round(document.size) + " px"
                    color: root.toolbarInk
                    font.family: "monospace"
                    font.pixelSize: 11
                }
                Item {
                    id: sizeSlider
                    objectName: "sizeSlider"
                    visible: document.sizeMaximum > 0
                    x: 50
                    width: 158
                    height: parent.height
                    readonly property real ratio: document.sizeMaximum > document.sizeMinimum
                        ? (document.size - document.sizeMinimum) /
                          (document.sizeMaximum - document.sizeMinimum) : 0
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 2
                        color: root.panelBorder
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width * sizeSlider.ratio
                        height: 2
                        color: root.toolbarInk
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: sizeSlider.ratio * parent.width - width / 2
                        width: 12
                        height: 12
                        radius: 6
                        color: root.toolbarInk
                    }
                    MouseArea {
                        anchors.fill: parent
                        function pick(mouse) {
                            const ratio = Math.max(0, Math.min(1, mouse.x / width))
                            document.setSize(document.sizeMinimum +
                                             ratio * (document.sizeMaximum - document.sizeMinimum))
                        }
                        onPressed: mouse => pick(mouse)
                        onPositionChanged: mouse => { if (pressed) pick(mouse) }
                        onReleased: document.saveSettings()
                    }
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18
                    height: 18
                    radius: 9
                    color: document.annotationColor
                    border.color: root.panelBorder
                }
            }

            Row {
                spacing: 10
                Canvas {
                    id: saturationValueField
                    objectName: "saturationValueField"
                    width: 208
                    height: 160
                    antialiasing: true
                    onPaint: {
                        let context = getContext("2d")
                        context.clearRect(0, 0, width, height)
                        context.fillStyle = Qt.hsla(colorPanel.hue, 1, 0.5, 1)
                        context.fillRect(0, 0, width, height)
                        let white = context.createLinearGradient(0, 0, width, 0)
                        white.addColorStop(0, "#ffffff")
                        white.addColorStop(1, "rgba(255, 255, 255, 0)")
                        context.fillStyle = white
                        context.fillRect(0, 0, width, height)
                        let black = context.createLinearGradient(0, 0, 0, height)
                        black.addColorStop(0, "rgba(0, 0, 0, 0)")
                        black.addColorStop(1, "#000000")
                        context.fillStyle = black
                        context.fillRect(0, 0, width, height)
                    }
                    MouseArea {
                        anchors.fill: parent
                        function pick(mouse) {
                            colorPanel.chooseColor(colorPanel.hue,
                                                   mouse.x / width,
                                                   1 - mouse.y / height)
                        }
                        onPressed: mouse => pick(mouse)
                        onPositionChanged: mouse => { if (pressed) pick(mouse) }
                        onReleased: document.saveSettings()
                    }
                    Rectangle {
                        width: 14
                        height: 14
                        radius: 7
                        x: colorPanel.saturation * saturationValueField.width - width / 2
                        y: (1 - colorPanel.brightness) * saturationValueField.height - height / 2
                        color: "transparent"
                        border.color: "#26313d"
                        border.width: 1
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 2
                            radius: 5
                            color: "transparent"
                            border.color: "white"
                            border.width: 2
                        }
                    }
                }
                Canvas {
                    id: hueField
                    objectName: "hueField"
                    width: 20
                    height: 160
                    onPaint: {
                        let context = getContext("2d")
                        let gradient = context.createLinearGradient(0, 0, 0, height)
                        gradient.addColorStop(0, "#ff0000")
                        gradient.addColorStop(1 / 6, "#ffff00")
                        gradient.addColorStop(2 / 6, "#00ff00")
                        gradient.addColorStop(3 / 6, "#00ffff")
                        gradient.addColorStop(4 / 6, "#0000ff")
                        gradient.addColorStop(5 / 6, "#ff00ff")
                        gradient.addColorStop(1, "#ff0000")
                        context.fillStyle = gradient
                        context.fillRect(0, 0, width, height)
                    }
                    MouseArea {
                        anchors.fill: parent
                        function pick(mouse) {
                            colorPanel.chooseColor(mouse.y / height,
                                                   colorPanel.saturation,
                                                   colorPanel.brightness)
                        }
                        onPressed: mouse => pick(mouse)
                        onPositionChanged: mouse => { if (pressed) pick(mouse) }
                        onReleased: document.saveSettings()
                    }
                    Rectangle {
                        x: -2
                        y: colorPanel.hue * hueField.height - height / 2
                        width: 24
                        height: 6
                        radius: 2
                        color: "transparent"
                        border.color: "#26313d"
                        border.width: 1
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 1
                            radius: 1
                            color: "transparent"
                            border.color: "white"
                            border.width: 1
                        }
                    }
                }
            }

            Row {
                spacing: 5
                Repeater {
                    id: colorPresetRepeater
                    model: ["#ff4b55", "#ff9d42", "#ffd84d", "#5bd686", "#42c8d8",
                            "#4d94ff", "#a77bff", "#f774ba", "#ffffff", "#202020"]
                    delegate: Rectangle {
                        required property string modelData
                        width: 18
                        height: 18
                        radius: Math.min(4, theme.radius)
                        color: modelData
                        border.color: document.annotationColor === modelData
                                      ? root.toolbarInk : root.panelBorder
                        border.width: document.annotationColor === modelData ? 2 : 1
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                document.annotationColor = modelData
                                colorPanel.visible = false
                                root.focusRequested()
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: toolbarTooltip
        objectName: "toolbarTooltip"
        visible: root.toolbarTooltipVisible && (toolbar.visible || scrollPanel.visible)
        z: 30
        width: tooltipRow.width + 20
        height: tooltipRow.height + 12
        x: scrollPanel.visible ? scrollPanel.x + (scrollPanel.width - width) / 2
                               : Math.max(8, Math.min(root.toolbarTooltipX - width / 2, root.width - width - 8))
        y: root.toolbarTooltipY - height - 8 >= 8 ? root.toolbarTooltipY - height - 8
                                                  : root.toolbarTooltipY + 40
        radius: theme.radius
        color: root.panelSurface
        border.color: root.panelBorder
        Row {
            id: tooltipRow
            anchors.centerIn: parent
            spacing: 8
            Text {
                id: tooltipLabel
                objectName: "tooltipLabel"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, root.width - 36 -
                                (keycap.visible ? keycap.width + tooltipRow.spacing : 0))
                text: root.toolbarTooltipText
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                horizontalAlignment: Qt.application.layoutDirection === Qt.RightToLeft
                                     ? Text.AlignRight : Text.AlignLeft
                color: root.toolbarInk
                font.family: "monospace"
                font.pixelSize: 11
            }
            // The shortcut, dimmed, instead of a letter on every button.
            Text {
                id: keycap
                objectName: "tooltipKey"
                visible: root.toolbarTooltipKey !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: root.toolbarTooltipKey
                color: root.toolbarInk
                opacity: 0.5
                font.family: "monospace"
                font.pixelSize: 11
            }
        }
    }
}
