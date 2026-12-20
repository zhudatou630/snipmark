// SPDX-License-Identifier: GPL-3.0-only

#include "pinnedimages.h"
#include "pinnedwindows.h"
#include "theme.h"

#include <QAbstractItemModelTester>
#include <QFile>
#include <QProcess>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <memory>

class PinnedImagesTest : public QObject {
  Q_OBJECT
  static QImage sample() {
    QImage image(320, 200, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    return image;
  }
  static QQuickItem *findItem(QQuickItem *parent, const QString &name) {
    for (QQuickItem *child : parent->childItems()) {
      if (child->objectName() == name)
        return child;
      if (QQuickItem *found = findItem(child, name))
        return found;
    }
    return nullptr;
  }
  QTemporaryDir m_dir;

private slots:
  // A slow fake wl-copy stores what it gets and exits with $WL_COPY_EXIT.
  void initTestCase() {
    QVERIFY(m_dir.isValid());
    QFile script(m_dir.filePath("wl-copy"));
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\nsleep 0.2\ncat > \"$TEST_DIR/clip.png\"\n"
                 "exit \"${WL_COPY_EXIT:-0}\"\n");
    script.close();
    QVERIFY(script.setPermissions(script.permissions() | QFile::ExeOwner));
    qputenv("TEST_DIR", QFile::encodeName(m_dir.path()));
    qputenv("PATH", QFile::encodeName(m_dir.path()) + ':' + qgetenv("PATH"));
  }

  void destructorWaitsForCopyAfterLastPinCloses() {
    qputenv("WL_COPY_EXIT", "0");
    QFile::remove(m_dir.filePath("clip.png"));
    auto pins = std::make_unique<PinnedImages>();
    QSignalSpy copied(pins.get(), &PinnedImages::copied);
    pins->copy(42);
    const int id = pins->add(sample(), QRectF(0, 0, 160, 100));
    pins->copy(id);
    pins->close(id);
    QCOMPARE(pins->count(), 0);
    pins.reset();
    QCOMPARE(QImage(m_dir.filePath("clip.png")).size(), QSize(320, 200));
    QCOMPARE(copied.count(), 1);
    QCOMPARE(copied.first(), (QVariantList{id, true}));
  }

