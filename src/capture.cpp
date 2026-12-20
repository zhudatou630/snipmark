// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "capture.h"
#include "screencapture.h"

#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QScreen>

#include <memory>
#include <vector>

namespace {
QByteArray run(const QString &program, const QStringList &arguments,
               QString *error) {
  QProcess process;
  process.start(program, arguments);
  if (!process.waitForStarted(3000) || !process.waitForFinished(15000) ||
      process.exitCode() != 0) {
    if (error) {
      QString detail = QString::fromUtf8(process.readAllStandardError()).trimmed();
      if (detail.isEmpty())
        detail = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
      *error = QStringLiteral("%1: %2").arg(program, detail);
    }
    return {};
  }
  return process.readAllStandardOutput();
}

// Copies each monitor's pixels; empty on success, else what went wrong.
QString captureImages(QVector<CaptureMonitor> &monitors,
                      const QList<bool> &direct) {
  // Both paths leave the pointer out: the protocol session is created
  // without cursor painting, and grim omits it unless asked with -c.
  QStringList wanted;
  for (int i = 0; i < monitors.size(); ++i)
    wanted.append(direct[i] ? monitors[i].name : QString());
  const QList<QImage> images = captureOutputs(wanted, 2000);

  // grim covers what the protocol could not; its outputs are fetched in
  // parallel. PPM skips the PNG compression that dominates grim's runtime.
  std::vector<std::unique_ptr<QProcess>> fallbacks(monitors.size());
  for (int i = 0; i < monitors.size(); ++i) {
    monitors[i].image = images[i];
    if (!images[i].isNull())
      continue;
    fallbacks[i] = std::make_unique<QProcess>();
    fallbacks[i]->start(QStringLiteral("grim"),
                        {QStringLiteral("-t"), QStringLiteral("ppm"),
                         QStringLiteral("-o"), monitors[i].name,
                         QStringLiteral("-")});
  }
  for (int i = 0; i < monitors.size(); ++i) {
    QProcess *process = fallbacks[i].get();
    if (!process)
      continue;
    if (!process->waitForStarted(3000) || !process->waitForFinished(15000) ||
        process->exitCode() != 0)
      return QStringLiteral("grim: %1").arg(
          QString::fromUtf8(process->readAllStandardError()).trimmed());
    monitors[i].image = QImage::fromData(process->readAllStandardOutput());
  }
  for (const auto &monitor : monitors)
    if (monitor.image.isNull())
      return QStringLiteral("Cannot capture monitor %1.").arg(monitor.name);
  return {};
}

// The windows visible on each monitor's active workspace, and pinned ones.
QVector<QRectF> visibleWindows(const QByteArray &json,
                               const QVector<CaptureMonitor> &monitors) {
  QVector<QRectF> windows;
  for (const auto &entry : QJsonDocument::fromJson(json).array()) {
    const auto data = entry.toObject();
    if (!data.value(QStringLiteral("mapped")).toBool() ||
        data.value(QStringLiteral("hidden")).toBool() ||
        !data.value(QStringLiteral("visible")).toBool(true))
      continue;
    const int monitorId = data.value(QStringLiteral("monitor")).toInt(-1);
    const auto monitor =
        std::find_if(monitors.begin(), monitors.end(),
                     [monitorId](const auto &m) { return m.id == monitorId; });
    if (monitor == monitors.end())
      continue;
    const QString workspace = data.value(QStringLiteral("workspace"))
                                  .toObject()
                                  .value(QStringLiteral("name"))
                                  .toString();
    if ((workspace.isEmpty() || workspace != monitor->workspace) &&
        !data.value(QStringLiteral("pinned")).toBool())
      continue;
    const auto at = data.value(QStringLiteral("at")).toArray();
    const auto size = data.value(QStringLiteral("size")).toArray();
    if (at.size() < 2 || size.size() < 2)
      continue;
    const QRectF rect(at[0].toDouble(), at[1].toDouble(), size[0].toDouble(),
                      size[1].toDouble());
    if (rect.isValid())
      windows.push_back(rect);
  }
  return windows;
}
} // namespace

