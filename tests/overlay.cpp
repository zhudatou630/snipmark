// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

// Draws every kind of mark through the real overlay and checks that what the
// overlay shows is what an export writes.

#include "capture.h"
#include "document.h"
#include "exporter.h"
#include "scrollcapture.h"
#include "theme.h"

#include <LayerShellQt/window.h>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QPainter>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExtensionPlugin>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QSettings>
#include <QWheelEvent>
#include <QScreen>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

Q_IMPORT_QML_PLUGIN(SnipmarkPlugin)

namespace {
class Provider final : public QQuickImageProvider {
public:
  explicit Provider(const Capture *capture)
      : QQuickImageProvider(Image), m_capture(capture) {}
  QImage requestImage(const QString &id, QSize *size, const QSize &) override {
    const QImage image = m_capture->monitors().value(0).image;
    if (size)
      *size = image.size();
    return image;
  }

private:
  const Capture *m_capture;
};

bool write(const QString &path, const QByteArray &data, bool executable = false) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
    return false;
  file.close();
  return !executable ||
         file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

// Channels differing by more than 2, as composition may round.
int mismatches(const QImage &a, const QImage &b) {
  int count = 0;
  for (int y = 0; y < a.height(); ++y)
    for (int x = 0; x < a.width(); ++x) {
      const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
      if (std::abs(qRed(p) - qRed(q)) > 2 || std::abs(qGreen(p) - qGreen(q)) > 2 ||
          std::abs(qBlue(p) - qBlue(q)) > 2)
        ++count;
    }
  return count;
}
} // namespace

// A capture taken through the fake tools, shown in the real overlay.
struct Overlay {
  Capture capture;
  Document document;
  Exporter exporter{&capture, &document};
  ScrollCapture scroll{&capture, &document, &exporter};
  Theme theme;
  QQuickView view;