  void qmlShowsCheckOnlyAfterSuccessfulCopy() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    PinnedImages pins;
    Theme theme;
    QQuickView view;
    view.engine()->rootContext()->setContextProperty("theme", &theme);
    PinnedWindows resources(view.engine(), &pins);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(PIN_OVERLAY)));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.rootObject()->setProperty("screenRect", QRectF(0, 0, 640, 480));
    const int id = pins.add(sample(), QRectF(40, 40, 160, 100));
    QQuickItem *button = nullptr;
    QTRY_VERIFY((button = findItem(view.rootObject(),
                                   QStringLiteral("pinCopy_%1").arg(id))));
    const QString idle = button->property("glyph").toString();

    qputenv("WL_COPY_EXIT", "1");
    QVERIFY(QMetaObject::invokeMethod(button, "activated"));
    QCOMPARE(button->property("glyph").toString(), idle);
    // copied() is queued to QML before the thread's deleteLater().
    QTRY_VERIFY(pins.findChildren<QThread *>().isEmpty());
    QCOMPARE(button->property("glyph").toString(), idle);

    qputenv("WL_COPY_EXIT", "0");
    QVERIFY(QMetaObject::invokeMethod(button, "activated"));
    QCOMPARE(button->property("glyph").toString(), idle);
    QTRY_VERIFY(button->property("glyph").toString() != idle);
  }

  void retainsFinishedImageAndClosesOnlyOnePin() {
    PinnedImages pins;
    QAbstractItemModelTester modelTester(
        &pins, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QImage original = sample();
    const int first = pins.add(original, QRectF(10, 20, 160, 100));
    original.fill(Qt::red);
    const int second = pins.add(original, QRectF(30, 40, 160, 100));
    QCOMPARE(pins.image(first).pixelColor(50, 50), QColor(Qt::darkGreen));
    QCOMPARE(pins.image(second).pixelColor(50, 50), QColor(Qt::red));
    pins.close(first);
    QCOMPARE(pins.count(), 1);
    QVERIFY(pins.image(first).isNull());
    QVERIFY(!pins.image(second).isNull());
    pins.close(first);
    QCOMPARE(pins.count(), 1);
    pins.close(second);
    QCOMPARE(pins.count(), 0);
    QCOMPARE(pins.add(QImage(), QRectF(0, 0, 10, 10)), -1);
  }

  void crossesOutputsWithoutResizingOrRecreatingDelegates() {
    PinnedImages pins;
    QAbstractItemModelTester modelTester(
        &pins, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QRectF left(-800, -200, 800, 600);
    const QRectF right(0, 0, 1200, 800);
    pins.setScreens({left, right});
    const QRectF initial(-200, 60, 160, 100);
    const int id = pins.add(sample(), initial);
    QSignalSpy removed(&pins, &QAbstractItemModel::rowsRemoved);
    QSignalSpy reset(&pins, &QAbstractItemModel::modelReset);
    pins.beginDrag(id, QPointF(-180, 80));
    pins.moveDrag(QPointF(30, 100));
    QCOMPARE(pins.geometry(id), QRectF(10, 80, 160, 100));
    QVERIFY(pins.inputRegion(left).isEmpty());
    QVERIFY(pins.inputRegion(right).contains(QPoint(40, 100)));
    QVERIFY(!pins.inputRegion(right).contains(QPoint(500, 500)));
    pins.endDrag();
    QCOMPARE(pins.geometry(id).size(), initial.size());
    QCOMPARE(removed.count(), 0);
    QCOMPARE(reset.count(), 0);
  }

  void straddlesOutputsAndKeepsTinyCloseButtonClickable() {
    PinnedImages pins;
    const QRectF left(0, 0, 800, 600);
    const QRectF right(800, 0, 800, 600);
    pins.setScreens({left, right});
    pins.add(sample(), QRectF(750, 100, 160, 100));
    QVERIFY(pins.inputRegion(left).contains(QPoint(780, 150)));
    QVERIFY(pins.inputRegion(right).contains(QPoint(50, 150)));
    const int tiny = pins.add(sample(), QRectF(100, 250, 2, 2));
    const QPointF close = PinnedImages::closeRect(pins.geometry(tiny)).center();
    QVERIFY(pins.inputRegion(left).contains(close.toPoint()));
  }

  void keepsCloseButtonReachableAfterDropAndOutputRemoval() {
    PinnedImages pins;
    const QRectF left(0, 0, 800, 600);
    const QRectF right(800, 0, 800, 600);
    pins.setScreens({left, right});
    const int id = pins.add(sample(), QRectF(1000, 100, 160, 100));
    pins.beginDrag(id, QPointF(1020, 120));
    pins.moveDrag(QPointF(2000, -300));
    pins.endDrag();
    QVERIFY(right.contains(PinnedImages::closeRect(pins.geometry(id))));
    pins.setScreens({left});
    QVERIFY(left.contains(PinnedImages::closeRect(pins.geometry(id))));
    QCOMPARE(pins.geometry(id).size(), QSizeF(160, 100));
  }

  void zoomsAroundPointer() {
    PinnedImages pins;
    pins.setScreens({QRectF(0, 0, 1600, 1200)});
    const int id = pins.add(sample(), QRectF(100, 100, 160, 100));
    pins.zoom(id, 2, QPointF(100, 100));
    QCOMPARE(pins.geometry(id), QRectF(100, 100, 320, 200));
    for (int i = 0; i < 20; ++i)
      pins.zoom(id, 2, QPointF(180, 150));
    QCOMPARE(pins.geometry(id).size(), QSizeF(800, 500));
    for (int i = 0; i < 40; ++i)
      pins.zoom(id, 0.5, QPointF(180, 150));
    QCOMPARE(pins.geometry(id).size(), QSizeF(32, 20));
  }

  void fitsLongScreenshotIntoOneOutputAndZoomsToNaturalSize() {
    PinnedImages pins;
    const QRectF left(0, 0, 1920, 1080);
    const QRectF right(1920, 0, 1920, 1080);
    pins.setScreens({left, right});
    QImage tall(400, 32767, QImage::Format_Grayscale8);
    tall.fill(Qt::gray);
    const int id = pins.add(tall, QRectF(1980, 300, 400, 32767));
    const QRectF fitted = pins.geometry(id);
    QCOMPARE(fitted.top(), 0.0);
    QCOMPARE(fitted.left(), 1980.0);
    QCOMPARE(fitted.height(), 1080.0);
    QCOMPARE(fitted.width() / fitted.height(), 400.0 / 32767);
    QCOMPARE(pins.image(id).size(), tall.size());
    // The skinny pin still offers copy, inside the input region.
    const QPointF copy = PinnedImages::copyRect(fitted, right).center();
    QVERIFY(pins.inputRegion(right).contains((copy - right.topLeft()).toPoint()));
    QVERIFY(!PinnedImages::copyRect(fitted, right).intersects(
        PinnedImages::closeRect(fitted)));
    for (int i = 0; i < 60; ++i)
      pins.zoom(id, 1.1, QPointF(1985, 10));
    QCOMPARE(pins.geometry(id).size(), QSizeF(400, 32767));
    pins.beginDrag(id, {2000, 500});
    pins.moveDrag({2000, 100});
    pins.endDrag();
    QVERIFY(pins.geometry(id).top() <= -400);
    QVERIFY(right.contains(PinnedImages::closeRect(pins.controlBounds(pins.geometry(id), right))));
    for (int i = 0; i < 60; ++i)
      pins.zoom(id, 0.9, QPointF(1985, 10));
    QCOMPARE(pins.geometry(id).size(), fitted.size() * 0.2);

    // Off every output, the output it overlaps most is used.
    const int wide = pins.add(sample(), QRectF(1000, -200, 4000, 2500));
    QCOMPARE(pins.geometry(wide), QRectF(1920, 0, 1728, 1080));
    // Desktop-sized selections, even across outputs, keep their geometry.
    const int both = pins.add(sample(), QRectF(0, 0, 3840, 1080));
    QCOMPARE(pins.geometry(both), QRectF(0, 0, 3840, 1080));
    // A long screenshot within the desktop is fitted only when asked.
    const QRectF across(500, 100, 3000, 300);
    QCOMPARE(pins.geometry(pins.add(sample(), across)), across);
    QCOMPARE(pins.geometry(pins.add(sample(), across, true)),
             QRectF(0, 100, 1920, 192));
    const QRectF small(1800, 100, 400, 300);
    QCOMPARE(pins.geometry(pins.add(sample(), small, true)),
             QRectF(1520, 100, 400, 300));
  }

  void qmlTilesLongPinBelowTextureLimit() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    PinnedImages pins;
    Theme theme;
    QQuickView view;
    view.engine()->rootContext()->setContextProperty("theme", &theme);
    PinnedWindows resources(view.engine(), &pins);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(PIN_OVERLAY)));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.rootObject()->setSize(QSizeF(1920, 1080));
    view.rootObject()->setProperty("screenRect", QRectF(0, 0, 1920, 1080));
    pins.setScreens({QRectF(0, 0, 1920, 1080)});
    QImage tall(600, 32767, QImage::Format_RGB32);
    tall.fill(Qt::blue);
    tall.setPixelColor(5, 4096, Qt::red);
    const int id = pins.add(tall, QRectF(0, 0, 600, 32767));
    for (int i = 0; i < 8; ++i) {
      QQuickItem *tile = nullptr;
      QTRY_VERIFY((tile = findItem(view.rootObject(),
                                   QStringLiteral("pinTile_%1_%2").arg(id).arg(i))));
      QTRY_COMPARE(tile->property("status").toInt(), 1); // Image.Ready
      // Within twice the displayed size of about 20x135, not natural size.
      QVERIFY(tile->implicitWidth() <= 40 && tile->implicitHeight() <= 270);
    }
    QVERIFY(!findItem(view.rootObject(), QStringLiteral("pinTile_%1_8").arg(id)));
    auto *provider =
        static_cast<QQuickImageProvider *>(view.engine()->imageProvider("pins"));
    QSize size;
    const QImage tile =
        provider->requestImage(QStringLiteral("%1/0/4096/600/4096/1").arg(id), &size, {});
    QCOMPARE(size, QSize(600, 4096));
    QCOMPARE(tile.pixelColor(5, 0), QColor(Qt::red));
    QCOMPARE(provider->requestImage(QStringLiteral("%1/0/4096/600/4096/0.125").arg(id),
                                    &size, {}).size(),
             QSize(75, 512));
  }

  // A checkerboard survives only a pixel-exact path from capture to screen.
  void qmlNormalPinIsNative() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    PinnedImages pins;
    Theme theme;
    QQuickView view;
    view.engine()->rootContext()->setContextProperty("theme", &theme);
    PinnedWindows resources(view.engine(), &pins);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(PIN_OVERLAY)));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 480);
    view.rootObject()->setProperty("screenRect", QRectF(0, 0, 640, 480));
    pins.setScreens({QRectF(0, 0, 640, 480)});
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    const qreal dpr = view.effectiveDevicePixelRatio();
    const QRectF rect(40, 40, 160, 100);
    QImage image((rect.size() * dpr).toSize(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
        image.setPixel(x, y, (x + y) % 2 ? 0xff000000 : 0xffffffff);
    const int id = pins.add(image, rect);
    QQuickItem *tile = nullptr;
    QTRY_VERIFY((tile = findItem(view.rootObject(),
                                 QStringLiteral("pinTile_%1_0").arg(id))));
    QTRY_COMPARE(tile->property("status").toInt(), 1); // Image.Ready
    QCOMPARE(QSizeF(tile->implicitWidth(), tile->implicitHeight()),
             QSizeF(image.size()));
    // Inside the border, below the buttons.
    const QRect inner(QPoint(qCeil(2 * dpr), qCeil(30 * dpr)),
                      QPoint(qFloor(158 * dpr) - 1, qFloor(98 * dpr) - 1));
    QTRY_COMPARE(view.grabWindow()
                     .copy(inner.translated((rect.topLeft() * dpr).toPoint()))
                     .convertToFormat(QImage::Format_RGB32),
                 image.copy(inner));
    // Zooming in keeps the loaded texture; zooming out loads at most
    // twice the displayed size.
    const QString source = tile->property("source").toString();
    pins.zoom(id, 1.5, rect.topLeft());
    QCOMPARE(tile->property("source").toString(), source);
    pins.zoom(id, 0.25 / 1.5, rect.topLeft());
    QCOMPARE(pins.geometry(id).size(), rect.size() * 0.25);
    QTRY_COMPARE(tile->property("status").toInt(), 1);
    QVERIFY(tile->implicitWidth() >= 40 * dpr &&
            tile->implicitWidth() <= 80 * dpr);
  }

  void qmlNormalPinIsNativeAtHighDpi_data() {
    QTest::addColumn<QByteArray>("scale");
    QTest::newRow("1.25") << QByteArray("1.25");
    QTest::newRow("1.5") << QByteArray("1.5");
    QTest::newRow("1.6") << QByteArray("1.6");
    QTest::newRow("2") << QByteArray("2");
  }

  // The scale factor is fixed at start-up, so each runs in a child.
  void qmlNormalPinIsNativeAtHighDpi() {
    QFETCH(QByteArray, scale);
    QProcess child;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("QT_SCALE_FACTOR", scale);
    child.setProcessEnvironment(env);
    child.setProcessChannelMode(QProcess::MergedChannels);
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("qmlNormalPinIsNative")});
    QVERIFY(child.waitForFinished(60000));
    QVERIFY2(child.exitCode() == 0, child.readAll().constData());
  }

  void qmlDragDoubleClickAndClose() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    PinnedImages pins;
    Theme theme;
    QQuickView view;
    view.engine()->rootContext()->setContextProperty("theme", &theme);
    PinnedWindows resources(view.engine(), &pins);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(PIN_OVERLAY)));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 480);
    view.rootObject()->setProperty("screenRect", QRectF(0, 0, 640, 480));
    pins.setScreens({QRectF(0, 0, 640, 480)});
    const int id = pins.add(sample(), QRectF(40, 40, 160, 100));
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(80, 80));
    QCOMPARE(pins.draggingId(), id);
    QTest::mouseMove(&view, QPoint(200, 160), 30);
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier,
                        QPoint(200, 160));
    QCOMPARE(pins.geometry(id), QRectF(160, 120, 160, 100));
    QCOMPARE(pins.draggingId(), -1);
    QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(200, 160));
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier,
                        QPoint(200, 160));
    QCOMPARE(pins.count(), 1);
    QTest::mouseClick(
        &view, Qt::LeftButton, Qt::NoModifier,
        PinnedImages::closeRect(pins.geometry(id)).center().toPoint());
    QCOMPARE(pins.count(), 0);
  }

  // Where the copy button leaves the pin, its input region must not be an
  // invisible trap, nor the button reachable only across a hover gap.
  void qmlCopyButtonShowsWhereverItTakesInput() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    qputenv("WL_COPY_EXIT", "0");
    PinnedImages pins;
    Theme theme;
    QQuickView view;
    view.engine()->rootContext()->setContextProperty("theme", &theme);
    PinnedWindows resources(view.engine(), &pins);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(PIN_OVERLAY)));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 480);
    view.rootObject()->setProperty("screenRect", QRectF(0, 0, 640, 480));
    pins.setScreens({QRectF(0, 0, 640, 480)});
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QTest::mouseMove(&view, QPoint(630, 10));
    const QList<QRectF> shapes = {QRectF(300, 200, 160, 100), // wide
                                  QRectF(100, 100, 20, 300),  // skinny
                                  QRectF(200, 50, 200, 20),   // short
                                  QRectF(500, 400, 20, 20),   // tiny
                                  QRectF(560, 440, 20, 40)};  // at bottom
    const QRectF screen(0, 0, 640, 480);
    for (const QRectF &shape : shapes) {
      const int id = pins.add(sample(), shape);
      QQuickItem *copy = nullptr;
      QTRY_VERIFY((copy = findItem(view.rootObject(),
                                   QStringLiteral("pinCopy_%1").arg(id))));
      const QRectF rect = PinnedImages::copyRect(shape, screen);
      QVERIFY(screen.contains(rect));
      QVERIFY(pins.inputRegion(screen).contains(rect.toRect()));
      QCOMPARE(copy->isVisible(), !shape.contains(rect));
    }
    QSignalSpy copied(&pins, &PinnedImages::copied);
    for (const QRectF &shape : {shapes[1], shapes[4]}) {
      copied.clear();
      QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                        PinnedImages::copyRect(shape, screen).center().toPoint());
      QCOMPARE(pins.draggingId(), -1);
      QTRY_COMPARE(copied.count(), 1);
      QCOMPARE(copied.first().at(1).toBool(), true);
    }
  }

  void tinyPinStaysDraggable() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    PinnedImages pins;
    Theme theme;
    QQuickView view;
    view.engine()->rootContext()->setContextProperty("theme", &theme);
    PinnedWindows resources(view.engine(), &pins);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(QStringLiteral(PIN_OVERLAY)));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(640, 480);
    view.rootObject()->setProperty("screenRect", QRectF(0, 0, 640, 480));
    pins.setScreens({QRectF(0, 0, 640, 480)});
    const int id = pins.add(sample(), QRectF(100, 100, 20, 20));
    QVERIFY(!PinnedImages::closeRect(pins.geometry(id)).intersects(pins.geometry(id)));
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(110, 110));
    QCOMPARE(pins.draggingId(), id);
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(110, 110));
    QTest::mouseClick(
        &view, Qt::LeftButton, Qt::NoModifier,
        PinnedImages::closeRect(pins.geometry(id)).center().toPoint());
    QCOMPARE(pins.count(), 0);
  }
};

QTEST_MAIN(PinnedImagesTest)
#include "pinnedimages.moc"
