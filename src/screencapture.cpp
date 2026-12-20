// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#include "screencapture.h"

#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"

#include <QDeadlineTimer>
#include <QRect>
#include <QtGlobal>

#include <wayland-client.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace {
struct Output {
  wl_output *output = nullptr;
  QString name;
};

struct Capture {
  wl_shm *shm = nullptr;
  ext_image_capture_source_v1 *source = nullptr;
  ext_image_copy_capture_session_v1 *session = nullptr;
  ext_image_copy_capture_frame_v1 *frame = nullptr;
  wl_buffer *buffer = nullptr;
  void *pixels = MAP_FAILED;
  size_t size = 0;
  int width = 0;
  int height = 0;
  bool xrgb = false;
  bool argb = false;
  bool ready = false;
  bool finished = false;
  uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
};

void releaseBuffer(Capture *capture) {
  if (capture->buffer)
    wl_buffer_destroy(capture->buffer);
  if (capture->pixels != MAP_FAILED)
    munmap(capture->pixels, capture->size);
  capture->buffer = nullptr;
  capture->pixels = MAP_FAILED;
}

// Maps a shm buffer of the capture's size and format; false on failure.
bool allocateBuffer(Capture *capture) {
  const int stride = capture->width * 4;
  capture->size = size_t(stride) * size_t(capture->height);
  const int fd = memfd_create("snipmark", MFD_CLOEXEC);
  if (fd < 0 || ftruncate(fd, off_t(capture->size)) != 0) {
    if (fd >= 0)
      close(fd);
    return false;
  }
  capture->pixels = mmap(nullptr, capture->size, PROT_READ | PROT_WRITE,
                         MAP_SHARED, fd, 0);
  if (capture->pixels == MAP_FAILED) {
    close(fd);
    return false;
  }
  wl_shm_pool *pool = wl_shm_create_pool(capture->shm, fd, int(capture->size));
  capture->buffer = wl_shm_pool_create_buffer(
      pool, 0, capture->width, capture->height, stride,
      capture->xrgb ? WL_SHM_FORMAT_XRGB8888 : WL_SHM_FORMAT_ARGB8888);
  wl_shm_pool_destroy(pool);
  close(fd);
  return true;
}

struct Connection {
  wl_display *display = nullptr;
  wl_registry *registry = nullptr;
  wl_shm *shm = nullptr;
  ext_output_image_capture_source_manager_v1 *sources = nullptr;
  ext_image_copy_capture_manager_v1 *copier = nullptr;
  std::vector<std::unique_ptr<Output>> outputs;
  std::vector<std::unique_ptr<Capture>> captures;

  ~Connection() {
    for (const auto &capture : captures) {
      if (!capture)
        continue;
      if (capture->frame)
        ext_image_copy_capture_frame_v1_destroy(capture->frame);
      if (capture->session)
        ext_image_copy_capture_session_v1_destroy(capture->session);
      if (capture->source)
        ext_image_capture_source_v1_destroy(capture->source);
      releaseBuffer(capture.get());
    }
    for (const auto &output : outputs)
      wl_output_release(output->output);
    if (copier)
      ext_image_copy_capture_manager_v1_destroy(copier);
    if (sources)
      ext_output_image_capture_source_manager_v1_destroy(sources);
    if (shm)
      wl_shm_destroy(shm);
    if (registry)
      wl_registry_destroy(registry);
    if (display)
      wl_display_disconnect(display);
  }
};

void outputGeometry(void *, wl_output *, int32_t, int32_t, int32_t, int32_t,
                    int32_t, const char *, const char *, int32_t) {}
void outputMode(void *, wl_output *, uint32_t, int32_t, int32_t, int32_t) {}
void outputDone(void *, wl_output *) {}
void outputScale(void *, wl_output *, int32_t) {}
void outputName(void *data, wl_output *, const char *name) {
  static_cast<Output *>(data)->name = QString::fromUtf8(name);
}
void outputDescription(void *, wl_output *, const char *) {}
const wl_output_listener outputListener = {
    outputGeometry, outputMode, outputDone,
    outputScale,    outputName, outputDescription};