Capture::~Capture() {
  // The worker may still report back; let it finish first.
  if (m_worker.valid())
    m_worker.wait();
}

void Capture::start() {
  m_busy = true;
  m_worker = std::async(std::launch::async, [this] {
    Result result = work();
    QMetaObject::invokeMethod(
        this, [this, result = std::move(result)]() mutable { finish(result); },
        Qt::QueuedConnection);
  });
}

// Runs on the worker thread, so a slow hyprctl or grim never blocks the UI.
Capture::Result Capture::work() {
  Result result;
  QJsonParseError parseError;
  const auto monitorData = QJsonDocument::fromJson(
      run(QStringLiteral("hyprctl"),
          {QStringLiteral("-j"), QStringLiteral("monitors")}, &result.error),
      &parseError);
  if (!monitorData.isArray() || monitorData.array().isEmpty()) {
    if (result.error.isEmpty())
      result.error = QStringLiteral("Cannot read monitor information: %1")
                         .arg(parseError.errorString());
    return result;
  }
  QList<bool> direct;
  for (const auto &entry : monitorData.array()) {
    const auto data = entry.toObject();
    CaptureMonitor monitor;
    monitor.name = data.value(QStringLiteral("name")).toString();
    monitor.id = data.value(QStringLiteral("id")).toInt(-1);
    // An open special workspace covers the regular one. Matched by name:
    // Hyprland 0.57 gives special workspaces no id.
    const auto workspaceName = [&data](const char *key) {
      return data.value(QLatin1String(key))
          .toObject()
          .value(QStringLiteral("name"))
          .toString();
    };
    monitor.workspace = workspaceName("specialWorkspace");
    if (monitor.workspace.isEmpty())
      monitor.workspace = workspaceName("activeWorkspace");
    const qreal scale = data.value(QStringLiteral("scale")).toDouble(1.0);
    if (scale <= 0) {
      result.error = QStringLiteral("Invalid scale for monitor %1.").arg(monitor.name);
      return result;
    }
    qreal width = data.value(QStringLiteral("width")).toDouble() / scale;
    qreal height = data.value(QStringLiteral("height")).toDouble() / scale;
    const int transform = data.value(QStringLiteral("transform")).toInt();
    if (transform == 1 || transform == 3 || transform == 5 || transform == 7)
      std::swap(width, height);
    monitor.geometry =
        QRectF(data.value(QStringLiteral("x")).toDouble(),
               data.value(QStringLiteral("y")).toDouble(), width, height);
    direct.append(transform == 0);
    result.monitors.push_back(std::move(monitor));
  }
  // Hyprland answers IPC only after it finishes the copy, so ask meanwhile.
  auto clients = std::async(std::launch::async, [] {
    return run(QStringLiteral("hyprctl"),
               {QStringLiteral("-j"), QStringLiteral("clients")}, nullptr);
  });
  result.error = captureImages(result.monitors, direct);
  result.windows = visibleWindows(clients.get(), result.monitors);
  return result;
}

void Capture::finish(Result &result) {
  m_busy = false;
  // Screens are matched only now, on the GUI thread, so one removed during
  // the capture is never referenced.
  for (auto &monitor : result.monitors) {
    if (!result.error.isEmpty())
      break;
    for (QScreen *screen : QGuiApplication::screens())
      if (screen->name() == monitor.name)
        monitor.screen = screen;
    if (!monitor.screen)
      result.error = QStringLiteral("Qt cannot find monitor %1.").arg(monitor.name);
  }
  if (result.error.isEmpty()) {
    m_monitors = std::move(result.monitors);
    m_windows = std::move(result.windows);
    m_imagesReady = true;
    ++m_generation;
    emit imagesReadyChanged();
  }
  emit finished(result.error);
}

void Capture::clear() {
  m_monitors.clear();
  m_windows.clear();
  m_imagesReady = false;
  emit imagesReadyChanged();
}

QVector<QRectF> Capture::screens() const {
  QVector<QRectF> screens;
  for (const auto &monitor : m_monitors)
    screens.append(monitor.geometry);
  return screens;
}
