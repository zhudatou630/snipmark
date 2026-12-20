// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

import QtQuick
import QtQuick.Window

Item {
    id: root
    clip: true
    focus: true
    property int screenIndex: -1
    property rect screenRect: Qt.rect(0, 0, 0, 0)

    readonly property var activeRect: canvasOpen ? Qt.rect(0, 0, 0, 0)
                                      : document.selection.width > 0
                                      ? document.selection : document.hovered
    readonly property bool captureReady: screenImage.status === Image.Ready
    readonly property real textLineHeight: textMetrics.lineSpacing
    readonly property real localX: activeRect.x - screenRect.x
    readonly property real localY: activeRect.y - screenRect.y
    // A fractional-scale crop rounds outwards; keep the dimmer outside those pixels.
    readonly property real scrollGap: scrollHere ? 2 : 0
    readonly property real holeLeft: activeRect.width > 0 ? Math.max(0, Math.min(width, localX - scrollGap)) : 0
    readonly property real holeTop: activeRect.height > 0 ? Math.max(0, Math.min(height, localY - scrollGap)) : 0
    readonly property real holeRight: activeRect.width > 0 ? Math.max(0, Math.min(width, localX + activeRect.width + scrollGap)) : 0
    readonly property real holeBottom: activeRect.height > 0 ? Math.max(0, Math.min(height, localY + activeRect.height + scrollGap)) : 0
    readonly property var scroll: scrollCapture
    readonly property bool scrolling: scroll.active
    readonly property bool canvasOpen: exporter.canvasScreen >= 0
    readonly property bool editing: canvasOpen && exporter.canvasScreen === screenIndex
    readonly property int inputScreen: editing ? 0 : screenIndex
    readonly property point inputOrigin: editing ? Qt.point(0, 0) : Qt.point(screenRect.x, screenRect.y)
    onEditingChanged: if (editing) resetForCapture()
    onScrollingChanged: if (scrolling) sizeIndicator.visible = false
    readonly property bool scrollHere: scrolling && scroll.screenIndex === screenIndex
    // The selection lies on this monitor and the scroll panel fits outside it.
    readonly property bool scrollPanelFits: document.selected &&
        localX >= 0 && localY >= 0 &&
        localX + document.selection.width <= width &&
        localY + document.selection.height <= height &&
        annotationToolbar.scrollPanelFits
    property real textX: 0
    property real textY: 0
    // Touchpads scroll in small steps; whole 120-unit notches change sizes.
    property real wheelRemainder: 0

    FontMetrics {
        id: textMetrics
        font.pixelSize: document.textSize
        font.bold: true
    }

    // The wheel sizes the selected mark or the tool, as in Snipaste. A
    // laptop's seat reports one pointer typed as a touchpad, mice included,
    // which WheelHandler's default of mice alone would decline.
    WheelHandler {
        enabled: document.selected && !root.scrolling && !root.canvasOpen
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            root.wheelRemainder += event.angleDelta.y
            const notches = Math.trunc(root.wheelRemainder / 120)
            if (notches !== 0) {
                root.wheelRemainder -= notches * 120
                document.adjustSize(notches)
            }
        }
    }

    function copySelectionAt(localX, localY) {
        const x = inputOrigin.x + localX
        const y = inputOrigin.y + localY
        const selection = document.selection
        if (!document.selected ||
            x <= selection.x || y <= selection.y ||
            x >= selection.x + selection.width ||
            y >= selection.y + selection.height)
            return false
        const removeMarker = document.tool === "marker" && picker.lastMarkerClickAdded
        picker.lastMarkerClickAdded = false
        if (editor.visible) editor.commitText()
        root.forceActiveFocus()
        document.cancelPointerAction()
        if (removeMarker) document.undo()
        exporter.copy()
        return true
    }

    // A process kept alive by pins reuses this overlay; drop transient UI from the last capture.
    function resetForCapture() {
        editor.visible = false
        textInput.text = ""
        // Otherwise a double-click copy could undo the next capture's edit.
        picker.lastMarkerClickAdded = false
        wheelRemainder = 0
        scrollHint.stop()
        annotationToolbar.closePopups()
        root.forceActiveFocus()
    }

    function leaveTextTool() {
        if (document.tool !== "text") return
        if (editor.visible) editor.commitText()
        document.restoreToolBeforeText()
        root.forceActiveFocus()
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            exporter.cancel()
            event.accepted = true
            return
        }
        if (root.scrolling) {
            event.accepted = true
            const modifiers = event.modifiers & ~Qt.KeypadModifier
            if (event.isAutoRepeat || (modifiers !== Qt.NoModifier && modifiers !== Qt.ControlModifier))
                return
            if (modifiers === Qt.NoModifier && event.key === Qt.Key_E) root.scroll.edit()
            else if ((modifiers === Qt.NoModifier && event.key === Qt.Key_P) ||
                (modifiers === Qt.ControlModifier && event.key === Qt.Key_T)) root.scroll.pin()
            else if (event.key === Qt.Key_S) root.scroll.save()
            else if (event.key === Qt.Key_C || event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                root.scroll.copy()
            return
        }
        if (event.key === Qt.Key_C && event.modifiers === Qt.NoModifier &&
            (!document.selected || document.adjustingSelection)) {
            exporter.copyColor()
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Alt && document.tool === "text" &&
            (event.modifiers === Qt.NoModifier || event.modifiers === Qt.AltModifier)) {
            root.leaveTextTool()
            event.accepted = true
            return
        }
        annotationToolbar.handleShortcut(event)
    }

    Image {
        id: screenImage
        objectName: "screenCaptureImage"
        anchors.fill: parent
        // The live window must show through the selection.
        visible: !root.scrollHere
        source: screenIndex >= 0 && capture.imagesReady
                ? "image://captures/" + screenIndex + "/" + capture.generation : ""
        fillMode: Image.Stretch
        smooth: true
        cache: true
    }

    Rectangle { x: 0; y: 0; width: root.width; height: root.holeTop; color: "#85000000" }
    Rectangle { x: 0; y: root.holeBottom; width: root.width; height: root.height - y; color: "#85000000" }
    Rectangle { x: 0; y: root.holeTop; width: root.holeLeft; height: root.holeBottom - y; color: "#85000000" }
    Rectangle { x: root.holeRight; y: root.holeTop; width: root.width - x; height: root.holeBottom - y; color: "#85000000" }

    Rectangle {
        objectName: "selectionBorder"
        visible: root.activeRect.width > 0 && root.activeRect.height > 0 && !root.scrolling && !root.canvasOpen
        x: root.localX
        y: root.localY
        width: root.activeRect.width
        height: root.activeRect.height
        color: "transparent"
        border.color: document.selected ? "#ffffff" : "#59bdff"
        border.width: 2
    }

    Rectangle {
        objectName: "scrollBorder"
        visible: root.scrollHere
        readonly property real outset: root.scrollGap + border.width
        x: root.localX - outset
        y: root.localY - outset
        width: document.selection.width + 2 * outset
        height: document.selection.height + 2 * outset
        color: "transparent"
        border.color: "#ffffff"
        border.width: 2
    }

    AnnotationLayer {
        objectName: "marks"
        visible: !root.scrolling && !root.canvasOpen
        annotations: document
        screenRect: root.screenRect
    }
    AnnotationLayer {
        objectName: "draftMarks"
        visible: !root.scrolling && !root.canvasOpen
        annotations: document
        screenRect: root.screenRect
        draft: true
    }

    Repeater {
        id: resizeHandles
        model: [
            {horizontal: 0, vertical: 0},
            {horizontal: 0.5, vertical: 0},
            {horizontal: 1, vertical: 0},
            {horizontal: 0, vertical: 0.5},
            {horizontal: 1, vertical: 0.5},
            {horizontal: 0, vertical: 1},
            {horizontal: 0.5, vertical: 1},
            {horizontal: 1, vertical: 1}
        ]
        delegate: SelectionResizeHandle {
            required property var modelData
            objectName: "selectionResizeHandle"
            z: 6
            x: root.localX + document.selection.width * modelData.horizontal - width / 2
            y: root.localY + document.selection.height * modelData.vertical - height / 2
            visible: document.selected && document.tool === "select" && !root.scrolling && !root.canvasOpen
        }
    }

    Rectangle {
        visible: root.canvasOpen
        anchors.fill: parent
        color: theme.background
        opacity: root.editing ? 1 : 0.6
    }
    ScrollEditor {
        id: canvasEditor
        visible: root.editing
        width: root.width
        height: root.height - annotationToolbar.barHeight - 16
    }

    MouseArea {
        id: picker
        parent: root.editing ? canvasEditor.sheet : root
        property bool lastMarkerClickAdded: false
        anchors.fill: parent
        enabled: !root.scrolling && (!root.canvasOpen || root.editing)
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: document.cursorShape
        onPositionChanged: mouse => document.pointerMove(root.inputScreen, mouse.x, mouse.y)
        onPressed: mouse => {
            if (mouse.button === Qt.RightButton) {
                // Right-click backs out one level and never loses a mark: it
                // only closes the capture before a region is picked.
                if (editor.visible)
                    editor.commitText()
                else if (!document.stepBack())
                    exporter.cancel()
                return
            }
            root.forceActiveFocus()
            // A press on a mark moves it, even with the text tool.
            if (document.selected && document.tool === "text" &&
                !document.markUnder(root.inputScreen, mouse.x, mouse.y)) {
                let gx = root.inputOrigin.x + mouse.x
                let gy = root.inputOrigin.y + mouse.y
                let rect = document.selection
                if (gx >= rect.x && gy >= rect.y && gx <= rect.x + rect.width && gy <= rect.y + rect.height) {
                    root.textX = mouse.x
                    root.textY = mouse.y
                    editor.visible = true
                    textInput.text = ""
                    textInput.forceActiveFocus()
                }
                return
            }
            document.pointerPress(root.inputScreen, mouse.x, mouse.y)
        }
        onReleased: mouse => {
            const wasMarker = document.tool === "marker"
            const before = document.annotationCount
            document.pointerRelease(root.inputScreen, mouse.x, mouse.y)
            lastMarkerClickAdded = wasMarker && document.annotationCount > before
        }
        onDoubleClicked: mouse => {
            if (mouse.button !== Qt.LeftButton)
                return
            // A double-click ends a polyline arrow; one without a second
            // point is dropped and the double-click copies as usual.
            const before = document.annotationCount
            if (document.finishPolyline() && document.annotationCount > before)
                return
            root.copySelectionAt(mouse.x, mouse.y)
        }
    }

    Item {
        id: editor
        parent: picker.parent
        objectName: "textEditor"
        visible: false
        readonly property real inset: 6
        x: Math.max(0, Math.min(root.textX - inset, parent.width - width))
        y: Math.max(0, Math.min(root.textY - root.textLineHeight / 2 - inset,
                                 parent.height - height))
        z: 5
        width: Math.max(120, textInput.contentWidth + inset * 2)
        height: Math.max(1, textInput.lineCount) * root.textLineHeight + inset * 2
        function commitText() {
            if (!visible) return
            let value = textInput.text
            let textStartX = root.inputOrigin.x + x + inset
            let textStartY = root.inputOrigin.y + y + inset + root.textLineHeight / 2
            visible = false
            if (value.trim().length > 0)
                document.addText(textStartX, textStartY, value)
            root.forceActiveFocus()
        }
        function handleReturn(event) {
            if (event.modifiers & Qt.ShiftModifier) {
                textInput.insert(textInput.cursorPosition, "\n")
            } else {
                commitText()
            }
            event.accepted = true
        }

        Canvas {
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                let context = getContext("2d")
                context.clearRect(0, 0, width, height)
                context.strokeStyle = document.annotationColor
                context.lineWidth = 1
                context.setLineDash([5, 4])
                context.strokeRect(0.5, 0.5, width - 1, height - 1)
            }
        }

        TextEdit {
            id: textInput
            objectName: "textEditorInput"
            x: editor.inset
            y: editor.inset
            width: editor.width - editor.inset * 2
            height: editor.height - editor.inset * 2
            color: document.annotationColor
            font.bold: true
            font.pixelSize: document.textSize
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.NoWrap
            verticalAlignment: TextEdit.AlignVCenter
            selectByMouse: true
            Keys.onReturnPressed: event => editor.handleReturn(event)
            Keys.onEnterPressed: event => editor.handleReturn(event)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Alt &&
                    (event.modifiers === Qt.NoModifier || event.modifiers === Qt.AltModifier)) {
                    root.leaveTextTool()
                    event.accepted = true
                }
            }
            onActiveFocusChanged: {
                if (!activeFocus && editor.visible) editor.commitText()
            }
            Keys.onEscapePressed: event => {
                exporter.cancel()
                event.accepted = true
            }
        }

        MouseArea {
            anchors.fill: parent
            visible: editor.visible && textInput.text.length === 0
            acceptedButtons: Qt.LeftButton
            onDoubleClicked: mouse => {
                if (mouse.button === Qt.LeftButton)
                    root.copySelectionAt(editor.x + mouse.x, editor.y + mouse.y)
            }
        }
    }

    Rectangle {
        objectName: "selectionDimensions"
        visible: root.activeRect.width > 0 && root.activeRect.height > 0 && !root.scrolling &&
                 !root.canvasOpen && document.labelScreen(root.activeRect) === root.screenIndex
        x: Math.max(8, Math.min(root.localX, root.width - width - 8))
        y: Math.max(8, Math.min(root.localY - height - 5, root.height - height - 8))
        width: dimensions.contentWidth + 20
        height: 24
        radius: theme.radius
        color: theme.background
        border.color: theme.border
        Text {
            id: dimensions
            anchors.centerIn: parent
            color: theme.foreground
            font.family: "monospace"
            font.pixelSize: 11
            text: Math.round(root.activeRect.width) + " × " + Math.round(root.activeRect.height)
        }
    }

    // Pixel magnifier and color picker for choosing or adjusting a region. It
    // reuses the capture's texture, so following the pointer costs no CPU.
    Rectangle {
        id: magnifier
        objectName: "magnifier"
        readonly property int cells: 15
        readonly property int cell: 8
        readonly property real imageRatio: screenImage.implicitWidth / Math.max(1, root.width)
        readonly property int pixelX: Math.floor(picker.mouseX * imageRatio)
        readonly property int pixelY: Math.floor(picker.mouseY * imageRatio)
        readonly property string hex: visible
            ? exporter.colorAt(root.screenIndex, picker.mouseX, picker.mouseY) : ""
        visible: root.captureReady && picker.containsMouse && !root.scrolling &&
                 (!document.selected || document.adjustingSelection)
        z: 8
        width: cells * cell + 2
        height: zoom.height + info.height + 3
        x: picker.mouseX + 24 + width <= root.width ? picker.mouseX + 24 : picker.mouseX - 24 - width
        y: picker.mouseY + 24 + height <= root.height ? picker.mouseY + 24 : picker.mouseY - 24 - height
        color: theme.background
        border.color: theme.border
        radius: theme.radius

        Item {
            id: zoom
            x: 1; y: 1
            width: magnifier.cells * magnifier.cell
            height: width
            clip: true
            Image {
                source: magnifier.visible ? screenImage.source : ""
                width: implicitWidth * magnifier.cell
                height: implicitHeight * magnifier.cell
                x: zoom.width / 2 - (magnifier.pixelX + 0.5) * magnifier.cell
                y: zoom.height / 2 - (magnifier.pixelY + 0.5) * magnifier.cell
                smooth: false
                cache: true
            }
            Rectangle { x: 0; y: (zoom.height - height) / 2; width: zoom.width; height: magnifier.cell; color: "#3359bdff" }
            Rectangle { y: 0; x: (zoom.width - width) / 2; height: zoom.height; width: magnifier.cell; color: "#3359bdff" }
            Rectangle {
                anchors.centerIn: parent
                width: magnifier.cell + 2
                height: width
                color: "transparent"
                border.color: "white"
            }
        }
        Column {
            id: info
            x: 6
            y: zoom.height + 2
            width: zoom.width - 10
            topPadding: 3
            bottomPadding: 4
            spacing: 2
            Row {
                spacing: 6
                Rectangle {
                    width: 12; height: 12
                    anchors.verticalCenter: parent.verticalCenter
                    color: magnifier.hex || "transparent"
                    border.color: "#ccffffff"
                }
                Text { text: magnifier.hex; color: theme.foreground; font.pixelSize: 11; font.family: "monospace" }
            }
            Text {
                width: parent.width
                text: "C: copy color"
                color: theme.foreground
                opacity: 0.6
                font.family: "monospace"
                font.pixelSize: 10
                elide: Text.ElideRight
            }
        }
    }

    AnnotationToolbar {
        id: annotationToolbar
        objectName: "annotationToolbar"
        anchors.fill: parent
        z: 10
        editingCanvas: root.canvasOpen
        toolbarVisible: root.canvasOpen ? root.editing : document.selected &&
                        document.toolbarScreen === root.screenIndex && !root.scrolling
        scroll: root.scroll
        scrollPanelVisible: root.scrollHere
        selectionRect: Qt.rect(root.localX, root.localY,
                               document.selection.width, document.selection.height)
        onCommitRequested: if (editor.visible) editor.commitText()
        onFocusRequested: root.forceActiveFocus()
        onScrollRequested: root.scroll.startRequested(document.toolbarScreen)
    }

    // Keyboard focus can be on a different monitor than the selection.
    Connections {
        target: root.scroll
        function onStartRequested(index) {
            if (index !== root.screenIndex || !root.Window.window.visible) return
            scrollHint.message = root.scroll.start(root.Window.window, root.scrollPanelFits)
            if (scrollHint.message) scrollHint.restart()
            else scrollHint.stop()
        }
    }
    Timer {
        id: scrollHint
        property string message
        interval: 2500
    }

    // Shows a size the wheel or [ ] just set, beside the pointer.
    Rectangle {
        id: sizeIndicator
        objectName: "sizeIndicator"
        property real value: 0
        visible: false
        z: 15
        readonly property point pointer: picker.mapToItem(root, picker.mouseX, picker.mouseY)
        x: Math.min(pointer.x + 18, root.width - width - 4)
        y: Math.min(pointer.y + 18, root.height - height - 4)
        width: sizeLabel.implicitWidth + 16
        height: 22
        radius: theme.radius
        color: theme.background
        border.color: theme.border
        Text {
            id: sizeLabel
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: Math.round(sizeIndicator.value) + " px"
            color: theme.foreground
            font.family: "monospace"
            font.pixelSize: 11
        }
        Timer {
            id: sizeIndicatorTimer
            interval: 800
            onTriggered: sizeIndicator.visible = false
        }
        Connections {
            target: document
            function onSizeAdjusted(size) {
                if (!picker.containsMouse)
                    return
                sizeIndicator.value = size
                sizeIndicator.visible = true
                sizeIndicatorTimer.restart()
            }
        }
    }

    Rectangle {
        objectName: "statusPanel"
        visible: statusText.text.length > 0 && !root.scrolling
        z: 20
        anchors.horizontalCenter: parent.horizontalCenter
        y: 8
        width: Math.min(statusText.implicitWidth + 24, root.width - 16)
        height: statusText.implicitHeight + 16
        radius: theme.radius
        color: "#db9d2735"
        Text {
            id: statusText
            objectName: "statusText"
            anchors.centerIn: parent
            width: parent.width - 24
            text: scrollHint.running ? scrollHint.message : exporter.status
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            horizontalAlignment: Qt.application.layoutDirection === Qt.RightToLeft
                                 ? Text.AlignRight : Text.AlignLeft
            color: "white"
        }
    }
}
