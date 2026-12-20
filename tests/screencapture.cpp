// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

// Copies outputs of a headless sway through ext-image-copy-capture-v1, the
// path real captures take before falling back to grim.

#include "screencapture.h"

#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class ScreenCaptureTest : public QObject {
  Q_OBJECT
  QTemporaryDir m_dir;
  QProcess m_sway;

private slots:
  void initTestCase() {
    const QString sway = QStandardPaths::findExecutable(QStringLiteral("sway"));
    if (sway.isEmpty())
      QSKIP("sway is not installed");
    QVERIFY(m_dir.isValid());
    QFile config(m_dir.filePath(QStringLiteral("config")));
    QVERIFY(config.open(QIODevice::WriteOnly));
    config.write("swaybg_command -\n"
                 "output HEADLESS-1 resolution 640x480\n"
                 "output HEADLESS-2 resolution 320x240 transform 90\n");
    config.close();
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (const char *name : {"WAYLAND_DISPLAY", "DISPLAY", "SWAYSOCK"})
      environment.remove(QString::fromLatin1(name));
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), m_dir.path());
    environment.insert(QStringLiteral("WLR_BACKENDS"), QStringLiteral("headless"));
    environment.insert(QStringLiteral("WLR_HEADLESS_OUTPUTS"), QStringLiteral("2"));
    environment.insert(QStringLiteral("WLR_RENDERER"), QStringLiteral("pixman"));
    environment.insert(QStringLiteral("WLR_LIBINPUT_NO_DEVICES"), QStringLiteral("1"));
    m_sway.setProcessEnvironment(environment);
    m_sway.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_sway.start(sway, {QStringLiteral("-c"), config.fileName()});
    QVERIFY(m_sway.waitForStarted());
    const QDir dir(m_dir.path());
    QTRY_VERIFY_WITH_TIMEOUT(
        !dir.entryList({QStringLiteral("wayland-?")}, QDir::System).isEmpty(), 10000);
    qputenv("WAYLAND_DISPLAY",
            QFile::encodeName(dir.filePath(
                dir.entryList({QStringLiteral("wayland-?")}, QDir::System).first())));
  }

  void cleanupTestCase() {
    if (m_sway.state() == QProcess::NotRunning)
      return;
    m_sway.terminate();
    if (!m_sway.waitForFinished(3000))
      m_sway.kill();
  }

  void copiesOpaquePixelsAndLeavesTheRestToGrim() {
    const QList<QImage> images = captureOutputs(
        {QStringLiteral("HEADLESS-1"), QStringLiteral("HEADLESS-2"),
         QStringLiteral("MISSING-1"), QString()},
        5000);
    QCOMPARE(images.size(), 4);
    const QImage &image = images[0];
    QCOMPARE(image.size(), QSize(640, 480));
    QCOMPARE(image.format(), QImage::Format_RGB32);
    // The export must stay opaque. sway already fills the X byte, so this does
    // not catch a lost alpha fix-up in captureOutputs().
    for (int y = 0; y < image.height(); ++y) {
      const auto *line = reinterpret_cast<const quint32 *>(image.constScanLine(y));
      for (int x = 0; x < image.width(); ++x)
        if ((line[x] >> 24) != 0xff)
          QFAIL(qPrintable(QStringLiteral("transparent pixel at %1,%2").arg(x).arg(y)));
    }
    // Rotated, unknown and unnamed outputs are grim's.
    QVERIFY(images[1].isNull());
    QVERIFY(images[2].isNull());
    QVERIFY(images[3].isNull());
  }
};

QTEST_GUILESS_MAIN(ScreenCaptureTest)

#include "screencapture.moc"
