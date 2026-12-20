// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QThread>

#include <functional>

class Capture;
class Document;

// Turns the selection and its marks into a copy, a saved PNG or a pin, and
// copies colors. Each ends the capture with done(), or reports in status.
class Exporter final : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
  Exporter(const Capture *capture, const Document *document,
           QObject *parent = nullptr);
  ~Exporter() override;
  QString status() const { return m_status; }
  bool exporting() const { return m_exporting; }
  QImage renderedImage() const;
  void clearStatus() { setStatus({}); }
  void setStatus(const QString &message);
  void copyImage(const QImage &image);
  void saveImage(const QImage &image);

  Q_INVOKABLE void copy();
  Q_INVOKABLE void save();
  Q_INVOKABLE void pin();
  void finishPin(bool success);
  Q_INVOKABLE void cancel();
  // "#RRGGBB" of the captured pixel under a screen-local point, or empty.
  Q_INVOKABLE QString colorAt(int screenIndex, qreal x, qreal y) const;
  // Copies the color under the pointer before a selection exists.
  Q_INVOKABLE void copyColor();

signals:
  void statusChanged();
  void exportingChanged();
  void done();
  void pinRequested(const QImage &image, const QRectF &rect);

private:
  // Runs job off the GUI thread; job returns an error message or nothing.
  void exportInBackground(std::function<QString()> job);
  void finishExport(const QString &error);

  const Capture *m_capture;
  const Document *m_document;
  QString m_status;
  bool m_exporting = false;
  QPointer<QThread> m_exportThread;
};
