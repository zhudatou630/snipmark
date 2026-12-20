// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

// Captures through fake hyprctl and grim, then exports from the capture.

#include "capture.h"
#include "document.h"
#include "exporter.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class CaptureTest : public QObject {
  Q_OBJECT
  QTemporaryDir m_dir;

  bool write(const QString &name, const QByteArray &data, bool executable = false) {
    QFile file(m_dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
      return false;
    file.close();
    return !executable ||
           file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  }

  // Hyprland 0.57's shape: a closed special workspace has an empty name, and
  // special workspaces have no id.
  bool writeMonitor(const QString &special) {
    const QJsonObject monitor{{"name", QGuiApplication::primaryScreen()->name()},
                              {"id", 3},
                              {"activeWorkspace", QJsonObject{{"id", 1}, {"name", "1"}}},
                              {"specialWorkspace", QJsonObject{{"name", special}}},
                              {"width", 400}, {"height", 300}, {"scale", 1},
                              {"x", 0}, {"y", 0}};
    return write("monitors.json", QJsonDocument(QJsonArray{monitor}).toJson());
  }

private slots:
  void initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_dir.isValid());
    QVERIFY(writeMonitor({}));
    const auto client = [](const QJsonObject &workspace, int x, QJsonObject extra = {}) {
      extra.insert("mapped", true);
      extra.insert("monitor", 3);
      extra.insert("workspace", workspace);
      extra.insert("at", QJsonArray{x, 10});
      extra.insert("size", QJsonArray{50, 40});
      return extra;
    };
    const QJsonObject one{{"id", 1}, {"name", "1"}};
    const QJsonObject two{{"id", 2}, {"name", "2"}};
    const QJsonObject scratch{{"name", "special:scratch"}};
    // Only the window on the shown workspace and the pinned one are visible.
    QVERIFY(write("clients.json",
                  QJsonDocument(QJsonArray{client(one, 10), client(two, 70),
                                           client(two, 130, {{"pinned", true}}),
                                           client(one, 190, {{"hidden", true}}),
                                           client(scratch, 250)})
                      .toJson()));
    QImage screen(400, 300, QImage::Format_RGB32);
    screen.fill(Qt::darkGreen);
    QVERIFY(screen.save(m_dir.filePath("screen.png")));
    QVERIFY(write("hyprctl",
                  "#!/bin/sh\n"
                  "if [ \"$2\" = monitors ]; then /usr/bin/cat \"$TEST_DIR/monitors.json\"; "
                  "elif [ \"$2\" = clients ]; then /usr/bin/cat \"$TEST_DIR/clients.json\"; "
                  "fi\n",
                  true));
    QVERIFY(write("grim",
                  "#!/bin/sh\n"
                  // -c would paint the pointer into the screenshot.
                  "case \" $* \" in *\" -c \"*) exit 1;; esac\n"
                  "/usr/bin/cat \"$TEST_DIR/screen.png\"\n",
                  true));
    qputenv("TEST_DIR", QFile::encodeName(m_dir.path()));
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_dir.path()));
    qputenv("PATH", QFile::encodeName(m_dir.path()) + ":/usr/bin");
    qputenv("XDG_SESSION_TYPE", "wayland");
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
    // Keep the in-process capture away from any real compositor.
    qunsetenv("WAYLAND_DISPLAY");
  }

  static void captureNow(Capture &capture) {
    QSignalSpy finished(&capture, &Capture::finished);
    capture.start();
    QVERIFY(capture.busy());
    QVERIFY(finished.wait(10000));
    QCOMPARE(finished.first().first().toString(), QString());
    QVERIFY(!capture.busy());
  }

  void captureExportAndCaptureAgain() {
    Capture capture;
    Document document;
    Exporter exporter(&capture, &document);
    captureNow(capture);
    QCOMPARE(capture.windows(), (QVector<QRectF>{{10, 10, 50, 40}, {130, 10, 50, 40}}));
    const int firstGeneration = capture.generation();

    document.reset(capture.screens(), capture.windows());
    document.pointerPress(0, 100, 100);
    document.pointerMove(0, 200, 180);
    document.pointerRelease(0, 200, 180);
    QCOMPARE(exporter.colorAt(0, 5, 5), QStringLiteral("#008000"));

    // Exports wait until a mark being dragged is added.
    QSignalSpy pinRequested(&exporter, &Exporter::pinRequested);
    QSignalSpy done(&exporter, &Exporter::done);
    document.setTool("rect");
    document.pointerPress(0, 120, 120);
    document.pointerMove(0, 150, 150);
    exporter.pin();
    exporter.copy();
    exporter.save();
    QVERIFY(!exporter.exporting());
    QCOMPARE(pinRequested.count(), 0);
    document.pointerRelease(0, 150, 150);

    const QImage finished = exporter.renderedImage();
    QCOMPARE(finished.size(), QSize(100, 80));
    exporter.pin();
    QCOMPARE(pinRequested.count(), 1);
    QCOMPARE(pinRequested.first()[0].value<QImage>(), finished);
    QCOMPARE(pinRequested.first()[1].toRectF(), QRectF(100, 100, 100, 80));
    exporter.finishPin(false);
    QCOMPARE(done.count(), 0);
    QVERIFY(!exporter.status().isEmpty());
    exporter.finishPin(true);
    QCOMPARE(done.count(), 1);

    capture.clear();
    QVERIFY(!capture.imagesReady());
    QVERIFY(capture.monitors().isEmpty());
    captureNow(capture);
    QVERIFY(capture.imagesReady());
    QCOMPARE(capture.monitors().size(), 1);
    QVERIFY(capture.generation() > firstGeneration);
  }

  void saveWritesThePngAndAnnouncesIt() {
    QVERIFY(write("omarchy-notification-send",
                  "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$TEST_DIR/notified\"\n", true));
    const QString shots = m_dir.filePath("shots");
    qputenv("OMARCHY_SCREENSHOT_DIR", QFile::encodeName(shots));
    Capture capture;
    Document document;
    Exporter exporter(&capture, &document);
    captureNow(capture);
    document.reset(capture.screens(), capture.windows());
    document.pointerPress(0, 100, 100);
    document.pointerMove(0, 200, 180);
    document.pointerRelease(0, 200, 180);
    QSignalSpy done(&exporter, &Exporter::done);
    exporter.save();
    QVERIFY(done.wait(10000));
    const QStringList saved = QDir(shots).entryList({"*.png"});
    QCOMPARE(saved.size(), 1);
    const QString path = QDir(shots).filePath(saved.first());
    QCOMPARE(QImage(path).size(), QSize(100, 80));
    QFile notified(m_dir.filePath("notified"));
    QTRY_VERIFY(notified.exists() && notified.size() > 0);
    QVERIFY(notified.open(QIODevice::ReadOnly));
    const QStringList args = QString::fromUtf8(notified.readAll()).split('\n');
    QCOMPARE(args.mid(args.indexOf("--image"), 2), (QStringList{"--image", path}));
    QCOMPARE(args.mid(args.indexOf("--with"), 2), (QStringList{"--with", path}));
    qunsetenv("OMARCHY_SCREENSHOT_DIR");
  }

  void openSpecialWorkspaceCoversTheActiveOne() {
    QVERIFY(writeMonitor("special:scratch"));
    Capture capture;
    captureNow(capture);
    QVERIFY(writeMonitor({}));
    QCOMPARE(capture.windows(), (QVector<QRectF>{{130, 10, 50, 40}, {250, 10, 50, 40}}));
  }
};

int main(int argc, char **argv) {
  QGuiApplication app(argc, argv);
  CaptureTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "capture.moc"
