// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

// Runs the whole app offscreen on two outputs, with fake hyprctl and grim.

#include "app.h"
#include "instancesocket.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlExtensionPlugin>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <qpa/qplatformnativeinterface.h>

#include <future>
#include <poll.h>
#include <unistd.h>

Q_IMPORT_QML_PLUGIN(SnipmarkPlugin)

namespace {
const QJsonObject left{{"name", "A"}, {"x", 0}, {"y", 0}, {"width", 800}, {"height", 600}};
const QJsonObject right{{"name", "B"}, {"x", 800}, {"y", 0}, {"width", 800}, {"height", 600}};

// Plugs outputs in and out through the offscreen platform's private hook.
void setScreens(const QJsonArray &screens) {
  QPlatformNativeInterface *native = QGuiApplication::platformNativeInterface();
  using Set = void (*)(const QJsonObject &, QPlatformNativeInterface *);
  const auto set =
      reinterpret_cast<Set>(native->nativeResourceForIntegration("setConfiguration"));
  QVERIFY(set);
  set(QJsonObject{{"screens", screens}}, native);
}

int visibleOverlays() {
  int count = 0;
  for (QWindow *window : QGuiApplication::topLevelWindows())
    count += window->isVisible();
  return count;
}

bool write(const QString &path, const QByteArray &data, bool executable = false) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
    return false;
  file.close();
  return !executable ||
         file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}
} // namespace

class AppTest : public QObject {
  Q_OBJECT
  QTemporaryDir m_dir;

private slots:
  void initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_dir.isValid());
    setScreens({left, right});
    QJsonArray monitors;
    for (QJsonObject monitor : {left, right}) {
      monitor.insert("scale", 1);
      monitors.append(monitor);
    }
    QVERIFY(write(m_dir.filePath("monitors.json"), QJsonDocument(monitors).toJson()));
    QImage screen(800, 600, QImage::Format_RGB32);
    screen.fill(Qt::darkBlue);
    QVERIFY(screen.save(m_dir.filePath("screen.png")));
    // A slow hyprctl must not hold up the UI.
    QVERIFY(write(m_dir.filePath("hyprctl"),
                  "#!/bin/sh\n"
                  "if [ \"$2\" = monitors ]; then sleep 1; /usr/bin/cat \"$TEST_DIR/monitors.json\"; "
                  "else printf '[]'; fi\n", true));
    QVERIFY(write(m_dir.filePath("grim"),
                  "#!/bin/sh\n/usr/bin/cat \"$TEST_DIR/screen.png\"\n", true));
    qputenv("TEST_DIR", QFile::encodeName(m_dir.path()));
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_dir.path()));
    qputenv("PATH", QFile::encodeName(m_dir.path()) + ":/usr/bin");
    qputenv("XDG_SESSION_TYPE", "wayland");
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
    qunsetenv("WAYLAND_DISPLAY");
  }
  void init() {
    QTest::failOnWarning(QRegularExpression("\\.qml"));
    setScreens({left, right});
  }

  void englishHelpAndDelayValidation() {
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("HYPRLAND_INSTANCE_SIGNATURE");
    env.insert("QT_FORCE_STDERR_LOGGING", "1");
    env.insert("LANG", "zh_CN.UTF-8");
    env.insert("LANGUAGE", "zh_CN");
    env.insert("QT_QPA_PLATFORMTHEME", "qtengine");
    process.setProcessEnvironment(env);
    process.start(SNIPMARK_BIN, {"--help"});
    QVERIFY(process.waitForFinished(5000));
    QCOMPARE(process.exitCode(), 0);
    const auto help = process.readAllStandardOutput();
    QVERIFY(help.startsWith("Usage:"));
    QVERIFY(help.contains("Options:"));
    QVERIFY(help.contains("Capture and annotate screenshots on Hyprland."));
    env.remove("QT_QPA_PLATFORMTHEME");
    process.setProcessEnvironment(env);
    const QStringList delays{"-1", "61", "1.5", "invalid", "2147483648", "0", "5", "60"};
    for (const QString &delay : delays) {
      process.start(SNIPMARK_BIN, {"--delay", delay});
      QVERIFY(process.waitForFinished(5000));
      QCOMPARE(process.exitCode(), 1);
      const bool valid = delay == "0" || delay == "5" || delay == "60";
      const QByteArray error = process.readAllStandardError();
      QVERIFY2(error.contains(valid ? "Hyprland Wayland session"
                                    : "--delay must be an integer"), error);
    }
  }

  void anotherLaunchWonTheSocketDuringStartup() {
    int listener = -1, lock = -1;
    std::string error;
    QCOMPARE(listenForCaptureRequests(instanceSocketPath(), &listener, &lock, &error),
             ListenResult::Listening);
    auto accepted = std::async(std::launch::async, [listener] {
      pollfd fd{listener, POLLIN, 0};
      return poll(&fd, 1, 2000) > 0 && takeCaptureRequests(listener) == 1;
    });
    App app;
    QVERIFY(app.start());
    const bool forwarded = accepted.get();
    close(listener);
    close(lock);
    QVERIFY(forwarded);
    QCOMPARE(visibleOverlays(), 0);
  }

  void showsTheOverlayOnceTheWorkerIsDone() {
    App app;
    QElapsedTimer timer;
    timer.start();
    QVERIFY(app.start());
    QVERIFY(timer.elapsed() < 500);
    QCOMPARE(visibleOverlays(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(visibleOverlays(), 2, 10000);
  }

  void secondLaunchClosesTheOverlay() {
    App app;
    QVERIFY(app.start());
    QTRY_COMPARE_WITH_TIMEOUT(visibleOverlays(), 2, 10000);
    // The client blocks for the answer, which this thread's event loop sends.
    auto forwarded = std::async(std::launch::async,
                                [] { return forwardCaptureRequest(instanceSocketPath()); });
    QTRY_VERIFY(forwarded.wait_for(std::chrono::seconds(0)) == std::future_status::ready);
    QVERIFY(forwarded.get());
    QTRY_COMPARE(visibleOverlays(), 0);
  }

  void unpluggingAnOutputDropsTheCapture() {
    App app;
    QVERIFY(app.start());
    QTRY_COMPARE_WITH_TIMEOUT(visibleOverlays(), 2, 10000);
    setScreens({left});
    QTRY_COMPARE(visibleOverlays(), 0);
  }
};

int main(int argc, char **argv) {
  QGuiApplication app(argc, argv);
  AppTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "app.moc"
