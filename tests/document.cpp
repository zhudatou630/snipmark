// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "document.h"

#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

class DocumentTest : public QObject {
  Q_OBJECT
  // Two side-by-side screens and one window on the left one.
  const QRectF m_left{0, 0, 400, 300};
  const QRectF m_right{400, 0, 400, 300};
  const QRectF m_window{50, 50, 100, 80};

  static void drag(Document &document, QPointF from, QPointF to) {
    document.pointerPress(0, from.x(), from.y());
    document.pointerMove(0, (from.x() + to.x()) / 2, (from.y() + to.y()) / 2);
    document.pointerMove(0, to.x(), to.y());
    document.pointerRelease(0, to.x(), to.y());
  }
  void start(Document &document, QRectF selection = {100, 100, 100, 80}) {
    document.reset({m_left, m_right}, {m_window});
    drag(document, selection.topLeft(), selection.bottomRight());
    QVERIFY(document.selected());
    QCOMPARE(document.selection(), selection);
  }

private slots:
  void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
  // Sizes and styles persist; each test starts from the defaults.
  void init() { QSettings().clear(); }

  void hoverAndClickPickTheSmallestRegion() {
    Document document;
    document.reset({m_left, m_right}, {m_window});
    document.pointerMove(0, 60, 60);
    QCOMPARE(document.hovered(), m_window);
    document.pointerMove(1, 10, 10);
    QCOMPARE(document.hovered(), m_right);
    document.pointerPress(0, 60, 60);
    document.pointerRelease(0, 60, 60);
    QVERIFY(document.selected());
    QCOMPARE(document.selection(), m_window);
    QCOMPARE(document.toolbarScreen(), 0);
  }

  void canvasKeepsItsSelection() {
    Document document;
    start(document);
    document.setTool(QStringLiteral("rect"));
    drag(document, {110, 110}, {150, 150});
    document.startCanvas({300, 1000});
    const QRectF canvas(0, 0, 300, 1000);
    QVERIFY(document.selected());
    QCOMPARE(document.selection(), canvas);
    QCOMPARE(document.tool(), QStringLiteral("select"));
    QCOMPARE(document.annotationCount(), 0);
    QVERIFY(!document.canUndo());
    QCOMPARE(document.toolbarScreen(), 0);

    // Neither handles, edges, the inside, the outside nor keys move it.
    drag(document, {300, 1000}, {200, 800});
    drag(document, {2, 500}, {50, 500});
    drag(document, {150, 500}, {200, 600});
    drag(document, {500, 1200}, {600, 1300});
    document.adjustSelectionEdge(Qt::Key_Down, true);
    QCOMPARE(document.selection(), canvas);
    QVERIFY(document.stepBack());
    QVERIFY(document.selected());

    // A mark at the edge draws, moves, resizes and undoes as usual.
    document.setTool(QStringLiteral("rect"));
    drag(document, {0, 0}, {40, 40});
    QCOMPARE(document.annotationCount(), 1);
    document.setTool(QStringLiteral("select"));
    drag(document, {40, 40}, {60, 50});
    QCOMPARE(document.annotations()[0].end, QPointF(60, 50));
    drag(document, {0, 25}, {10, 25});
    QCOMPARE(document.annotations()[0].start, QPointF(10, 0));
    QCOMPARE(document.selection(), canvas);
    document.undo();
    QCOMPARE(document.annotations()[0].start, QPointF(0, 0));
    document.redo();
    document.addText(100, 900, QStringLiteral("hi"));
    QCOMPARE(document.annotationCount(), 2);

    // Right clicks deselect the mark, then never drop the canvas.
    QVERIFY(document.stepBack());
    QCOMPARE(document.selectedMark(), -1);
    QVERIFY(document.stepBack());
    QCOMPARE(document.annotationCount(), 2);
    QCOMPARE(document.selection(), canvas);
    for (int i = 0; i < 4; ++i)
      document.undo();
    QCOMPARE(document.annotationCount(), 0);
    QVERIFY(document.stepBack());
    QCOMPARE(document.selection(), canvas);

    // reset() returns to picking a region.
    document.reset({m_left, m_right}, {m_window});
    QVERIFY(!document.selected());
    QVERIFY(!document.stepBack());
    start(document);
    drag(document, {150, 140}, {160, 140});
    QCOMPARE(document.selection(), QRectF(110, 100, 100, 80));
  }

