// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QScreen>
#include <QVector>

#include <future>

struct CaptureMonitor {
  QString name;
  QRectF geometry;
  QImage image;
  // Null once the output is unplugged.
  QPointer<QScreen> screen;
  int id = -1;
  // The shown workspace's name: the special one while it is open.
  QString workspace;
};

// The frozen screens: each monitor's image, and the windows a hover can pick.
class Capture final : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool imagesReady READ imagesReady NOTIFY imagesReadyChanged)
  // Bumped per capture so image URLs change and QML never shows a stale one.
  Q_PROPERTY(int generation READ generation NOTIFY imagesReadyChanged)

public:
  using QObject::QObject;
  ~Capture() override;
  // Captures on a worker thread and reports with finished().
  void start();
  bool busy() const { return m_busy; }
  // Drops the images, so a process kept alive by pins holds none.
  void clear();
  const QVector<CaptureMonitor> &monitors() const { return m_monitors; }
  QVector<QRectF> screens() const;
  const QVector<QRectF> &windows() const { return m_windows; }
  bool imagesReady() const { return m_imagesReady; }
  int generation() const { return m_generation; }

signals:
  void imagesReadyChanged();
  // error is empty when the monitors are ready.
  void finished(const QString &error);

private:
  struct Result {
    QVector<CaptureMonitor> monitors;
    QVector<QRectF> windows;
    QString error;
  };
  static Result work();
  void finish(Result &result);

  QVector<CaptureMonitor> m_monitors;
  QVector<QRectF> m_windows;
  std::future<void> m_worker;
  bool m_busy = false;
  bool m_imagesReady = false;
  int m_generation = 0;
};
