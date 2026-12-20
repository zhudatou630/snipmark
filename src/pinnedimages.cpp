// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#include "pinnedimages.h"
#include "clipboard.h"

#include <QDebug>
#include <QThread>
#include <algorithm>
#include <limits>

PinnedImages::PinnedImages(QObject *parent) : QAbstractListModel(parent) {}

PinnedImages::~PinnedImages() {
  // Closing the last pin quits right away; let a pending copy reach wl-copy.
  for (QThread *thread : findChildren<QThread *>())
    thread->wait();
}

int PinnedImages::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : count();
}

QVariant PinnedImages::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= count())
    return {};
  const auto &pin = m_images[index.row()];
  switch (role) {
  case IdRole:
    return pin.id;
  case RectRole:
    return pin.rect;
  case SourceRole:
    return QStringLiteral("image://pins/%1").arg(pin.id);
  case OrderRole:
    return pin.order;
  case SizeRole:
    return pin.image.size();
  default:
    return {};
  }
}

QHash<int, QByteArray> PinnedImages::roleNames() const {
  return {{IdRole, "imageId"},
          {RectRole, "imageRect"},
          {SourceRole, "imageSource"},
          {OrderRole, "stackingOrder"},
          {SizeRole, "imageSize"}};
}

int PinnedImages::rowForId(int id) const {
  for (int row = 0; row < count(); ++row)
    if (m_images[row].id == id)
      return row;
  return -1;
}

QImage PinnedImages::image(int id) const {
  const int row = rowForId(id);
  return row >= 0 ? m_images[row].image : QImage();
}

QRectF PinnedImages::geometry(int id) const {
  const int row = rowForId(id);
  return row >= 0 ? m_images[row].rect : QRectF();
}

// When a zoomed pin fills an axis, pan the image, not its controls.
QRectF PinnedImages::controlBounds(QRectF rect, const QRectF &screen) const {
  if (rect.height() > screen.height() && rect.top() < screen.top() &&
      rect.bottom() >= screen.top() + 60)
    rect.moveTop(screen.top());
  if (rect.width() > screen.width() && rect.right() > screen.right() &&
      rect.left() <= screen.right() - 60)
    rect.moveRight(screen.right());
  return rect;
}

QRectF PinnedImages::closeRect(const QRectF &rect) {
  // Keep the button usable even for a screenshot smaller than the button; a
  // pin it would cover completely gets it beside the pin, so it stays draggable.
  const bool tiny = rect.width() <= 28 && rect.height() <= 28;
  return QRectF(tiny ? rect.right() : rect.right() - 28, rect.top(), 28, 28);
}

QRectF PinnedImages::copyRect(const QRectF &rect, const QRectF &screen) {
  if (rect.width() >= 84 && rect.height() >= 28)
    return QRectF(rect.right() - 60, rect.top(), 28, 28);
  const QRectF close = closeRect(rect);
  return close.translated(0, close.bottom() + 32 > screen.bottom() ? -32 : 32);
}

QRectF PinnedImages::reachable(const QRectF &rect) const {
  if (m_screens.isEmpty())
    return rect;
  const QRectF button = closeRect(rect);
  QRectF best = rect;
  qreal nearest = std::numeric_limits<qreal>::max();
  for (const auto &screen : m_screens) {
    if (screen.contains(closeRect(controlBounds(rect, screen))))
      return rect;
    const qreal x =
        std::clamp(button.x(), screen.left(),
                   std::max(screen.left(), screen.right() - button.width()));
    const qreal y =
        std::clamp(button.y(), screen.top(),
                   std::max(screen.top(), screen.bottom() - button.height()));
    const QPointF delta(x - button.x(), y - button.y());
    const qreal distance = delta.x() * delta.x() + delta.y() * delta.y();
    if (distance < nearest) {
      nearest = distance;
      best = rect.translated(delta);
    }
  }
  return best;
}