void registryGlobal(void *data, wl_registry *registry, uint32_t name,
                    const char *interface, uint32_t version) {
  auto *connection = static_cast<Connection *>(data);
  if (std::strcmp(interface, wl_shm_interface.name) == 0) {
    connection->shm = static_cast<wl_shm *>(
        wl_registry_bind(registry, name, &wl_shm_interface, 1));
  } else if (std::strcmp(interface, wl_output_interface.name) == 0 &&
             version >= 4) {
    // Version 4 is the first to announce the connector name hyprctl reports.
    auto output = std::make_unique<Output>();
    output->output = static_cast<wl_output *>(
        wl_registry_bind(registry, name, &wl_output_interface, 4));
    wl_output_add_listener(output->output, &outputListener, output.get());
    connection->outputs.push_back(std::move(output));
  } else if (std::strcmp(interface,
                         ext_output_image_capture_source_manager_v1_interface
                             .name) == 0) {
    connection->sources =
        static_cast<ext_output_image_capture_source_manager_v1 *>(
            wl_registry_bind(
                registry, name,
                &ext_output_image_capture_source_manager_v1_interface, 1));
  } else if (std::strcmp(interface,
                         ext_image_copy_capture_manager_v1_interface.name) ==
             0) {
    connection->copier = static_cast<ext_image_copy_capture_manager_v1 *>(
        wl_registry_bind(registry, name,
                         &ext_image_copy_capture_manager_v1_interface, 1));
  }
}
void registryGlobalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registryListener = {registryGlobal,
                                               registryGlobalRemove};

void frameTransform(void *data, ext_image_copy_capture_frame_v1 *,
                    uint32_t transform) {
  static_cast<Capture *>(data)->transform = transform;
}
void frameDamage(void *, ext_image_copy_capture_frame_v1 *, int32_t, int32_t,
                 int32_t, int32_t) {}
void framePresentationTime(void *, ext_image_copy_capture_frame_v1 *,
                           uint32_t, uint32_t, uint32_t) {}
void frameReady(void *data, ext_image_copy_capture_frame_v1 *) {
  auto *capture = static_cast<Capture *>(data);
  capture->ready = true;
  capture->finished = true;
}
void frameFailed(void *data, ext_image_copy_capture_frame_v1 *, uint32_t) {
  static_cast<Capture *>(data)->finished = true;
}
const ext_image_copy_capture_frame_v1_listener frameListener = {
    frameTransform, frameDamage, framePresentationTime, frameReady,
    frameFailed};

// Constraints re-sent after the frame exists describe a buffer this one-shot
// capture never allocates; the frame already wraps its own mapping's size.
void sessionBufferSize(void *data, ext_image_copy_capture_session_v1 *,
                       uint32_t width, uint32_t height) {
  auto *capture = static_cast<Capture *>(data);
  if (capture->frame)
    return;
  capture->width = int(width);
  capture->height = int(height);
}
void sessionShmFormat(void *data, ext_image_copy_capture_session_v1 *,
                      uint32_t format) {
  auto *capture = static_cast<Capture *>(data);
  if (capture->frame)
    return;
  if (format == WL_SHM_FORMAT_XRGB8888)
    capture->xrgb = true;
  else if (format == WL_SHM_FORMAT_ARGB8888)
    capture->argb = true;
}
void sessionDmabufDevice(void *, ext_image_copy_capture_session_v1 *,
                         wl_array *) {}
void sessionDmabufFormat(void *, ext_image_copy_capture_session_v1 *,
                         uint32_t, wl_array *) {}
void sessionDone(void *data, ext_image_copy_capture_session_v1 *session) {
  auto *capture = static_cast<Capture *>(data);
  // Constraints may be re-sent; one frame is all a screenshot needs.
  if (capture->frame || capture->finished)
    return;
  if ((!capture->xrgb && !capture->argb) || capture->width <= 0 ||
      capture->height <= 0) {
    capture->finished = true;
    return;
  }
  if (!allocateBuffer(capture)) {
    capture->finished = true;
    return;
  }
  capture->frame = ext_image_copy_capture_session_v1_create_frame(session);
  ext_image_copy_capture_frame_v1_add_listener(capture->frame, &frameListener,
                                               capture);
  ext_image_copy_capture_frame_v1_attach_buffer(capture->frame,
                                                capture->buffer);
  ext_image_copy_capture_frame_v1_damage_buffer(
      capture->frame, 0, 0, capture->width, capture->height);
  ext_image_copy_capture_frame_v1_capture(capture->frame);
}
void sessionStopped(void *data, ext_image_copy_capture_session_v1 *) {
  static_cast<Capture *>(data)->finished = true;
}
const ext_image_copy_capture_session_v1_listener sessionListener = {
    sessionBufferSize, sessionShmFormat, sessionDmabufDevice,
    sessionDmabufFormat, sessionDone, sessionStopped};

