// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QQuickWindow>
#include <memory>

class Capture;
class Document;
class Exporter;
class QQmlEngine;

// A live hole in the frozen overlay. The original selection stays untouched
// until the user either exports the long image or returns to the editor.
class ScrollCapture final : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool active READ active NOTIFY activeChanged)
  Q_PROPERTY(int screenIndex READ screenIndex NOTIFY activeChanged)
  Q_PROPERTY(bool ready READ ready NOTIFY previewChanged)
  Q_PROPERTY(int imageWidth READ imageWidth NOTIFY previewChanged)
  Q_PROPERTY(int imageHeight READ imageHeight NOTIFY previewChanged)
  Q_PROPERTY(int revision READ revision NOTIFY previewChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
  ScrollCapture(const Capture *capture, const Document *document,
                Exporter *exporter);
  ~ScrollCapture() override;
  void install(QQmlEngine &engine);
  bool active() const { return bool(m_session); }
  int screenIndex() const { return active() ? m_documentIndex : -1; }
  bool ready() const { return !m_size.isEmpty(); }
  int imageWidth() const { return m_size.width(); }
  int imageHeight() const { return m_size.height(); }
  int revision() const { return m_revision; }
  QString status() const { return m_status; }
  Q_INVOKABLE QString start(QQuickWindow *window, bool panelFits);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void copy();
  Q_INVOKABLE void save();
  Q_INVOKABLE void pin();
  Q_INVOKABLE void edit();

signals:
  void startRequested(int screenIndex);
  void activeChanged();
  void previewChanged();
  void statusChanged();

private:
  struct Session;
  void run(const QString &name, const QRectF &region, const QSizeF &size,
           Session *session);
  QImage finish();
  QRectF imageRect(const QImage &image) const;
  void setStatus(const QString &message);
  std::unique_ptr<Session> m_session;
  const Capture *m_capture;
  const Document *m_document;
  Exporter *m_exporter;
  int m_documentIndex = -1;
  int m_revision = 0;
  QSize m_size{0, 0};
  QImage m_preview;
  QString m_status;
};