  void canvasToleranceFollowsTheZoom() {
    Document document;
    QSignalSpy zoomed(&document, &Document::canvasZoomChanged);
    document.setCanvasZoom(0);
    document.setCanvasZoom(qQNaN());
    QCOMPARE(document.canvasZoom(), 1.0);
    QCOMPARE(zoomed.count(), 0);

    document.startCanvas({2000, 20000});
    document.setCanvasZoom(0.1);
    QCOMPARE(zoomed.count(), 1);
    document.setTool(QStringLiteral("rect"));
    // 3 screen pixels is a click, 10 a drag.
    drag(document, {100, 100}, {130, 100});
    QCOMPARE(document.annotationCount(), 0);
    drag(document, {100, 100}, {500, 500});
    QCOMPARE(document.annotationCount(), 1);
    // Marks keep their size; only the slack grows.
    QCOMPARE(document.annotations()[0].size, 3.0);

    // A handle within 8 and a stroke within 6 screen pixels take hold.
    QVERIFY(document.markUnder(0, 570, 570));
    QVERIFY(!document.markUnder(0, 590, 590));
    document.setTool(QStringLiteral("select"));
    document.pointerMove(0, 570, 570);
    QCOMPARE(document.cursorShape(), int(Qt::SizeFDiagCursor));
    QVERIFY(document.stepBack());
    QVERIFY(document.markUnder(0, 45, 300));
    QVERIFY(!document.markUnder(0, 30, 300));
    QVERIFY(!document.markUnder(0, 300, 300));

    // A tiny marker gets slack zoomed out, none at 1x.
    document.setTool(QStringLiteral("marker"));
    drag(document, {1000, 1000}, {1000, 1000});
    QCOMPARE(document.annotationCount(), 2);
    QVERIFY(document.markUnder(0, 1035, 1000));
    document.setCanvasZoom(1);
    QVERIFY(!document.markUnder(0, 1035, 1000));
    QVERIFY(document.markUnder(0, 1010, 1000));

    // At 4x the slack shrinks to screen pixels too, never below the stroke.
    document.setCanvasZoom(4);
    QVERIFY(document.markUnder(0, 98, 300));
    QVERIFY(!document.markUnder(0, 96, 300));
    QVERIFY(document.markUnder(0, 1010, 1000));
    QVERIFY(!document.markUnder(0, 1014, 1000));
    document.setTool(QStringLiteral("select"));
    QVERIFY(document.stepBack());
    // 2 canvas pixels is 8 on screen: a drag that moves the rect.
    drag(document, {100, 300}, {102, 300});
    QCOMPARE(document.annotations()[0].start, QPointF(102, 100));
    // A polyline's close clicks are bends once 2 screen pixels apart.
    document.setTool(QStringLiteral("arrow"));
    drag(document, {1500, 5000}, {1500, 5000});
    drag(document, {1501, 5000}, {1501, 5000});
    drag(document, {1501.2, 5000}, {1501.2, 5000});
    QVERIFY(document.finishPolyline());
    QCOMPARE(document.annotations().last().start, QPointF(1500, 5000));
    QCOMPARE(document.annotations().last().end, QPointF(1501, 5000));

    // A region picked on the desktop ignores the zoom.
    start(document);
    QCOMPARE(document.canvasZoom(), 4.0);
    document.setTool(QStringLiteral("rect"));
    drag(document, {120, 120}, {123, 120});
    QCOMPARE(document.annotationCount(), 0);
    drag(document, {120, 120}, {160, 160});
    QVERIFY(document.markUnder(0, 115, 130));
    QVERIFY(!document.markUnder(0, 113, 130));
  }

  void sizeLabelShowsOnOneScreen() {
    Document document;
    document.reset({m_left, m_right}, {m_window});
    QCOMPARE(document.labelScreen({300, 100, 300, 100}), 0);
    QCOMPARE(document.labelScreen({420, 100, 50, 50}), 1);
    // A window poking off the desktop gets the label where it shows most.
    QCOMPARE(document.labelScreen({-50, 100, 500, 100}), 0);
    QCOMPARE(document.labelScreen({350, -40, 300, 100}), 1);
  }

