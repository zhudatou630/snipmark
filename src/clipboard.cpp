// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#include "clipboard.h"

#include <QBuffer>
#include <QImage>
#include <QProcess>

QByteArray encodePng(const QImage &image) {
  QByteArray png;
  QBuffer buffer(&png);
  buffer.open(QIODevice::WriteOnly);
  // Quality 80 is zlib's fast end: a 3200x2000 screen encodes in about
  // 90 ms instead of 160 ms, for a file some 10% larger. 90 and up store
  // the pixels uncompressed.
  return image.save(&buffer, "PNG", 80) ? png : QByteArray();
}

bool copyToClipboard(const QByteArray &bytes, const QString &mimeType,
                     QString *error) {
  QProcess process;
  process.start(QStringLiteral("wl-copy"),
                {QStringLiteral("--type"), mimeType});
  if (!process.waitForStarted(3000)) {
    if (error)
      *error = QStringLiteral("Cannot start wl-copy: %1")
                   .arg(process.errorString());
    return false;
  }
  const bool written = process.write(bytes) == bytes.size();
  process.closeWriteChannel();
  if (!process.waitForFinished(10000) || !written ||
      process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
    if (error) {
      QString detail =
          QString::fromUtf8(process.readAllStandardError()).trimmed();
      if (detail.isEmpty())
        detail = process.errorString();
      *error = QStringLiteral("Failed to copy to the clipboard: %1")
                   .arg(detail);
    }
    return false;
  }
  return true;
}
