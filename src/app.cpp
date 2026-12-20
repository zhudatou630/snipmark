// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "app.h"

#include <LayerShellQt/window.h>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QScreen>
#include <QTimer>

#include <unistd.h>
#include <utility>

namespace {
class CaptureImageProvider final : public QQuickImageProvider {
public:
  explicit CaptureImageProvider(const Capture *capture)
      : QQuickImageProvider(QQuickImageProvider::Image), m_capture(capture) {}

  QImage requestImage(const QString &id, QSize *size, const QSize &) override {
    // "<screen>/<generation>"; the generation only defeats caching.
    bool valid = false;
    const int index = id.section(QLatin1Char('/'), 0, 0).toInt(&valid);
    if (!valid || index < 0 || index >= m_capture->monitors().size())
      return {};
    const QImage &image = m_capture->monitors()[index].image;
    if (size)
      *size = image.size();
    return image;
  }

private:
  const Capture *m_capture;
};

std::unique_ptr<QQuickView> createOverlay(QQmlEngine &engine, QScreen *screen) {
  auto view = std::make_unique<QQuickView>(&engine, nullptr);
  view->setResizeMode(QQuickView::SizeRootObjectToView);
  view->setColor(Qt::transparent);
  view->setFlags(Qt::FramelessWindowHint);
  view->setScreen(screen);
  auto *layer = LayerShellQt::Window::get(view.get());
  layer->setScope(QStringLiteral("snipmark"));
  layer->setLayer(LayerShellQt::Window::LayerOverlay);
  layer->setAnchors(
      LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
      LayerShellQt::Window::AnchorBottom | LayerShellQt::Window::AnchorLeft |
      LayerShellQt::Window::AnchorRight);
  // Ignore the bar's reserved area: the frozen image uses the full output.
  layer->setExclusiveZone(-1);
  layer->setKeyboardInteractivity(
      LayerShellQt::Window::KeyboardInteractivityOnDemand);
  layer->setScreen(screen);
  view->setSource(QUrl(QStringLiteral("qrc:/qt/qml/Snipmark/Overlay.qml")));
  if (view->status() != QQuickView::Ready) {
    qCritical() << "Cannot load Overlay.qml for" << screen->name();
    return {};
  }
  return view;
}
} // namespace

App::App() {
  connect(&m_engine, &QQmlEngine::warnings, this,
          [](const QList<QQmlError> &warnings) {
            for (const auto &warning : warnings)
              qWarning().noquote() << warning.toString();
          });
  QQmlContext *context = m_engine.rootContext();
  context->setContextProperty(QStringLiteral("capture"), &m_capture);
  context->setContextProperty(QStringLiteral("document"), &m_document);
  context->setContextProperty(QStringLiteral("exporter"), &m_exporter);
  m_scroll.install(m_engine);
  context->setContextProperty(QStringLiteral("theme"), &m_theme);
  m_engine.addImageProvider(QStringLiteral("captures"),
                            new CaptureImageProvider(&m_capture));

  // Unmap the overlay as soon as an export starts. Success quits with it
  // still hidden; a failure reports through the status line, which brings
  // the overlay back.
  connect(&m_exporter, &Exporter::exportingChanged, this, [this] {
    if (!m_exporter.exporting())
      return;
    for (const auto &overlay : m_views)
      if (overlay.view->isVisible()) {
        m_hiddenForExport.push_back(overlay.view.get());
        overlay.view->hide();
      }
  });
  connect(&m_exporter, &Exporter::statusChanged, this, [this] {
    // A failed export restores the current capture instead of serving a
    // request queued while it was exporting.
    if (!m_exporter.status().isEmpty())
      m_captureQueued = false;
    if (m_hiddenForExport.empty())
      return;
    for (QWindow *window : m_hiddenForExport)
      window->show();
    m_hiddenForExport.back()->requestActivate();
    m_hiddenForExport.clear();
  });
  connect(&m_exporter, &Exporter::done, this, [this] {
    becomeIdle();
    if (std::exchange(m_captureQueued, false))
      QTimer::singleShot(0, this, &App::captureAndShow);
  });
  connect(&m_exporter, &Exporter::pinRequested, this, &App::pin);
  connect(&m_capture, &Capture::finished, this, [this](const QString &error) {
    if (error.isEmpty() && showOverlay())
      return;
    if (!error.isEmpty())
      qCritical().noquote() << error;
    becomeIdle(1);
  });
  // An overlay for an unplugged output would show a desktop that no longer
  // exists; drop the capture instead.
  connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *screen) {
    for (const auto &monitor : m_capture.monitors())
      if (monitor.screen == screen) {
        becomeIdle();
        return;
      }
  });
  connect(&m_pins, &PinnedImages::countChanged, this, [this] {
    if (m_pins.count() == 0 && !capturing())
      QTimer::singleShot(0, this, [this] {
        if (!capturing() && m_pins.count() == 0)
          QCoreApplication::quit();
      });
  });
}

