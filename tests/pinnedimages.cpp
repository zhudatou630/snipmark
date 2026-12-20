// SPDX-License-Identifier: GPL-3.0-only

#include "pinnedimages.h"
#include "pinnedwindows.h"
#include "theme.h"

#include <QAbstractItemModelTester>
#include <QFile>
#include <QQmlContext>
#include <QQmlEngine>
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