  void moveStopsAtTheDesktopEdge() {
    Document document;
    start(document);
    drag(document, {150, 140}, {-500, 140});
    QCOMPARE(document.selection(), QRectF(0, 100, 100, 80));
    drag(document, {50, 140}, {2000, 2000});
    QCOMPARE(document.selection(), QRectF(700, 220, 100, 80));
    QCOMPARE(document.toolbarScreen(), 1);
  }

  void clickOnAHandleKeepsTheSelection() {
    Document document;
    start(document);
    // Inside the bottom-right handle's hit area, but off the corner.
    document.pointerPress(0, 210, 190);
    document.pointerRelease(0, 210, 190);
    QCOMPARE(document.selection(), QRectF(100, 100, 100, 80));
    drag(document, {210, 190}, {250, 220});
    QCOMPARE(document.selection(), QRectF(100, 100, 150, 120));
  }

  void undoRedoAndANewMarkDropsRedo() {
    Document document;
    start(document);
    document.setTool("rect");
    drag(document, {110, 110}, {130, 130});
    drag(document, {140, 110}, {160, 130});
    QCOMPARE(document.annotationCount(), 2);
    document.undo();
    QCOMPARE(document.annotationCount(), 1);
    document.redo();
    QCOMPARE(document.annotationCount(), 2);
    QCOMPARE(document.annotations().last().start, QPointF(140, 110));
    document.undo();
    drag(document, {110, 150}, {130, 170});
    document.redo();
    QCOMPARE(document.annotationCount(), 2);
    QCOMPARE(document.annotations().last().start, QPointF(110, 150));
    // A click draws no rect; a redaction needs some area.
    document.pointerPress(0, 120, 120);
    document.pointerRelease(0, 120, 120);
    document.setTool("redact");
    drag(document, {120, 120}, {121, 160});
    QCOMPARE(document.annotationCount(), 2);
  }

  void movingTheSelectionDropsRedo() {
    Document document;
    start(document);
    document.setTool("rect");
    drag(document, {110, 110}, {130, 130});
    QVERIFY(!document.canRedo());
    document.undo();
    QVERIFY(document.canRedo());
    // The toolbar learns of a dropped redo through annotationsChanged.
    document.setTool("select");
    QSignalSpy changed(&document, &Document::annotationsChanged);
    drag(document, {150, 150}, {170, 160});
    QCOMPARE(document.selection(), QRectF(120, 110, 100, 80));
    QVERIFY(!document.canRedo());
    QCOMPARE(changed.count(), 1);
  }

  void markersCountUp() {
    Document document;
    start(document);
    document.setTool("marker");
    for (int i = 0; i < 3; ++i) {
      document.pointerPress(0, 120 + i * 20, 120);
      document.pointerRelease(0, 120 + i * 20, 120);
    }
    QCOMPARE(document.annotationCount(), 3);
    for (int i = 0; i < 3; ++i)
      QCOMPARE(document.annotations()[i].number, i + 1);
    document.undo();
    document.pointerPress(0, 120, 150);
    document.pointerRelease(0, 120, 150);
    QCOMPARE(document.annotations().last().number, 3);
  }

  void penAndMoveNeverCopyMarks() {
    Document document;
    start(document);
    document.setTool("pen");
    document.pointerPress(0, 110, 110);
    for (int i = 1; i <= 50; ++i)
      document.pointerMove(0, 110 + i, 110 + (i % 2) * 3);
    document.pointerRelease(0, 170, 120);
    QCOMPARE(document.annotations().first().points.size(), 52);
    QCOMPARE(document.annotations().first().points.last(), QPointF(170, 120));

    document.setTool("select");
    const Annotation *marks = document.annotations().constData();
    drag(document, {130, 140}, {160, 160});
    QCOMPARE(document.selection(), QRectF(130, 120, 100, 80));
    QCOMPARE(document.annotations().constData(), marks);
    QCOMPARE(document.annotations().first().start + document.annotationOffset(),
             QPointF(140, 130));
    // A mark drawn after the move lands under the pointer.
    document.setTool("rect");
    drag(document, {140, 170}, {160, 190});
    QCOMPARE(document.annotations().last().start + document.annotationOffset(),
             QPointF(140, 170));
  }

