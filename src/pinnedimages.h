// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QAbstractListModel>
#include <QImage>
#include <QRectF>
#include <QRegion>
#include <QVector>

// Owns finished images independently of the current capture. Positions are
// desktop logical coordinates, so moving between outputs never resizes a pin.
class PinnedImages final : public QAbstractListModel {
  Q_OBJECT
  Q_PROPERTY(int count READ count NOTIFY countChanged)
  Q_PROPERTY(int draggingId READ draggingId NOTIFY draggingIdChanged)

public:
  enum Role {
    IdRole = Qt::UserRole + 1,
    RectRole,
    SourceRole,
    OrderRole,
    SizeRole
  };
  explicit PinnedImages(QObject *parent = nullptr);
  ~PinnedImages() override;
  int rowCount(const QModelIndex &parent = {}) const override;
  QVariant data(const QModelIndex &index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
  int count() const { return m_images.size(); }
  int draggingId() const { return m_draggingId; }
  // A pin reaching past the desktop, or any pin when fitToMonitor is set, is
  // fitted into the output holding its top-left corner; the image keeps
  // every original pixel.
  int add(const QImage &image, const QRectF &rect, bool fitToMonitor = false);
  QImage image(int id) const;
  QRectF geometry(int id) const;
  void setScreens(const QList<QRectF> &screens);
  QRegion inputRegion(const QRectF &screen) const;
  Q_INVOKABLE QRectF controlBounds(QRectF rect, const QRectF &screen) const;
  Q_INVOKABLE static QRectF closeRect(const QRectF &rect);
  // Left of the close button or, when the pin is too narrow, below it, or
  // above it where below would leave the screen.
  Q_INVOKABLE static QRectF copyRect(const QRectF &rect, const QRectF &screen);

  Q_INVOKABLE void close(int id);
  Q_INVOKABLE void beginDrag(int id, const QPointF &point);
  Q_INVOKABLE void moveDrag(const QPointF &point);
  Q_INVOKABLE void endDrag();
  // Scales a pin around a desktop point, between a fifth and five times the
  // size it was pinned at, or up to its natural size if it was fitted.
  Q_INVOKABLE void zoom(int id, qreal factor, const QPointF &anchor);
  // Writes in the background; copied() reports the outcome from the worker
  // thread, so receivers in other threads get it queued.
  Q_INVOKABLE void copy(int id);

signals:
  void countChanged();
  void contentChanged();
  void draggingIdChanged();
  void copied(int id, bool ok);

private:
  struct Pin {
    int id;
    QImage image;
    QRectF rect;
    int order;
    QSizeF pinnedSize;
    qreal maxScale;
  };
  int rowForId(int id) const;
  QRectF reachable(const QRectF &rect) const;
  void setGeometry(int row, const QRectF &rect);
  QVector<Pin> m_images;
  QList<QRectF> m_screens;
  int m_nextId = 1;
  int m_order = 0;
  int m_draggingId = -1;
  QPointF m_dragOrigin;
  QRectF m_dragRect;
};