  void load() {
    QSignalSpy finished(&capture, &Capture::finished);
    capture.start();
    QVERIFY(finished.wait(10000));
    QCOMPARE(finished.first().first().toString(), QString());
    document.reset(capture.screens(), capture.windows());
    scroll.install(*view.engine());
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    QQmlContext *context = view.engine()->rootContext();
    context->setContextProperty("capture", &capture);
    context->setContextProperty("document", &document);
    context->setContextProperty("exporter", &exporter);
    context->setContextProperty("theme", &theme);
    view.engine()->addImageProvider("captures", new Provider(&capture));
    view.setInitialProperties({{"screenIndex", 0}, {"screenRect", QRectF(0, 0, 1000, 700)}});
    view.setSource(QUrl("qrc:/qt/qml/Snipmark/Overlay.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1000, 700);
  }
};

class OverlayTest : public QObject {
  Q_OBJECT
  QTemporaryDir m_dir;

  void drag(QQuickView &view, QPoint from, QPoint to, bool release = true) {
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(&view, (from + to) / 2);
    QTest::mouseMove(&view, to);
    if (release)
      QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, to);
  }

private slots:
  void initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_dir.isValid());
    const QJsonObject monitor{{"name", QGuiApplication::primaryScreen()->name()},
                              {"width", 1000}, {"height", 700}, {"scale", 1},
                              {"x", 0}, {"y", 0}};
    QVERIFY(write(m_dir.filePath("monitors.json"),
                  QJsonDocument(QJsonArray{monitor}).toJson()));
    QImage screen(1000, 700, QImage::Format_RGB32);
    QPainter painter(&screen);
    QLinearGradient gradient(0, 0, 1000, 700);
    gradient.setColorAt(0, Qt::darkCyan);
    gradient.setColorAt(0.5, Qt::yellow);
    gradient.setColorAt(1, Qt::darkMagenta);
    painter.fillRect(screen.rect(), gradient);
    painter.end();
    QVERIFY(screen.save(m_dir.filePath("screen.png")));
    QVERIFY(write(m_dir.filePath("hyprctl"),
                  "#!/bin/sh\n"
                  "if [ \"$2\" = monitors ]; then /usr/bin/cat \"$TEST_DIR/monitors.json\"; "
                  "else printf '[]'; fi\n", true));
    QVERIFY(write(m_dir.filePath("grim"),
                  "#!/bin/sh\n/usr/bin/cat \"$TEST_DIR/screen.png\"\n", true));
    QVERIFY(write(m_dir.filePath("wl-copy"),
                  "#!/bin/sh\n/usr/bin/cat > \"$TEST_DIR/clipboard\"\n", true));
    qputenv("TEST_DIR", QFile::encodeName(m_dir.path()));
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_dir.path()));
    qputenv("PATH", QFile::encodeName(m_dir.path()) + ":/usr/bin");
    qputenv("XDG_SESSION_TYPE", "wayland");
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
    qunsetenv("WAYLAND_DISPLAY");
  }

  void scrollModeExposesOnlyTheSelectionAndCancels() {
    Overlay overlay;
    overlay.load();
    auto &view = overlay.view;
    view.setColor(Qt::transparent);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    drag(view, {100, 100}, {700, 400});
    const QRectF original = overlay.document.selection();
    QQuickView other(view.engine(), nullptr);
    other.setInitialProperties({{"screenIndex", 1}, {"screenRect", QRectF(1000, 0, 1000, 700)}});
    other.setSource(view.source());
    other.show();
    QVERIFY(QTest::qWaitForWindowExposed(&other));
    QTest::keyClick(&other, Qt::Key_L);
    QVERIFY2(overlay.scroll.active(), qPrintable(overlay.exporter.status()));
    // Offscreen Qt has no compositor to honour the exclusive keyboard request.
    view.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&view));
    auto *layer = LayerShellQt::Window::get(&view);
    QCOMPARE(layer->keyboardInteractivity(),
             LayerShellQt::Window::KeyboardInteractivityExclusive);
    QVERIFY(!view.mask().contains({300, 250}));
    QVERIFY(view.mask().contains({50, 50}));
    auto *panel = view.rootObject()->findChild<QQuickItem *>("scrollPanel");
    QVERIFY(panel && panel->isVisible());
    const QImage live = view.grabWindow();
    QCOMPARE(live.pixelColor(300, 250).alpha(), 0);
    // Outward rounding at fractional scale can include a pixel on any side.
    for (QPoint edge : {QPoint(99, 250), QPoint(700, 250), QPoint(300, 99),
                        QPoint(300, 400)})
      QCOMPARE(live.pixelColor(edge).alpha(), 0);
    QVERIFY(live.pixelColor(50, 50).alpha() > 0);
    QSignalSpy done(&overlay.exporter, &Exporter::done);
    QTest::keyClick(&view, Qt::Key_Escape);
    QCOMPARE(done.count(), 1);
    // App::becomeIdle normally handles this cleanup on done().
    overlay.scroll.cancel();
    QVERIFY(!overlay.scroll.active());
    QVERIFY(!panel->isVisible());
    QVERIFY(view.mask().isEmpty());
    QCOMPARE(layer->keyboardInteractivity(),
             LayerShellQt::Window::KeyboardInteractivityOnDemand);
    QCOMPARE(overlay.document.selection(), original);
    overlay.document.addText(200, 200, QStringLiteral("test"));
    QTest::keyClick(&view, Qt::Key_L);
    QVERIFY(!overlay.scroll.active());
    auto *status = view.rootObject()->findChild<QQuickItem *>("statusPanel");
    QVERIFY(status && status->isVisible());
    QVERIFY(overlay.exporter.status().isEmpty());
    QTRY_VERIFY(!status->isVisible());
    QCOMPARE(overlay.document.annotationCount(), 1);
  }

  void copyColorWhileAdjustingSelection() {
    Overlay overlay;
    overlay.load();
    auto &view = overlay.view;
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *lens = view.rootObject()->findChild<QQuickItem *>("magnifier");
    QVERIFY(lens);
    drag(view, {100, 100}, {700, 400});
    QVERIFY(!lens->isVisible());
    drag(view, {300, 200}, {350, 230}, false);
    QVERIFY(lens->isVisible());
    QCOMPARE(lens->property("hex").toString(), overlay.exporter.colorAt(0, 350, 230));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, {350, 230});
    QVERIFY(!lens->isVisible());

    drag(view, {750, 430}, {800, 480}, false);
    QVERIFY(lens->isVisible());
    QSignalSpy done(&overlay.exporter, &Exporter::done);
    QTest::keyClick(&view, Qt::Key_C);
    QTRY_COMPARE(done.count(), 1);
    QFile clipboard(m_dir.filePath("clipboard"));
    QVERIFY(clipboard.open(QIODevice::ReadOnly));
    QCOMPARE(clipboard.readAll(), overlay.exporter.colorAt(0, 800, 480).toUtf8());
    clipboard.close();
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, {800, 480});
    QVERIFY(!lens->isVisible());
    QTest::keyClick(&view, Qt::Key_C);
    QTRY_COMPARE(done.count(), 2);
    QVERIFY(!QImage(clipboard.fileName()).isNull());
  }

  void editScrolledCanvas() {
    Overlay overlay;
    overlay.load();
    auto &view = overlay.view;
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QImage page(1200, 4000, QImage::Format_RGB32);
    page.fill(Qt::white);
    const QRectF placement(50, 80, 600, 2000);
    overlay.exporter.startCanvas(page, placement, 0);
    auto *sheet = view.rootObject()->findChild<QQuickItem *>("canvasSheet");
    QVERIFY(sheet && sheet->isVisible());
    QCOMPARE(sheet->size(), placement.size());
    QCOMPARE(overlay.exporter.renderedImage(), page);
    QTest::keyClick(&view, Qt::Key_L);
    QVERIFY(!overlay.scroll.active());
    const auto wheel = [&](int delta, Qt::KeyboardModifiers mods) {
      QWheelEvent event({500, 300}, {500, 300}, {}, {0, delta}, Qt::NoButton,
                        mods, Qt::NoScrollPhase, false);
      QGuiApplication::sendEvent(&view, &event);
    };
    wheel(-120, Qt::NoModifier);
    QVERIFY(sheet->y() < 0);
    wheel(120, Qt::ControlModifier);
    QVERIFY(sheet->scale() > 1);
    QCOMPARE(overlay.document.canvasZoom(), sheet->scale());
    const QPointF center = sheet->mapFromScene({500, 300});
    QTest::keyClick(&view, Qt::Key_G);
    drag(view, {450, 250}, {550, 350});
    QCOMPARE(overlay.document.annotationCount(), 1);
    const QImage marked = overlay.exporter.renderedImage();
    QCOMPARE(marked.size(), page.size());
    QVERIFY(marked.pixelColor((center * 2).toPoint()) != QColor(Qt::white));
    QCOMPARE(marked.pixelColor(50, 50), QColor(Qt::white));
    QTRY_COMPARE(view.grabWindow().pixelColor(500, 300), marked.pixelColor((center * 2).toPoint()));
    QSignalSpy pin(&overlay.exporter, &Exporter::pinRequested);
    QTest::keyClick(&view, Qt::Key_P);
    QCOMPARE(pin.count(), 1);
    QCOMPARE(pin.first()[0].value<QImage>(), marked);
    QCOMPARE(pin.first()[1].toRectF(), placement);
    QTest::keyClick(&view, Qt::Key_Z);
    QCOMPARE(overlay.exporter.renderedImage(), page);
    // The global sheet must never cut a selection hole into another screen.
    view.rootObject()->setProperty("screenIndex", 1);
    QCOMPARE(view.rootObject()->property("holeRight").toReal(), 0.0);
    QVERIFY(!sheet->isVisible());
    view.rootObject()->setProperty("screenIndex", 0);
    QCOMPARE(overlay.document.canvasZoom(), 1.0);
    overlay.exporter.clearCanvas();
    overlay.document.reset(overlay.capture.screens());
    QVERIFY(!sheet->isVisible());
    drag(view, {100, 100}, {700, 400});
    QCOMPARE(overlay.document.selection(), QRectF(100, 100, 600, 300));
  }

  void previewMatchesExport() {
    Overlay overlay;
    overlay.load();
    Document &document = overlay.document;
    Exporter &exporter = overlay.exporter;
    QQuickView &view = overlay.view;
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));

    drag(view, {100, 100}, {700, 400});
    QVERIFY(document.selected());
    const auto tool = [&](Qt::Key key, QPoint from, QPoint to) {
      QTest::keyClick(&view, key);
      drag(view, from, to);
    };
    tool(Qt::Key_R, {150, 150}, {300, 250});
    tool(Qt::Key_E, {320, 150}, {450, 250});
    tool(Qt::Key_A, {500, 150}, {650, 250});
    QTest::keyClick(&view, Qt::Key_D);
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, {150, 300});
    for (const QPoint point : {QPoint(170, 320), QPoint(200, 305), QPoint(230, 345)})
      QTest::mouseMove(&view, point);
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, {260, 330});
    tool(Qt::Key_B, {600, 330}, {600, 330});
    document.addText(470, 280, QStringLiteral("Hi\nthere"));
    // Added after the text and the marker, yet drawn beneath them.
    tool(Qt::Key_G, {440, 260}, {620, 370});
    QCOMPARE(document.annotations().size(), 7);

    // The draft layer shows a mark being drawn as it will be exported.
    QTest::keyClick(&view, Qt::Key_R);
    drag(view, {350, 280}, {420, 380}, false);
    const QImage drafting = view.grabWindow();
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, {420, 380});
    QCOMPARE(document.annotations().size(), 8);

    // A click on empty space drops the new mark's selection outline, which
    // only the overlay shows.
    const auto deselect = [&](QPoint empty) {
      QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, empty);
      QCOMPARE(document.selectedMark(), -1);
    };
    deselect({680, 120});
    // Away from the selection's border and handles.
    const auto mismatched = [&](const QImage &preview) {
      const QRect inside =
          document.selection().toRect().adjusted(20, 20, -20, -20);
      const QImage exported = exporter.renderedImage().copy(
          inside.translated(-document.selection().topLeft().toPoint()));
      return exported.isNull() ? -1 : mismatches(preview.copy(inside), exported);
    };
    QCOMPARE(mismatched(view.grabWindow()), 0);
    QCOMPARE(mismatched(drafting), 0);

    // Marks move with the selection, and new ones land where they are drawn.
    QTest::keyClick(&view, Qt::Key_V);
    drag(view, {680, 120}, {730, 150});
    QCOMPARE(document.selection(), QRectF(150, 130, 600, 300));
    tool(Qt::Key_R, {160, 290}, {190, 320});
    QCOMPARE(exporter.renderedImage().pixelColor(10, 175), QColor("#ff4b55"));
    deselect({720, 150});
    QCOMPARE(mismatched(view.grabWindow()), 0);

    // A mark's border drags it; the preview follows and still matches.
    const QRectF moved = QRectF(document.annotations()[0].start,
                                document.annotations()[0].end).normalized();
    drag(view, {275, 180}, {295, 190});
    QCOMPARE(QRectF(document.annotations()[0].start, document.annotations()[0].end)
                 .normalized(), moved.translated(20, 10));
    deselect({720, 150});
    QCOMPARE(mismatched(view.grabWindow()), 0);
    document.undo();

    // Undo while a redaction is dragged removes the mark from the preview at once.
    QTest::keyClick(&view, Qt::Key_G);
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, {680, 150});
    QTest::mouseMove(&view, {720, 180});
    view.grabWindow();
    document.undo();
    document.pointerMove(0, 740, 200);
    const QRect undone(158, 288, 36, 36);
    QCOMPARE(mismatches(view.grabWindow().copy(undone),
                        exporter.renderedImage().copy(undone.translated(-150, -130))),
             0);
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, {740, 200});
  }

  // With nothing drawn, moving the selection repaints no marks layer.
  void emptyMarksLayerHasNoArea() {
    Overlay overlay;
    overlay.load();
    Document &document = overlay.document;
    QQuickView &view = overlay.view;
    document.pointerPress(0, 100, 100);
    document.pointerMove(0, 700, 400);
    document.pointerRelease(0, 700, 400);
    QVERIFY(document.selected());
    auto *marks = view.rootObject()->findChild<QQuickItem *>("marks");
    QVERIFY(marks);
    QCOMPARE(marks->width(), 0);
    // A redaction being drawn is the draft layer's; once added, it is a mark.
    document.setTool("redact");
    document.pointerPress(0, 200, 200);
    document.pointerMove(0, 300, 300);
    QCOMPARE(marks->width(), 0);
    document.pointerRelease(0, 300, 300);
    QVERIFY(marks->width() >= 100 && marks->width() < document.selection().width());
    QVERIFY(marks->height() >= 100 && marks->height() < document.selection().height());
  }

  void wheelPolylineAndArrowStyles() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    QSettings().clear();
    Overlay overlay;
    overlay.load();
    Document &document = overlay.document;
    QQuickView &view = overlay.view;
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    drag(view, {100, 100}, {700, 400});
    QTest::keyClick(&view, Qt::Key_A);
    QTest::mouseMove(&view, {400, 300});
    // On a laptop Qt types the seat's one pointer a touchpad, mouse included.
    const QPointingDevice touchpad("touchpad", 42, QInputDevice::DeviceType::TouchPad,
                                   QPointingDevice::PointerType::Finger,
                                   QInputDevice::Capability::Position |
                                       QInputDevice::Capability::Scroll,
                                   1, 0);
    const auto wheel = [&](int delta) {
      QWheelEvent event(QPointF(400, 300), QPointF(400, 300), {}, {0, delta},
                        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false,
                        Qt::MouseEventNotSynthesized, &touchpad);
      QGuiApplication::sendEvent(&view, &event);
    };
    // Touchpad steps add up to a notch.
    wheel(60);
    QCOMPARE(document.toolSize(), 3.0);
    wheel(60);
    wheel(120);
    QCOMPARE(document.toolSize(), 5.0);
    auto *indicator = view.rootObject()->findChild<QQuickItem *>("sizeIndicator");
    QVERIFY(indicator);
    QVERIFY(indicator->isVisible());
    // A half notch left over does not carry into the next capture.
    wheel(60);
    QVERIFY(QMetaObject::invokeMethod(view.rootObject(), "resetForCapture"));
    wheel(60);
    QCOMPARE(document.toolSize(), 5.0);

    // Clicks bend a polyline arrow; right-click ends it and stays in the capture.
    QSignalSpy done(&overlay.exporter, &Exporter::done);
    for (const QPoint point : {QPoint(150, 150), QPoint(250, 180), QPoint(300, 260)})
      QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, {300, 260});
    QCOMPARE(done.count(), 0);
    QCOMPARE(document.annotationCount(), 1);
    QCOMPARE(document.annotations().first().points.size(), 1);
    QCOMPARE(document.annotations().first().size, 5.0);

    // A again restyles the arrow just drawn, still selected, and the next
    // ones; each style draws the same in the overlay and the export.
    for (int i = 0; i < 4; ++i) {
      QTest::keyClick(&view, Qt::Key_A);
      drag(view, {350 + i * 80, 150}, {400 + i * 80, 300});
    }
    QList<int> styles;
    for (const Annotation &arrow : document.annotations())
      styles.append(arrow.style);
    QCOMPARE(styles, (QList<int>{Annotation::FilledHead, Annotation::BothHeads,
                                 Annotation::NoHead, Annotation::OpenHead,
                                 Annotation::OpenHead}));
    // A click on empty space drops the outline only the overlay shows.
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, {680, 380});
    QCOMPARE(document.selectedMark(), -1);
    QVERIFY(document.finishPolyline());
    const QRect inside = document.selection().toRect().adjusted(20, 20, -20, -20);
    QCOMPARE(mismatches(view.grabWindow().copy(inside),
                        overlay.exporter.renderedImage().copy(
                            inside.translated(-document.selection().topLeft().toPoint()))),
             0);
    // With marks drawn, right-click never closes the capture.
    QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, {680, 380});
    QCOMPARE(done.count(), 0);
    QCOMPARE(document.annotationCount(), 5);
  }
};

int main(int argc, char **argv) {
  QGuiApplication app(argc, argv);
  OverlayTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "overlay.moc"