  void marksMoveResizeAndUndoStepByStep() {
    Document document;
    start(document);
    document.setTool("rect");
    drag(document, {110, 110}, {150, 150});
    QCOMPARE(document.selectedMark(), 0);
    // Its border moves it with any tool; a press inside the box would draw.
    document.setTool("ellipse");
    drag(document, {150, 120}, {170, 130});
    QCOMPARE(document.annotationCount(), 1);
    const auto box = [&] {
      const Annotation &mark = document.annotations().first();
      return QRectF(mark.start, mark.end).normalized();
    };
    QCOMPARE(box(), QRectF(130, 120, 40, 40));
    drag(document, {170, 160}, {190, 175});
    QCOMPARE(box(), QRectF(130, 120, 60, 55));
    document.undo();
    QCOMPARE(box(), QRectF(130, 120, 40, 40));
    document.undo();
    QCOMPARE(box(), QRectF(110, 110, 40, 40));
    document.redo();
    QCOMPARE(box(), QRectF(130, 120, 40, 40));
    // Empty space deselects and draws a new mark, which is then selected.
    drag(document, {110, 165}, {125, 175});
    QCOMPARE(document.annotationCount(), 2);
    QCOMPARE(document.annotations().last().type, Annotation::Ellipse);
    QCOMPARE(document.selectedMark(), 1);
    // A click on a mark that does not drag it adds no undo step.
    document.undo();
    QCOMPARE(document.annotationCount(), 1);
    document.pointerPress(0, 170, 140);
    document.pointerRelease(0, 170, 140);
    QCOMPARE(document.selectedMark(), 0);
    document.undo();
    QCOMPARE(box(), QRectF(110, 110, 40, 40));
  }

  void arrowEndsDeleteAndCancel() {
    Document document;
    start(document);
    document.setTool("arrow");
    drag(document, {110, 110}, {150, 150});
    drag(document, {150, 150}, {180, 120});
    QCOMPARE(document.annotations().first().start, QPointF(110, 110));
    QCOMPARE(document.annotations().first().end, QPointF(180, 120));
    document.deleteSelectedMark();
    QCOMPARE(document.annotationCount(), 0);
    document.undo();
    QCOMPARE(document.annotations().first().end, QPointF(180, 120));
    // Undo deselects; a press on the line selects it again, and a cancelled
    // drag puts it back without an undo step.
    document.pointerPress(0, 130, 113);
    document.pointerMove(0, 160, 160);
    QCOMPARE(document.annotations().first().start, QPointF(140, 157));
    document.cancelPointerAction();
    QCOMPARE(document.annotations().first().start, QPointF(110, 110));
    document.undo();
    QCOMPARE(document.annotations().first().end, QPointF(150, 150));
  }

  void flatEllipsesHitOnlyNearTheirOutline() {
    Document document;
    start(document);
    document.setTool("ellipse");
    drag(document, {110, 110}, {190, 130});
    drag(document, {110, 140}, {190, 146});
    QCOMPARE(document.annotationCount(), 2);
    QVERIFY(document.stepBack()); // no handles in the way
    QVERIFY(document.markUnder(0, 150, 111));
    QVERIFY(document.markUnder(0, 150, 137));
    // Past a thin ellipse's end, and off a flat one's corner: 8 and 9 px away.
    QVERIFY(!document.markUnder(0, 198, 120));
    QVERIFY(!document.markUnder(0, 105, 135));
  }

  void smallEllipsesCanBePickedAtTheCenter() {
    Document document;
    start(document);
    document.setTool("ellipse");
    drag(document, {110, 110}, {118, 118});
    document.stepBack();
    QVERIFY(document.markUnder(0, 114, 114));
    document.setSize(30);
    drag(document, {140, 120}, {170, 150});
    document.stepBack();
    QVERIFY(document.markUnder(0, 155, 135));
  }

  void colorPicksRecolorTheSelectedMarkAsOneStep() {
    Document document;
    start(document);
    document.setAnnotationColor("#ff0000");
    document.setTool("rect");
    drag(document, {110, 110}, {150, 150});
    document.setAnnotationColor("#00ff00");
    document.setAnnotationColorFromHsv(0.66, 1, 1);
    QCOMPARE(document.annotations().first().color,
             QColor(QColor::fromHsvF(0.66, 1, 1).name()));
    document.undo();
    QCOMPARE(document.annotations().first().color, QColor("#ff0000"));
    QCOMPARE(document.annotationCount(), 1);
    // With nothing selected a pick only sets the next mark's color.
    document.setAnnotationColor("#00ff00");
    QCOMPARE(document.annotations().first().color, QColor("#ff0000"));
  }