int PinnedImages::add(const QImage &image, const QRectF &rect,
                      bool fitToMonitor) {
  if (image.isNull() || rect.isEmpty())
    return -1;
  // Captured selections always lie within the desktop; long screenshots,
  // pinned at natural size, can extend past it. Ones that stay within it
  // but cross outputs need fitToMonitor from the caller.
  QRectF desktop;
  const QRectF *home = nullptr;
  qreal overlap = 0;
  for (const auto &screen : m_screens) {
    desktop |= screen;
    const QRectF shared = screen.intersected(rect);
    const qreal area = screen.toRect().contains(rect.topLeft().toPoint())
                           ? std::numeric_limits<qreal>::max()
                           : shared.width() * shared.height();
    if (area > overlap) {
      overlap = area;
      home = &screen;
    }
  }
  QRectF fitted = rect;
  if (home && (fitToMonitor || !desktop.contains(rect))) {
    const qreal scale = std::min({1.0, home->width() / rect.width(),
                                  home->height() / rect.height()});
    fitted.setSize(rect.size() * scale);
    fitted.moveTo(
        std::max(home->left(), std::min(rect.left(), home->right() - fitted.width())),
        std::max(home->top(), std::min(rect.top(), home->bottom() - fitted.height())));
  }
  const int id = m_nextId++;
  beginInsertRows({}, count(), count());
  const QRectF placed = reachable(fitted);
  m_images.append({id, image, placed, ++m_order, placed.size(),
                   std::max(5.0, rect.width() / placed.width())});
  endInsertRows();
  emit contentChanged();
  emit countChanged();
  return id;
}

void PinnedImages::close(int id) {
  const int row = rowForId(id);
  if (row < 0)
    return;
  if (m_draggingId == id) {
    m_draggingId = -1;
    emit draggingIdChanged();
  }
  beginRemoveRows({}, row, row);
  m_images.removeAt(row);
  endRemoveRows();
  emit contentChanged();
  emit countChanged();
}

void PinnedImages::setGeometry(int row, const QRectF &rect) {
  if (m_images[row].rect == rect)
    return;
  m_images[row].rect = rect;
  emit dataChanged(index(row), index(row), {RectRole});
  emit contentChanged();
}

void PinnedImages::setScreens(const QList<QRectF> &screens) {
  m_screens = screens;
  for (int row = 0; row < count(); ++row)
    setGeometry(row, reachable(m_images[row].rect));
}

QRegion PinnedImages::inputRegion(const QRectF &screen) const {
  QRegion region;
  for (const auto &pin : m_images) {
    const QRectF controls = controlBounds(pin.rect, screen);
    for (const auto &rect : {pin.rect, closeRect(controls), copyRect(controls, screen)}) {
      const QRectF visible = rect.intersected(screen);
      if (!visible.isEmpty())
        region += visible.translated(-screen.topLeft()).toAlignedRect();
    }
  }
  return region;
}

void PinnedImages::beginDrag(int id, const QPointF &point) {
  const int row = rowForId(id);
  if (row < 0)
    return;
  m_draggingId = id;
  m_dragOrigin = point;
  m_dragRect = m_images[row].rect;
  m_images[row].order = ++m_order;
  // Updating roles preserves delegates and their Wayland pointer grab.
  emit dataChanged(index(row), index(row), {OrderRole});
  emit draggingIdChanged();
}

void PinnedImages::moveDrag(const QPointF &point) {
  const int row = rowForId(m_draggingId);
  if (row >= 0)
    setGeometry(row, m_dragRect.translated(point - m_dragOrigin));
}

void PinnedImages::zoom(int id, qreal factor, const QPointF &anchor) {
  const int row = rowForId(id);
  if (row < 0 || m_draggingId >= 0 || factor <= 0)
    return;
  const Pin &pin = m_images[row];
  const qreal scale =
      std::clamp(pin.rect.width() * factor / pin.pinnedSize.width(), 0.2,
                 pin.maxScale);
  const qreal applied = scale * pin.pinnedSize.width() / pin.rect.width();
  const QPointF topLeft = anchor + (pin.rect.topLeft() - anchor) * applied;
  setGeometry(row, reachable(QRectF(topLeft, pin.pinnedSize * scale)));
}

void PinnedImages::copy(int id) {
  const QImage image = this->image(id);
  if (image.isNull())
    return;
  QThread *thread = QThread::create([this, image, id] {
    QString error;
    const QByteArray png = encodePng(image);
    const bool ok = !png.isEmpty() &&
                    copyToClipboard(png, QStringLiteral("image/png"), &error);
    if (!ok)
      qWarning().noquote() << "Cannot copy pinned screenshot:" << error;
    emit copied(id, ok);
  });
  thread->setParent(this);
  connect(thread, &QThread::finished, thread, &QObject::deleteLater);
  thread->start();
}

void PinnedImages::endDrag() {
  const int row = rowForId(m_draggingId);
  if (row >= 0)
    setGeometry(row, reachable(m_images[row].rect));
  m_draggingId = -1;
  emit draggingIdChanged();
}
