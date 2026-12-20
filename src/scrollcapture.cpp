// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "scrollcapture.h"
#include "capture.h"
#include "document.h"
#include "exporter.h"
#include "screencapture.h"
#include "scrollstitch.h"

#include <LayerShellQt/window.h>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <thread>

namespace {
class PreviewProvider final : public QQuickImageProvider {
public:
  explicit PreviewProvider(const QImage &preview)
      : QQuickImageProvider(Image), m_preview(preview) {}
  QImage requestImage(const QString &, QSize *size, const QSize &) override {
    if (size)
      *size = m_preview.size();
    return m_preview;
  }

private:
  const QImage &m_preview;
};
} // namespace

// The session is also the receiver of queued previews, so cancelling drops
// outstanding updates rather than letting them land on the next capture.
struct ScrollCapture::Session : QObject {
  QPointer<QQuickWindow> window;
  ScrollStitch stitch;
  std::atomic_bool stop{false};
  std::thread worker;

  void halt() {
    stop = true;
    if (worker.joinable())
      worker.join();
  }
  ~Session() override { halt(); }
};

ScrollCapture::ScrollCapture(const Capture *capture, const Document *document,
                             Exporter *exporter)
    : m_capture(capture), m_document(document), m_exporter(exporter) {
  connect(exporter, &Exporter::statusChanged, this, [this] {
    if (active() && !m_exporter->status().isEmpty())
      setStatus(m_exporter->status());
  });
}

ScrollCapture::~ScrollCapture() = default;

void ScrollCapture::install(QQmlEngine &engine) {
  engine.rootContext()->setContextProperty(QStringLiteral("scrollCapture"),
                                           this);
  engine.addImageProvider(QStringLiteral("scroll"),
                          new PreviewProvider(m_preview));
}

void ScrollCapture::setStatus(const QString &message) {
  if (message == m_status)
    return;
  m_status = message;
  emit statusChanged();
}

QString ScrollCapture::start(QQuickWindow *window, bool panelFits) {
  if (active() || !window || !m_document->selected() || m_exporter->exporting())
    return {};
  if (m_document->adjustingSelection())
    return QStringLiteral("Release the mouse first.");
  if (m_document->annotationCount() || m_document->drawing())
    return QStringLiteral("Scroll before annotating.");
  const int index = m_document->toolbarScreen();
  if (index < 0 || index >= m_capture->monitors().size())
    return {};
  const auto &monitor = m_capture->monitors()[index];
  const QRectF selection = m_document->selection();
  if (!monitor.geometry.contains(selection) ||
      monitor.screen != window->screen())
    return QStringLiteral("Select within one monitor.");
  if (std::min(selection.width(), selection.height()) < 64 ||
      std::max(selection.width(), selection.height()) < 128)
    return QStringLiteral("Minimum: 64 × 128 or 128 × 64");
  if (!panelFits)
    return QStringLiteral("Leave room for the preview.");
  m_exporter->clearStatus();
  m_session = std::make_unique<Session>();
  Session *session = m_session.get();
  session->window = window;
  m_documentIndex = index;
  const QRectF region = selection.translated(-monitor.geometry.topLeft());
  // The hole passes wheel events to the page; keep Esc on the overlay.
  LayerShellQt::Window::get(window)->setKeyboardInteractivity(
      LayerShellQt::Window::KeyboardInteractivityExclusive);
  window->setMask(QRegion(QRect(QPoint(), window->size())) -
                  region.toAlignedRect());
  emit activeChanged();

  // Wait for the transparent hole to reach the compositor before sampling.
  connect(
      window, &QQuickWindow::frameSwapped, session,
      [this, session, name = monitor.name, region,
       size = monitor.geometry.size()] {
        QTimer::singleShot(80, session, [this, session, name, region, size] {
          if (session->stop)
            return;
          session->worker = std::thread(&ScrollCapture::run, this, name, region,
                                        size, session);
        });
      },
      Qt::SingleShotConnection);
  window->update();
  return {};
}

void ScrollCapture::run(const QString &name, const QRectF &region,
                        const QSizeF &size, Session *session) {
  const auto report = [this, session](const QString &message) {
    QMetaObject::invokeMethod(session, [this, session, message] {
      if (!session->stop)
        setStatus(message);
    });
  };
  const QString error =
      streamRegion(name, region, size, session->stop, [&](const QImage &frame) {
        const auto result = session->stitch.append(frame);
        if (result == ScrollStitch::Result::Full) {
          report(QStringLiteral("Size limit reached"));
          return false;
        }
        if (result == ScrollStitch::Result::Retry) {
          report(QStringLiteral("Scroll back slowly"));
        } else if (result == ScrollStitch::Result::Unchanged) {
          report({});
        } else if (result == ScrollStitch::Result::Added) {
          const QSize dimensions = session->stitch.size();
          const QImage preview = session->stitch.preview(360, 360);
          QMetaObject::invokeMethod(session,
                                    [this, session, dimensions, preview] {
                                      if (session->stop)
                                        return;
                                      m_size = dimensions;
                                      m_preview = preview;
                                      ++m_revision;
                                      emit previewChanged();
                                      setStatus({});
                                    });
        }
        return !session->stop;
      });
  if (!error.isEmpty())
    report(error);
}

void ScrollCapture::cancel() {
  if (!active())
    return;
  if (m_session->window) {
    m_session->window->setMask({});
    LayerShellQt::Window::get(m_session->window)->setKeyboardInteractivity(
        LayerShellQt::Window::KeyboardInteractivityOnDemand);
  }
  m_session.reset();
  m_preview = {};
  m_size = {0, 0};
  m_exporter->clearStatus();
  setStatus({});
  emit activeChanged();
  emit previewChanged();
}

QImage ScrollCapture::finish() {
  if (!ready() || m_exporter->exporting())
    return {};
  m_session->halt();
  const QImage image = m_session->stitch.image();
  if (image.isNull())
    setStatus(QStringLiteral("Cannot assemble the long image."));
  return image;
}

QRectF ScrollCapture::imageRect(const QImage &image) const {
  const auto &monitor = m_capture->monitors()[m_documentIndex];
  const qreal scale = monitor.image.width() / monitor.geometry.width();
  return QRectF(m_document->selection().topLeft(), QSizeF(image.size()) / scale);
}

void ScrollCapture::copy() { m_exporter->copyImage(finish()); }

void ScrollCapture::save() { m_exporter->saveImage(finish()); }

void ScrollCapture::edit() {
  const QImage image = finish();
  if (image.isNull())
    return;
  const QRectF rect = imageRect(image);
  const int screen = screenIndex();
  cancel();
  m_exporter->startCanvas(image, rect, screen);
}

void ScrollCapture::pin() {
  const QImage image = finish();
  if (!image.isNull())
    m_exporter->pinImage(image, imageRect(image));
}