bool allFinished(const Connection &connection) {
  for (const auto &capture : connection.captures)
    if (capture && !capture->finished)
      return false;
  return true;
}

// Waits up to timeoutMs for events and dispatches them; false once the
// connection is broken.
bool dispatchFor(wl_display *display, int timeoutMs) {
  while (wl_display_prepare_read(display) != 0)
    if (wl_display_dispatch_pending(display) < 0)
      return false;
  wl_display_flush(display);
  pollfd descriptor{wl_display_get_fd(display), POLLIN, 0};
  const int ready = poll(&descriptor, 1, timeoutMs);
  if (ready <= 0) {
    wl_display_cancel_read(display);
    return ready == 0 || errno == EINTR;
  }
  return wl_display_read_events(display) >= 0 &&
         wl_display_dispatch_pending(display) >= 0;
}

void dispatchUntilFinished(Connection &connection, int timeoutMs) {
  const QDeadlineTimer deadline(timeoutMs);
  while (!allFinished(connection) && !deadline.hasExpired())
    if (!dispatchFor(connection.display,
                     int(qMax<qint64>(0, deadline.remainingTime()))))
      return;
}

// Binds the globals and learns output names; false if capture is impossible.
bool connectGlobals(Connection &connection) {
  connection.display = wl_display_connect(nullptr);
  if (!connection.display)
    return false;
  connection.registry = wl_display_get_registry(connection.display);
  wl_registry_add_listener(connection.registry, &registryListener,
                           &connection);
  // The first roundtrip binds globals; the second delivers output names.
  return wl_display_roundtrip(connection.display) >= 0 && connection.shm &&
         connection.sources && connection.copier &&
         wl_display_roundtrip(connection.display) >= 0;
}

// Session and frame state of streamRegion(); the Capture owns the objects.
struct Stream {
  Capture *capture = nullptr;
  // Constraints being announced, and the last complete batch.
  int offeredWidth = 0;
  int offeredHeight = 0;
  bool offeredXrgb = false;
  bool offeredArgb = false;
  int width = 0;
  int height = 0;
  bool xrgb = false;
  bool argb = false;
  bool constrained = false;
  // The frame in flight.
  QRect crop;
  bool sawDamage = false;
  bool damaged = false;
  bool ready = false;
  bool failed = false;
  uint32_t failure = 0;
  uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
};

void streamBufferSize(void *data, ext_image_copy_capture_session_v1 *,
                      uint32_t width, uint32_t height) {
  auto *stream = static_cast<Stream *>(data);
  stream->offeredWidth = int(width);
  stream->offeredHeight = int(height);
}
void streamShmFormat(void *data, ext_image_copy_capture_session_v1 *,
                     uint32_t format) {
  auto *stream = static_cast<Stream *>(data);
  if (format == WL_SHM_FORMAT_XRGB8888)
    stream->offeredXrgb = true;
  else if (format == WL_SHM_FORMAT_ARGB8888)
    stream->offeredArgb = true;
}
void streamDone(void *data, ext_image_copy_capture_session_v1 *) {
  auto *stream = static_cast<Stream *>(data);
  stream->width = stream->offeredWidth;
  stream->height = stream->offeredHeight;
  stream->xrgb = stream->offeredXrgb;
  stream->argb = stream->offeredArgb;
  stream->offeredXrgb = stream->offeredArgb = false;
  stream->constrained = true;
}
void streamStopped(void *data, ext_image_copy_capture_session_v1 *) {
  static_cast<Stream *>(data)->capture->finished = true;
}
const ext_image_copy_capture_session_v1_listener streamSessionListener = {
    streamBufferSize, streamShmFormat, sessionDmabufDevice,
    sessionDmabufFormat, streamDone, streamStopped};

void streamTransform(void *data, ext_image_copy_capture_frame_v1 *,
                     uint32_t transform) {
  static_cast<Stream *>(data)->transform = transform;
}
void streamDamage(void *data, ext_image_copy_capture_frame_v1 *, int32_t x,
                  int32_t y, int32_t width, int32_t height) {
  auto *stream = static_cast<Stream *>(data);
  stream->sawDamage = true;
  if (QRect(x, y, width, height).intersects(stream->crop))
    stream->damaged = true;
}
void streamReady(void *data, ext_image_copy_capture_frame_v1 *) {
  static_cast<Stream *>(data)->ready = true;
}
void streamFailed(void *data, ext_image_copy_capture_frame_v1 *,
                  uint32_t reason) {
  auto *stream = static_cast<Stream *>(data);
  stream->failed = true;
  stream->failure = reason;
}
const ext_image_copy_capture_frame_v1_listener streamFrameListener = {
    streamTransform, streamDamage, framePresentationTime, streamReady,
    streamFailed};
} // namespace

