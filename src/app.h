// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "capture.h"
#include "document.h"
#include "exporter.h"
#include "instancesocket.h"
#include "pinnedimages.h"
#include "pinnedwindows.h"
#include "scrollcapture.h"
#include "theme.h"

#include <QQmlEngine>
#include <QQuickView>
#include <QSocketNotifier>

#include <memory>
#include <string>
#include <vector>

// One capture after another: shows the overlay on every monitor, hides it
// while exporting, and takes later launches over a socket; once a pin exists
// it keeps running, so its pins stay out of their captures.
class App final : public QObject {
  Q_OBJECT
public:
  App();
  ~App() override;
  // Forward to a concurrent launch or start capturing while the overlay loads.
  bool start();

private:
  void captureAndShow();
  // The overlay on screen, made on first use.
  QQuickView *viewFor(QScreen *screen);
  bool showOverlay();
  // Quits with exitCode unless pins or a queued capture keep it running.
  void becomeIdle(int exitCode = 0);
  void pin(const QImage &image, const QRectF &rect);
  ListenResult listenForCaptures();
  bool capturing() const;

  Capture m_capture;
  Document m_document;
  Exporter m_exporter{&m_capture, &m_document};
  ScrollCapture m_scroll{&m_capture, &m_document, &m_exporter};
  Theme m_theme;
  QQmlEngine m_engine;
  PinnedImages m_pins;
  PinnedWindows m_pinWindows{&m_engine, &m_pins};
  struct Overlay {
    QPointer<QScreen> screen;
    std::unique_ptr<QQuickView> view;
  };
  std::vector<Overlay> m_views;
  // The overlay with keyboard focus while one is shown.
  QQuickView *m_activeView = nullptr;
  // Overlays an export hid; a failure shows them again.
  std::vector<QWindow *> m_hiddenForExport;
  // A launch during an export asks for the next capture; it waits for done().
  bool m_captureQueued = false;
  int m_listener = -1;
  int m_socketLock = -1;
  std::string m_ownedSocket;
  std::unique_ptr<QSocketNotifier> m_requests;
};