  void cursorShowsWhatAPressWouldDo() {
    Document document;
    start(document);
    QCOMPARE(document.cursorShape(), int(Qt::ArrowCursor));
    document.setTool("rect");
    QCOMPARE(document.cursorShape(), int(Qt::CrossCursor));
    drag(document, {110, 110}, {150, 150});
    document.pointerMove(0, 150, 150);
    QCOMPARE(document.cursorShape(), int(Qt::SizeFDiagCursor));
    document.pointerMove(0, 150, 120);
    QCOMPARE(document.cursorShape(), int(Qt::SizeAllCursor));
    document.pointerMove(0, 130, 130);
    QCOMPARE(document.cursorShape(), int(Qt::CrossCursor));
    // The text tool asks first, so a press on a mark moves it.
    QVERIFY(document.markUnder(0, 150, 120));
    QVERIFY(!document.markUnder(0, 130, 130));
    document.addText(160, 165, QStringLiteral("Hi"));
    QVERIFY(document.markUnder(0, 165, 165));
  }

  void wheelSizesTheToolOrTheSelectedMark() {
    Document document;
    start(document);
    document.setTool("rect");
    QCOMPARE(document.toolSize(), 3.0);
    QSignalSpy shown(&document, &Document::sizeAdjusted);
    document.adjustSize(2);
    QCOMPARE(document.toolSize(), 5.0);
    QCOMPARE(shown.last().first().toReal(), 5.0);
    drag(document, {110, 110}, {150, 150});
    QCOMPARE(document.annotations().first().size, 5.0);
    // With the mark selected the wheel sizes it, a run as one undo step.
    document.adjustSize(1);
    document.adjustSize(1);
    QCOMPARE(document.annotations().first().size, 7.0);
    document.undo();
    QCOMPARE(document.annotations().first().size, 5.0);
    document.adjustSize(-100);
    QCOMPARE(document.toolSize(), 1.0);
    // Text keeps its own size, in pixels, and tools without one ignore it.
    document.setTool("text");
    QCOMPARE(document.textSize(), 22.0);
    document.adjustSize(3);
    document.addText(160, 165, QStringLiteral("Hi"));
    QCOMPARE(document.annotations().last().size, 28.0);
    document.setTool("rect");
    QCOMPARE(document.toolSize(), 1.0);
    document.saveSettings();
    Document next;
    QCOMPARE(next.textSize(), 28.0);
  }

  void rightClickBacksOutWithoutLosingMarks() {
    Document document;
    start(document);
    // A region with no marks goes, to pick another.
    QVERIFY(document.stepBack());
    QVERIFY(!document.selected());
    QCOMPARE(document.selection(), QRectF());
    // Before a region, there is nothing to back out of.
    QVERIFY(!document.stepBack());
    start(document);
    document.setTool("arrow");
    document.pointerPress(0, 110, 110);
    document.pointerRelease(0, 110, 110);
    document.pointerPress(0, 150, 120);
    document.pointerRelease(0, 150, 120);
    // A polyline ends, then its selection goes, then nothing more.
    QVERIFY(document.stepBack());
    QCOMPARE(document.annotationCount(), 1);
    QCOMPARE(document.selectedMark(), 0);
    QVERIFY(document.stepBack());
    QCOMPARE(document.selectedMark(), -1);
    QVERIFY(document.stepBack());
    QVERIFY(document.selected());
    QCOMPARE(document.annotationCount(), 1);
  }