QList<QImage> captureOutputs(const QStringList &names, int timeoutMs) {
  QList<QImage> images(names.size());
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
  // XRGB8888 shares QImage::Format_RGB32's layout only on little-endian hosts.
  Connection connection;
  if (!connectGlobals(connection))
    return images;

  connection.captures.resize(names.size());
  for (int i = 0; i < names.size(); ++i) {
    for (const auto &output : connection.outputs) {
      if (output->name != names[i])
        continue;
      auto capture = std::make_unique<Capture>();
      capture->shm = connection.shm;
      capture->source = ext_output_image_capture_source_manager_v1_create_source(
          connection.sources, output->output);
      // Options 0: no paint_cursors, so the pointer stays out of the frame.
      capture->session = ext_image_copy_capture_manager_v1_create_session(
          connection.copier, capture->source, 0);
      ext_image_copy_capture_session_v1_add_listener(
          capture->session, &sessionListener, capture.get());
      connection.captures[i] = std::move(capture);
      break;
    }
  }
  dispatchUntilFinished(connection, timeoutMs);

  for (int i = 0; i < names.size(); ++i) {
    Capture *capture = connection.captures[i].get();
    // Rotated or flipped buffers are left to grim, which already handles them.
    if (!capture || !capture->ready ||
        capture->transform != WL_OUTPUT_TRANSFORM_NORMAL)
      continue;
    // Hand the mapping to QImage so the pixels are never copied or converted.
    // An output is opaque, so an ARGB8888 buffer's alpha is ignored just as
    // grim's PPM output dropped it; honoring it could make a screenshot
    // transparent wherever the compositor leaves alpha at zero.
    void *pixels = capture->pixels;
    const size_t size = capture->size;
    capture->pixels = MAP_FAILED;
    // Format_RGB32 promises 0xff alpha but QPainter copies the byte as is,
    // so an X byte of zero would export a transparent screenshot.
    auto *pixel = static_cast<quint32 *>(pixels);
    for (size_t i = 0, count = size / 4; i < count; ++i)
      pixel[i] |= 0xff000000u;
    images[i] = QImage(
        static_cast<uchar *>(pixels), capture->width, capture->height,
        capture->width * 4, QImage::Format_RGB32,
        [](void *info) {
          auto *mapping = static_cast<std::pair<void *, size_t> *>(info);
          munmap(mapping->first, mapping->second);
          delete mapping;
        },
        new std::pair<void *, size_t>(pixels, size));
  }
#else
  Q_UNUSED(names)
  Q_UNUSED(timeoutMs)
#endif
  return images;
}

