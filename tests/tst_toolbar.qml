// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

import QtQuick
import QtQuick.Window
import QtTest
import "../qml" as Snipmark

TestCase {
    id: testCase
    name: "Toolbar"
    width: 1280
    height: 720
    when: windowShown
    visible: true
    Keys.onPressed: event => toolbar.handleShortcut(event)

    QtObject {
        id: document
        property bool selected: true
        property string annotationColor: "#ff4b55"
        property string tool: "select"
        property int undoCount: 0
        property int redoCount: 0
        property bool canUndo: false
        property int arrowStyle: 0
        property int sizeSteps: 0
        property real size: 3
        property real sizeMinimum: 1
        property real sizeMaximum: 30
        function setSize(value) { size = Math.round(value) }
        function cycleArrowStyle() { arrowStyle = (arrowStyle + 1) % 4 }
        function adjustSize(notches) { sizeSteps += notches }
        property bool canRedo: false
        property int deleteCount: 0
        function deleteSelectedMark() { deleteCount++ }
        function saveSettings() {}
        function setAnnotationColorFromHsv(h, s, v) { annotationColor = "#ff9d42" }
        function adjustSelectionEdge(key, shrink) {}
        property int polylineFinishes: 0
        function finishPolyline() { polylineFinishes++; return false }
        function undo() { undoCount++ }
        function redo() { redoCount++ }
    }
    QtObject {
        id: exporter
        property int pinCount: 0
        property int copyCount: 0
        function pin() { pinCount++ }
        function copy() { copyCount++ }
        function save() {}
    }
    QtObject {
        id: scrollMock
        property bool active: true
        property bool ready: false
        property int screenIndex: 0
        property int imageWidth: 0
        property int imageHeight: 0
        property string status: ""
        property int revision: 0
        property int copyCount: 0
        property int saveCount: 0
        property int cancelCount: 0
        property int editCount: 0
        function edit() { editCount++ }
        property int pinCount: 0
        function pin() { pinCount++ }
        function copy() { copyCount++ }
        function save() { saveCount++ }
        function cancel() { cancelCount++ }
    }
    SignalSpy {
        id: scrollSpy
        target: toolbar
        signalName: "scrollRequested"
    }
    QtObject {
        id: theme
        property color background: "#ffffff"
        property color foreground: "#26313d"
        property color border: "#d0d5db"
        property color selected: "#dde2e8"
        property color selectedText: "#26313d"
        property int radius: 0
        property real hoverAlpha: 0.08
    }
    // Stands in for the overlay's drawing area beneath the toolbar.
    MouseArea {
        id: canvas
        property int presses: 0
        anchors.fill: parent
        onPressed: presses++
    }
    Snipmark.AnnotationToolbar {
        id: toolbar
        anchors.fill: parent
        selectionRect: Qt.rect(40, 100, 1100, 300)
    }
    Component {
        id: toolbarComponent
        Snipmark.AnnotationToolbar {}
    }
    TextEdit {
        id: annotationInput
        visible: false
        width: 300
        height: 40
    }

    function visualItem(item, name) {
        if (item.objectName === name) return item
        for (let child of item.children) {
            let found = visualItem(child, name)
            if (found) return found
        }
        return null
    }
    function initTestCase() {
        Window.window.width = 1280
        Window.window.height = 720
        wait(30)
    }
    function init() {
        document.selected = true
        document.tool = "select"
        exporter.pinCount = 0
        exporter.copyCount = 0
        document.undoCount = 0
        document.redoCount = 0
        document.polylineFinishes = 0
        canvas.presses = 0
        scrollSpy.clear()
        toolbar.colorPanelVisible = false
        annotationInput.visible = false
        annotationInput.text = ""
        testCase.forceActiveFocus()
        wait(20)
    }

    function test_tool_keys() {
        for (let tool of [{key: Qt.Key_R, name: "rect"}, {key: Qt.Key_E, name: "ellipse"},
                          {key: Qt.Key_A, name: "arrow"}, {key: Qt.Key_D, name: "pen"},
                          {key: Qt.Key_T, name: "text"}, {key: Qt.Key_G, name: "redact"},
                          {key: Qt.Key_B, name: "marker"}, {key: Qt.Key_V, name: "select"}]) {
            keyClick(tool.key)
            compare(document.tool, tool.name)
        }
        // A again steps through the arrow styles, and [ ] change the size.
        keyClick(Qt.Key_A)
        compare(document.tool, "arrow")
        keyClick(Qt.Key_A)
        compare(document.arrowStyle, 1)
        keyClick(Qt.Key_BracketRight)
        keyClick(Qt.Key_BracketRight)
        keyClick(Qt.Key_BracketLeft)
        compare(document.sizeSteps, 1)
        keyClick(Qt.Key_V)
        // Modified letters are not tool shortcuts.
        keyClick(Qt.Key_A, Qt.ControlModifier)
        keyClick(Qt.Key_R, Qt.ShiftModifier)
        compare(document.tool, "select")
    }

    function test_standard_shortcuts() {
        keyClick(Qt.Key_Z, Qt.ControlModifier)
        keyClick(Qt.Key_Z)
        compare(document.undoCount, 2)
        keyClick(Qt.Key_Y, Qt.ControlModifier)
        keyClick(Qt.Key_Z, Qt.ControlModifier | Qt.ShiftModifier)
        keyClick(Qt.Key_X)
        compare(document.redoCount, 3)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_C, Qt.ControlModifier)
        compare(exporter.copyCount, 2)
    }

    function test_pin_button_and_shortcut() {
        const button = visualItem(toolbar, "tool_pin")
        const copy = visualItem(toolbar, "tool_copy")
        verify(button.x + button.width <= copy.x)
        mouseClick(button, button.width / 2, button.height / 2)
        compare(exporter.pinCount, 1)
        testCase.forceActiveFocus()
        keyClick(Qt.Key_P)
        keyClick(Qt.Key_T, Qt.ControlModifier)
        compare(exporter.pinCount, 3)
        keyClick(Qt.Key_P, Qt.ShiftModifier)
        compare(exporter.pinCount, 3)
        document.selected = false
        keyClick(Qt.Key_P)
        compare(exporter.pinCount, 3)
        annotationInput.visible = true
        annotationInput.forceActiveFocus()
        keyClick(Qt.Key_P)
        compare(annotationInput.text, "p")
        compare(exporter.pinCount, 3)
    }

    function test_gaps_and_disabled_buttons_block_clicks() {
        const undo = visualItem(toolbar, "tool_undo")
        verify(!undo.enabled)
        mouseClick(undo, undo.width - 4, undo.height / 2)
        // The divider gap before the group.
        mouseClick(undo, 2, undo.height / 2)
        compare(canvas.presses, 0)
        compare(document.undoCount, 0)
    }

    function test_only_exports_finish_polyline() {
        document.canUndo = true
        document.canRedo = true
        for (let name of ["undo", "redo", "rect", "colorButton"]) {
            const button = visualItem(toolbar, name === "colorButton" ? name : "tool_" + name)
            mouseClick(button, button.width - 4, button.height / 2)
        }
        toolbar.colorPanelVisible = false
        testCase.forceActiveFocus()
        keyClick(Qt.Key_Z)
        keyClick(Qt.Key_X)
        compare(document.undoCount, 2)
        compare(document.redoCount, 2)
        compare(document.polylineFinishes, 0)
        const copy = visualItem(toolbar, "tool_copy")
        mouseClick(copy, copy.width / 2, copy.height / 2)
        testCase.forceActiveFocus()
        keyClick(Qt.Key_S)
        compare(document.polylineFinishes, 2)
        document.canUndo = false
        document.canRedo = false
    }

    function test_palette() {
        let color = visualItem(toolbar, "colorButton")
        mouseClick(color, color.width / 2, color.height / 2)
        tryCompare(toolbar, "colorPanelVisible", true)
        // A tool key closes the palette and still switches the tool.
        keyClick(Qt.Key_R)
        compare(document.tool, "rect")
        compare(toolbar.colorPanelVisible, false)
        keyClick(Qt.Key_Q)
        compare(toolbar.colorPanelVisible, true)
        keyClick(Qt.Key_Q)
        compare(toolbar.colorPanelVisible, false)
    }

    function test_icons_only_with_keys_in_tooltips() {
        // Grouped by dividers, the primary copy last, and no key letters on buttons.
        const order = ["select", "rect", "ellipse", "arrow", "pen", "text", "redact",
                       "marker", "undo", "redo", "pin", "scroll", "save", "copy"]
        for (let i = 1; i < order.length; ++i)
            verify(visualItem(toolbar, "tool_" + order[i - 1]).x <
                   visualItem(toolbar, "tool_" + order[i]).x)
        verify(visualItem(toolbar, "toolLabel_rect") === null)
        verify(visualItem(toolbar, "toolbar").width < 490)
        const rect = visualItem(toolbar, "tool_rect")
        mouseMove(rect, rect.width / 2, rect.height / 2)
        tryCompare(toolbar, "toolbarTooltipVisible", true)
        compare(toolbar.toolbarTooltipKey, "R")
        verify(visualItem(toolbar, "tooltipKey").visible)
    }

    function test_history_buttons_follow_document() {
        const undo = visualItem(toolbar, "tool_undo")
        const redo = visualItem(toolbar, "tool_redo")
        verify(!undo.enabled)
        verify(!redo.enabled)
        document.canUndo = true
        document.canRedo = true
        verify(undo.enabled)
        verify(redo.enabled)
        mouseClick(undo, undo.width - 4, undo.height / 2)
        compare(document.undoCount, 1)
        document.canUndo = false
        document.canRedo = false
        // Delete and Backspace remove the selected mark.
        testCase.forceActiveFocus()
        keyClick(Qt.Key_Delete)
        keyClick(Qt.Key_Backspace)
        compare(document.deleteCount, 2)
    }

    function test_color_and_size_share_one_button() {
        const button = visualItem(toolbar, "colorButton")
        verify(visualItem(toolbar, "tool_size") === null)
        verify(button.width > visualItem(toolbar, "tool_rect").width)
        // Its size half opens the palette like its color half.
        mouseClick(button, button.width - 6, button.height / 2)
        tryCompare(toolbar, "colorPanelVisible", true)
        // The slider spans the range: its middle is about 15 of 1 to 30.
        const slider = visualItem(toolbar, "sizeSlider")
        verify(slider.visible)
        mouseClick(slider, slider.width / 2, slider.height / 2)
        compare(document.size, 16)
        mouseClick(slider, slider.width - 1, slider.height / 2)
        compare(document.size, 30)
        toolbar.colorPanelVisible = false
        document.size = 3
    }

    function test_palette_fits_short_screen() {
        const short = createTemporaryObject(toolbarComponent, testCase, {
            width: 1280, height: 300, selectionRect: Qt.rect(40, 40, 600, 60)
        })
        short.colorPanelVisible = true
        const panel = visualItem(short, "colorPanel")
        verify(panel.y >= 0)
        verify(panel.y + panel.height <= short.height)
    }

    function test_scroll_button_and_shortcut() {
        const button = visualItem(toolbar, "tool_scroll")
        mouseClick(button, button.width / 2, button.height / 2)
        compare(scrollSpy.count, 1)
        testCase.forceActiveFocus()
        keyClick(Qt.Key_L)
        compare(scrollSpy.count, 2)
        keyClick(Qt.Key_L, Qt.ShiftModifier)
        document.selected = false
        keyClick(Qt.Key_L)
        compare(scrollSpy.count, 2)
        // Without scrollCapture there is no panel.
        verify(!visualItem(toolbar, "scrollPanel").visible)
    }

    function test_scroll_panel_stays_outside_selection() {
        const cases = [
            {selection: Qt.rect(100, 100, 400, 300), side: "right", fits: true},
            {selection: Qt.rect(700, 100, 500, 300), side: "left", fits: true},
            {selection: Qt.rect(100, 20, 1100, 150), side: "below", fits: true},
            {selection: Qt.rect(100, 540, 1100, 150), side: "above", fits: true},
            {selection: Qt.rect(0, 180, 1280, 540), side: "above", fits: true},
            {selection: Qt.rect(100, 100, 1100, 500), fits: false}
        ]
        for (const c of cases) {
            const t = createTemporaryObject(toolbarComponent, testCase, {
                width: 1280, height: 720, selectionRect: c.selection,
                scroll: scrollMock, scrollPanelVisible: true
            })
            compare(t.scrollPanelFits, c.fits)
            if (!c.fits) continue
            const s = c.selection, p = visualItem(t, "scrollPanel")
            verify(p.visible)
            verify(p.x >= 8 && p.y >= 8 && p.x + p.width <= 1272 && p.y + p.height <= 712)
            const side = p.x >= s.x + s.width ? "right" : p.x + p.width <= s.x ? "left"
                       : p.y >= s.y + s.height ? "below" : p.y + p.height <= s.y ? "above" : ""
            compare(side, c.side)
        }
    }

    function test_scroll_panel_actions() {
        const t = createTemporaryObject(toolbarComponent, testCase, {
            width: 1280, height: 720, selectionRect: Qt.rect(100, 100, 400, 300),
            scroll: scrollMock, scrollPanelVisible: true
        })
        const status = visualItem(t, "scrollStatus")
        const preview = visualItem(t, "scrollPreview")
        const panel = visualItem(t, "scrollPanel")
        const bottom = panel.y + panel.height
        verify(!status.visible)
        compare(preview.height, 120)
        scrollMock.status = "Scroll back slowly"
        verify(status.visible)
        compare(panel.y + panel.height, bottom)
        scrollMock.status = ""
        compare(preview.height, 120)
        const copy = visualItem(t, "scroll_copy")
        const cancel = visualItem(t, "scroll_cancel")
        waitForRendering(t)
        mouseMove(cancel, cancel.width / 2, cancel.height / 2)
        tryCompare(t, "toolbarTooltipVisible", true, 1200)
        compare(t.toolbarTooltipKey, "")
        compare(t.toolbarTooltipText, "Back to selection")
        // Nothing to export until a frame is ready; cancel always works.
        mouseClick(copy, copy.width / 2, copy.height / 2)
        mouseClick(cancel, cancel.width / 2, cancel.height / 2)
        compare(scrollMock.copyCount, 0)
        compare(scrollMock.cancelCount, 1)
        scrollMock.imageWidth = 920
        scrollMock.imageHeight = 300
        scrollMock.ready = true
        verify(preview.width > 160)
        compare(preview.height, Math.round(preview.width * 300 / 920))
        compare(panel.y + panel.height, bottom)
        scrollMock.imageWidth = 400
        scrollMock.imageHeight = 1800
        compare(preview.height, 360)
        compare(panel.y + panel.height, bottom)
        scrollMock.status = "Scroll back slowly"
        verify(preview.height < 360)
        scrollMock.status = ""
        waitForRendering(t)
        compare(visualItem(t, "scrollSize").text, "400 × 1800")
        mouseClick(copy, copy.width / 2, copy.height / 2)
        const save = visualItem(t, "scroll_save")
        const mainCopy = visualItem(toolbar, "tool_copy")
        const mainSave = visualItem(toolbar, "tool_save")
        const pin = visualItem(t, "scroll_pin")
        const edit = visualItem(t, "scroll_edit")
        compare(edit.x - cancel.x, mainCopy.x - mainSave.x)
        compare(pin.x - edit.x, mainCopy.x - mainSave.x)
        mouseClick(edit, edit.width / 2, edit.height / 2)
        compare(scrollMock.editCount, 1)
        compare(save.x - pin.x, mainCopy.x - mainSave.x)
        mouseClick(pin, pin.width / 2, pin.height / 2)
        compare(scrollMock.pinCount, 1)
        compare(copy.x - save.x, mainCopy.x - mainSave.x)
        const bar = visualItem(toolbar, "toolbar")
        compare(panel.height - copy.mapToItem(panel, 0, copy.height).y,
                bar.height - mainCopy.mapToItem(bar, 0, mainCopy.height).y)
        compare(copy.modelData.icon, mainCopy.modelData.icon)
        compare(save.modelData.icon, mainSave.modelData.icon)
        mouseClick(save, save.width / 2, save.height / 2)
        compare(scrollMock.copyCount, 1)
        compare(scrollMock.saveCount, 1)
        scrollMock.ready = false
        scrollMock.status = ""
    }

    // A process kept alive by pins reuses the toolbar, so nothing may stay
    // open into the next capture.
    function test_close_popups_for_next_capture() {
        let color = visualItem(toolbar, "colorButton")
        mouseClick(color, color.width / 2, color.height / 2)
        tryCompare(toolbar, "colorPanelVisible", true)
        toolbar.showToolbarTooltip("hint", color)
        toolbar.closePopups()
        compare(toolbar.colorPanelVisible, false)
        wait(500)
        compare(toolbar.toolbarTooltipVisible, false)
    }
}
