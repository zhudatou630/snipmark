// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "exporter.h"
#include "capture.h"
#include "clipboard.h"
#include "document.h"
#include "renderer.h"

#include <QDateTime>
#include <QDir>
#include <QPainter>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>

Exporter::Exporter(const Capture *capture, Document *document,
                   QObject *parent)
    : QObject(parent), m_capture(capture), m_document(document) {}

Exporter::~Exporter() {
  if (m_exportThread)
    m_exportThread->wait();
}

void Exporter::setStatus(const QString &message) {
  m_status = message;
  emit statusChanged();
}

void Exporter::startCanvas(const QImage &image, const QRectF &rect, int screen) {
  m_canvas = image;
  m_canvasRect = rect;
  m_canvasScreen = screen;
  m_document->startCanvas(rect.size());
  emit canvasChanged();
}

void Exporter::clearCanvas() {
  if (m_canvas.isNull())
    return;
  m_canvas = {};
  m_canvasScreen = -1;
  emit canvasChanged();
}

QImage Exporter::renderedImage() const {
  if (!m_document->selected())
    return {};
  if (!m_canvas.isNull()) {
    if (!m_document->annotationCount())
      return m_canvas;
    QImage result = m_canvas.copy();
    if (result.isNull())
      return {};
    QPainter painter(&result);
    painter.scale(result.width() / m_canvasRect.width(), result.height() / m_canvasRect.height());
    Renderer::paint(painter, m_document->annotations(), {});
    return result;
  }
  return Renderer::render(m_document->selection(), m_capture->monitors(),
                          m_document->annotations(),
                          m_document->annotationOffset());
}

void Exporter::exportInBackground(std::function<QString()> job) {
  if (m_exporting)
    return;
  m_exporting = true;
  emit exportingChanged();
  m_exportThread = QThread::create([this, job = std::move(job)] {
    const QString error = job();
    QMetaObject::invokeMethod(
        this, [this, error] { finishExport(error); }, Qt::QueuedConnection);
  });
  connect(m_exportThread, &QThread::finished, m_exportThread,
          &QObject::deleteLater);
  m_exportThread->start();
}

void Exporter::finishExport(const QString &error) {
  m_exporting = false;
  emit exportingChanged();
  if (error.isEmpty())
    emit done();
  else
    setStatus(error);
}

void Exporter::copy() {
  // A mark still being dragged is visible but not committed; exporting now
  // would drop it, which for a redaction leaks what the user meant to hide.
  if (m_document->drawing())
    return;
  copyImage(renderedImage());
}

void Exporter::copyImage(const QImage &image) {
  if (image.isNull())
    return;
  exportInBackground([image] {
    const QByteArray png = encodePng(image);
    if (png.isEmpty())
      return QStringLiteral("Failed to encode PNG for the clipboard.");
    QString error;
    copyToClipboard(png, QStringLiteral("image/png"), &error);
    return error;
  });
}

QString Exporter::colorAt(int screenIndex, qreal x, qreal y) const {
  const auto &monitors = m_capture->monitors();
  if (screenIndex < 0 || screenIndex >= monitors.size())
    return {};
  const CaptureMonitor &monitor = monitors[screenIndex];
  const QPoint pixel(int(x * monitor.image.width() / monitor.geometry.width()),
                     int(y * monitor.image.height() / monitor.geometry.height()));
  if (!monitor.image.valid(pixel))
    return {};
  return monitor.image.pixelColor(pixel).name(QColor::HexRgb).toUpper();
}

void Exporter::copyColor() {
  if (m_document->selected() && !m_document->adjustingSelection())
    return;
  const auto &monitors = m_capture->monitors();
  const QPointF pointer = m_document->pointer();
  QString color;
  for (int i = 0; i < monitors.size() && color.isEmpty(); ++i)
    if (monitors[i].geometry.contains(pointer))
      color = colorAt(i, pointer.x() - monitors[i].geometry.x(),
                      pointer.y() - monitors[i].geometry.y());
  if (color.isEmpty())
    return;
  exportInBackground([color] {
    QString error;
    copyToClipboard(color.toUtf8(), QStringLiteral("text/plain;charset=utf-8"),
                    &error);
    return error;
  });
}

void Exporter::save() {
  if (m_document->drawing())
    return;
  saveImage(renderedImage());
}

void Exporter::saveImage(const QImage &image) {
  if (image.isNull())
    return;
  QString directory = qEnvironmentVariable("OMARCHY_SCREENSHOT_DIR");
  if (directory.isEmpty())
    directory =
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  if (directory.isEmpty())
    directory = QDir::homePath() + QStringLiteral("/Pictures");
  if (!QDir().mkpath(directory)) {
    setStatus(QStringLiteral("Cannot create directory: %1").arg(directory));
    return;
  }
  const QString filename = QStringLiteral("screenshot-%1.png")
                               .arg(QDateTime::currentDateTime().toString(
                                   QStringLiteral("yyyy-MM-dd_HH-mm-ss-zzz")));
  const QString path = QDir(directory).filePath(filename);
  exportInBackground([image, path] {
    // QSaveFile only replaces the target once every byte reached the disk,
    // so a full disk reports an error instead of a truncated PNG.
    const QByteArray png = encodePng(image);
    QSaveFile file(path);
    if (png.isEmpty() || !file.open(QIODevice::WriteOnly) ||
        file.write(png) != png.size() || !file.commit())
      return QStringLiteral("Cannot save: %1").arg(path);
    QTextStream(stdout) << path << '\n';
    // Omarchy's own toast, as its screen recordings announce themselves: a
    // thumbnail and an Open button. --with hands over the path as one argv
    // word, never parsed by a shell.
    const QString title = QStringLiteral("Screenshot saved");
    const QString omarchyNotify = QStringLiteral("omarchy-notification-send");
    if (!QStandardPaths::findExecutable(omarchyNotify).isEmpty())
      QProcess::startDetached(
          omarchyNotify,
          {title, path, QStringLiteral("-t"), QStringLiteral("10000"),
           QStringLiteral("--image"), path, QStringLiteral("--action"), QStringLiteral("Open"),
           QStringLiteral("xdg-open"), QStringLiteral("--with"), path});
    else
      QProcess::startDetached(
          QStringLiteral("notify-send"),
          {QStringLiteral("--app-name=Snipmark"),
           QStringLiteral("--icon=") + path, title, path});
    return QString();
  });
}

void Exporter::pin() {
  if (m_exporting || m_document->drawing())
    return;
  pinImage(renderedImage(), m_canvas.isNull() ? m_document->selection() : m_canvasRect);
}

void Exporter::pinImage(const QImage &image, const QRectF &rect) {
  if (!image.isNull())
    emit pinRequested(image, rect);
}

void Exporter::finishPin(bool success) {
  if (success)
    emit done();
  else
    setStatus(QStringLiteral("Cannot pin screenshot."));
}

void Exporter::cancel() { emit done(); }