QString streamRegion(const QString &outputName, const QRectF &relativeRegion,
                     const QSizeF &logicalOutputSize,
                     const std::atomic_bool &stop,
                     const std::function<bool(const QImage &)> &consume) {
#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
  // Each poll is this short so a static output, which yields no frames,
  // still notices stop promptly.
  constexpr int stopCheckMs = 20;
  // shortcut: one shm buffer copied by the CPU caps copies near 30 fps,
  // switch to dmabuf if full-output copies ever cost too much.
  constexpr int frameIntervalMs = 33;
  if (logicalOutputSize.isEmpty() || relativeRegion.isEmpty())
    return QStringLiteral("The capture region is empty.");
  Connection connection;
  if (!connectGlobals(connection))
    return QStringLiteral("The compositor cannot copy outputs.");
  wl_output *output = nullptr;
  for (const auto &candidate : connection.outputs)
    if (candidate->name == outputName)
      output = candidate->output;
  if (!output || outputName.isEmpty())
    return QStringLiteral("Cannot find monitor %1.").arg(outputName);

  connection.captures.push_back(std::make_unique<Capture>());
  Capture *capture = connection.captures.back().get();
  capture->shm = connection.shm;
  Stream stream;
  stream.capture = capture;
  capture->source = ext_output_image_capture_source_manager_v1_create_source(
      connection.sources, output);
  // Options 0: no paint_cursors, so the pointer stays out of the frame.
  capture->session = ext_image_copy_capture_manager_v1_create_session(
      connection.copier, capture->source, 0);
  ext_image_copy_capture_session_v1_add_listener(
      capture->session, &streamSessionListener, &stream);

  // A fresh buffer's first frame is delivered whatever its damage says.
  bool fresh = true;
  QDeadlineTimer next(0);
  while (!stop) {
    if (capture->finished)
      return QStringLiteral("The compositor stopped copying monitor %1.")
          .arg(outputName);
    if (!capture->frame && stream.constrained && next.hasExpired()) {
      if (!capture->buffer || capture->width != stream.width ||
          capture->height != stream.height || capture->xrgb != stream.xrgb ||
          capture->argb != stream.argb) {
        releaseBuffer(capture);
        if ((!stream.xrgb && !stream.argb) || stream.width <= 0 ||
            stream.height <= 0)
          return QStringLiteral("Monitor %1 offers no usable pixel format.")
              .arg(outputName);
        capture->width = stream.width;
        capture->height = stream.height;
        capture->xrgb = stream.xrgb;
        capture->argb = stream.argb;
        if (!allocateBuffer(capture))
          return QStringLiteral("Cannot allocate a capture buffer.");
        const qreal sx = capture->width / logicalOutputSize.width();
        const qreal sy = capture->height / logicalOutputSize.height();
        // The inset keeps float noise from adding a row or column of pixels.
        stream.crop = QRectF(relativeRegion.x() * sx, relativeRegion.y() * sy,
                             relativeRegion.width() * sx,
                             relativeRegion.height() * sy)
                          .adjusted(1e-3, 1e-3, -1e-3, -1e-3)
                          .toAlignedRect()
                          .intersected(QRect(0, 0, capture->width,
                                             capture->height));
        if (stream.crop.isEmpty())
          return QStringLiteral("The capture region lies outside monitor %1.")
              .arg(outputName);
        fresh = true;
      }
      stream.sawDamage = stream.damaged = stream.ready = stream.failed = false;
      capture->frame = ext_image_copy_capture_session_v1_create_frame(
          capture->session);
      ext_image_copy_capture_frame_v1_add_listener(
          capture->frame, &streamFrameListener, &stream);
      ext_image_copy_capture_frame_v1_attach_buffer(capture->frame,
                                                    capture->buffer);
      // Only the selection must be current; the compositor adds its damage.
      ext_image_copy_capture_frame_v1_damage_buffer(
          capture->frame, stream.crop.x(), stream.crop.y(),
          stream.crop.width(), stream.crop.height());
      ext_image_copy_capture_frame_v1_capture(capture->frame);
      next = QDeadlineTimer(frameIntervalMs);
    }
    if (!dispatchFor(connection.display, stopCheckMs))
      return QStringLiteral("Lost the connection to the compositor.");
    if (!capture->frame || (!stream.ready && !stream.failed))
      continue;
    ext_image_copy_capture_frame_v1_destroy(capture->frame);
    capture->frame = nullptr;
    if (stream.failed) {
      // A mode change fails the frame and announces new constraints.
      if (stream.failure ==
          EXT_IMAGE_COPY_CAPTURE_FRAME_V1_FAILURE_REASON_BUFFER_CONSTRAINTS) {
        releaseBuffer(capture);
        continue;
      }
      return QStringLiteral("Copying monitor %1 failed.").arg(outputName);
    }
    // shortcut: rotated or flipped buffers are refused, map the crop
    // through the transform if such monitors must be streamed.
    if (stream.transform != WL_OUTPUT_TRANSFORM_NORMAL)
      return QStringLiteral("Cannot stream rotated or flipped monitor %1.")
          .arg(outputName);
    // A frame without any damage event is from a compositor that does not
    // report damage, so it may have changed.
    if (!fresh && stream.sawDamage && !stream.damaged)
      continue;
    fresh = false;
    QImage image =
        QImage(static_cast<const uchar *>(capture->pixels), capture->width,
               capture->height, capture->width * 4, QImage::Format_RGB32)
            .copy(stream.crop);
    if (image.isNull())
      return QStringLiteral("Cannot copy the capture region.");
    // Opaque like captureOutputs(): the X byte may be zero.
    for (int y = 0; y < image.height(); ++y) {
      auto *line = reinterpret_cast<quint32 *>(image.scanLine(y));
      for (int x = 0; x < image.width(); ++x)
        line[x] |= 0xff000000u;
    }
    if (!consume(image))
      return {};
  }
  return {};
#else
  Q_UNUSED(outputName)
  Q_UNUSED(relativeRegion)
  Q_UNUSED(logicalOutputSize)
  Q_UNUSED(stop)
  Q_UNUSED(consume)
  return QStringLiteral("Live capture needs a little-endian host.");
#endif
}