  void sliderSetsWhatTheWheelWould() {
    Document document;
    start(document);
    // The select tool has no size to show.
    QCOMPARE(document.size(), 0.0);
    QCOMPARE(document.sizeMaximum(), 0.0);
    document.setTool("text");
    QCOMPARE(document.size(), 22.0);
    QCOMPARE(document.sizeMinimum(), 10.0);
    // Snapped to the text's 2 px steps and kept in range.
    document.setSize(31.2);
    QCOMPARE(document.textSize(), 32.0);
    document.setSize(500);
    QCOMPARE(document.size(), 96.0);
    // A selected mark shows and takes its own size and range.
    document.setTool("rect");
    drag(document, {110, 110}, {150, 150});
    document.setSize(12);
    QCOMPARE(document.annotations().first().size, 12.0);
    QCOMPARE(document.size(), 12.0);
    QCOMPARE(document.sizeMaximum(), 30.0);
    document.undo();
    QCOMPARE(document.size(), 12.0); // the tool kept it
    QCOMPARE(document.annotationCount(), 1);
  }

  void polylineArrowsClickBendByBend() {
    Document document;
    start(document);
    document.setTool("arrow");
    const auto click = [&](QPointF p) {
      document.pointerPress(0, p.x(), p.y());
      document.pointerRelease(0, p.x(), p.y());
    };
    click({110, 110});
    document.pointerMove(0, 150, 120);
    QVERIFY(document.drawing());
    QCOMPARE(document.draft()->end, QPointF(150, 120));
    click({150, 120});
    click({150, 170});
    // A double-click's second click lands on the first; it counts once.
    click({150, 170});
    QVERIFY(document.finishPolyline());
    QVERIFY(!document.drawing());
    QCOMPARE(document.annotationCount(), 1);
    const Annotation arrow = document.annotations().first();
    QCOMPARE(arrow.start, QPointF(110, 110));
    QCOMPARE(arrow.points, QVector<QPointF>{QPointF(150, 120)});
    QCOMPARE(arrow.end, QPointF(150, 170));
    // Its bend has a handle, and a press near any segment grabs it.
    drag(document, {150, 120}, {180, 115});
    QCOMPARE(document.annotations().first().points.first(), QPointF(180, 115));
    QVERIFY(document.markUnder(0, 165, 145));
    // A lone click makes no arrow, and undo drops a polyline under way.
    QVERIFY(!document.finishPolyline());
    click({120, 170});
    QVERIFY(document.finishPolyline());
    QCOMPARE(document.annotationCount(), 1);
    click({120, 170});
    click({130, 175});
    document.undo();
    QVERIFY(!document.drawing());
    QCOMPARE(document.annotationCount(), 1);
  }

  void arrowStylesCycleForNewAndSelectedArrows() {
    Document document;
    start(document);
    document.setTool("arrow");
    QCOMPARE(document.arrowStyle(), int(Annotation::OpenHead));
    document.cycleArrowStyle();
    drag(document, {110, 110}, {150, 150});
    QCOMPARE(document.annotations().first().style, int(Annotation::FilledHead));
    document.cycleArrowStyle();
    document.cycleArrowStyle();
    QCOMPARE(document.annotations().first().style, int(Annotation::NoHead));
    document.undo();
    QCOMPARE(document.annotations().first().style, int(Annotation::FilledHead));
    // Unselected, the tool steps on from its own style, last set to NoHead.
    document.cycleArrowStyle();
    QCOMPARE(document.arrowStyle(), int(Annotation::OpenHead));
  }

  void arrowKeysMoveOneEdge() {
    Document document;
    start(document, {0, 100, 100, 80});
    document.adjustSelectionEdge(Qt::Key_Left, false);
    QCOMPARE(document.selection(), QRectF(0, 100, 100, 80));
    document.adjustSelectionEdge(Qt::Key_Right, false);
    document.adjustSelectionEdge(Qt::Key_Up, true);
    QCOMPARE(document.selection(), QRectF(0, 101, 101, 79));
  }

  void newSelectionDropsMarks() {
    Document document;
    start(document);
    document.setTool("rect");
    drag(document, {110, 110}, {130, 130});
    document.setTool("select");
    drag(document, {130, 140}, {140, 140});
    QCOMPARE(document.annotationOffset(), QPointF(10, 0));
    drag(document, {300, 50}, {350, 90});
    QCOMPARE(document.selection(), QRectF(300, 50, 50, 40));
    QCOMPARE(document.annotationCount(), 0);
    QCOMPARE(document.annotationOffset(), QPointF());
  }
};

// A GUI application, as text marks measure their font.
QTEST_MAIN(DocumentTest)
#include "document.moc"