App::~App() {
  m_requests.reset();
  if (!m_ownedSocket.empty())
    unlink(m_ownedSocket.c_str());
  if (m_listener >= 0)
    close(m_listener);
  if (m_socketLock >= 0)
    close(m_socketLock);
}

bool App::start() {
  // Listen from the first capture on, so a second launch while the overlay
  // is up closes it instead of capturing the overlay.
  if (!m_requests && listenForCaptures() == ListenResult::AlreadyRunning) {
    // Another launch won the socket while this one was starting Qt.
    if (forwardCaptureRequest(instanceSocketPath())) {
      QTimer::singleShot(0, this, &QCoreApplication::quit);
      return true;
    }
    // The owner may have exited without answering.
    if (listenForCaptures() == ListenResult::AlreadyRunning)
      return false;
  }
  m_capture.start();
  for (QScreen *screen : QGuiApplication::screens())
    if (!viewFor(screen))
      return false;
  return true;
}

bool App::capturing() const {
  return m_capture.busy() || m_exporter.exporting() ||
         (m_activeView && m_activeView->isVisible());
}

QQuickView *App::viewFor(QScreen *screen) {
  // Qt moves the view of an unplugged output elsewhere; it is no use.
  std::erase_if(m_views, [](const Overlay &overlay) { return !overlay.screen; });
  for (const auto &overlay : m_views)
    if (overlay.screen == screen)
      return overlay.view.get();
  auto view = createOverlay(m_engine, screen);
  if (!view)
    return nullptr;
  m_views.push_back({screen, std::move(view)});
  return m_views.back().view.get();
}

bool App::showOverlay() {
  const auto &monitors = m_capture.monitors();
  if (m_pins.count() > 0 && !m_pinWindows.setMonitors(monitors)) {
    qWarning() << "Cannot update pinned screenshot outputs";
    return false;
  }
  m_document.reset(m_capture.screens(), m_capture.windows());
  for (int i = 0; i < monitors.size(); ++i) {
    QQuickView *view = viewFor(monitors[i].screen);
    if (!view)
      return false;
    QQuickItem *root = view->rootObject();
    root->setProperty("screenIndex", i);
    root->setProperty("screenRect", monitors[i].geometry);
    QMetaObject::invokeMethod(root, "resetForCapture");
    view->show();
    m_activeView = view;
  }
  m_activeView->requestActivate();
  return true;
}

void App::captureAndShow() {
  if (capturing()) {
    // The same hotkey closes an open overlay, as Esc does; a capture still
    // being taken shows its overlay first.
    if (m_exporter.exporting())
      m_captureQueued = true;
    else if (m_activeView && m_activeView->isVisible())
      m_exporter.cancel();
    return;
  }
  m_pinWindows.setSuspended(true);
  // Commit the hidden pin surfaces before taking the next screenshot.
  QGuiApplication::sync();
  // A process kept alive by pins follows theme changes between captures.
  m_theme.reload();
  if (!start())
    becomeIdle();
}

void App::becomeIdle(int exitCode) {
  for (const auto &overlay : m_views)
    overlay.view->hide();
  m_activeView = nullptr;
  // Clearing the status must not reveal what an export hid.
  m_hiddenForExport.clear();
  m_scroll.cancel();
  m_exporter.clearCanvas();
  m_document.saveSettings();
  m_document.reset();
  m_capture.clear();
  m_exporter.clearStatus();
  m_pinWindows.setSuspended(false);
  if (m_pins.count() == 0 && !m_captureQueued)
    QCoreApplication::exit(exitCode);
}

void App::pin(const QImage &image, const QRectF &rect) {
  if (!m_pinWindows.setMonitors(m_capture.monitors())) {
    m_exporter.finishPin(false);
    return;
  }
  const bool longImage = m_scroll.active() || m_exporter.canvasScreen() >= 0;
  const bool added = m_pins.add(image, rect, longImage) >= 0;
  // Retry: the socket may have been taken at start by a process now gone.
  if (added && !m_requests)
    listenForCaptures();
  m_exporter.finishPin(added);
}

// Later launches hand their capture to this process, which closes its
// overlay or, once pins keep it alive, hides them from the new capture.
ListenResult App::listenForCaptures() {
  std::string error;
  const std::string path = instanceSocketPath();
  const auto result =
      listenForCaptureRequests(path, &m_listener, &m_socketLock, &error);
  if (result != ListenResult::Listening) {
    if (!error.empty())
      qWarning().noquote() << QString::fromStdString(error);
    return result;
  }
  m_ownedSocket = path;
  m_requests = std::make_unique<QSocketNotifier>(m_listener, QSocketNotifier::Read);
  connect(m_requests.get(), &QSocketNotifier::activated, this, [this] {
    // Draining every queued request coalesces repeated presses.
    if (takeCaptureRequests(m_listener) > 0)
      captureAndShow();
  });
  return result;
}
