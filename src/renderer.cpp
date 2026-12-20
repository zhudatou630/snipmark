// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "renderer.h"
#include "capture.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace {
QFont textFont(qreal pixelSize) {
  QFont font;
  font.setPixelSize(qRound(pixelSize));
  font.setBold(true);
  return font;
}

// How far an arrowhead reaches back from its tip, growing with the line.
qreal headLength(qreal width) { return 8 + 2.5 * width; }

QPainterPath freehandPath(const QVector<QPointF> &samples) {
  QPainterPath path;
  if (samples.isEmpty())
    return path;
  // A 1-2-1 filter suppresses alternating mouse jitter while keeping both ends
  // at the exact press and release positions.
  path.moveTo(samples.first());
  if (samples.size() == 2)
    path.lineTo(samples.last());
  if (samples.size() <= 2)
    return path;
  QPointF previous;
  for (qsizetype i = 1; i + 1 < samples.size(); ++i) {
    const QPointF point = (samples[i - 1] + samples[i] * 2 + samples[i + 1]) / 4;
    if (i > 1)
      path.quadTo(previous, (previous + point) / 2);
    previous = point;
  }
  path.quadTo(previous, (previous + samples.last()) / 2);
  path.quadTo(samples.last(), samples.last());
  return path;
}

} // namespace

void Renderer::paint(QPainter &painter, const QVector<Annotation> &marks,
                     QPointF offset) {
  for (const bool redactions : {true, false})
    for (const auto &mark : marks)
      if ((mark.type == Annotation::Redact) == redactions)
        paintMark(painter, mark, offset);
}

void Renderer::paintMark(QPainter &painter, const Annotation &mark,
                         QPointF offset) {
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing);
  painter.translate(offset);
  const QPointF start = mark.start, end = mark.end;
  const qreal size = Renderer::size(mark);
  painter.setPen(QPen(mark.color, size, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter.setBrush(Qt::NoBrush);
  switch (mark.type) {
  case Annotation::Rect:
    painter.drawRect(QRectF(start, end).normalized());
    break;
  case Annotation::Ellipse:
    painter.drawEllipse(QRectF(start, end).normalized());
    break;
  case Annotation::Arrow: {
    QVector<QPointF> line = vertices(mark);
    const qreal wing = headLength(size);
    // The wings of a head at tip, pointing away from `from`.
    const auto wings = [wing](QPointF tip, QPointF from) {
      const qreal angle = std::atan2(tip.y() - from.y(), tip.x() - from.x());
      return std::pair{tip - QPointF(std::cos(angle - .5), std::sin(angle - .5)) * wing,
                       tip - QPointF(std::cos(angle + .5), std::sin(angle + .5)) * wing};
    };
    const bool filled = mark.style == Annotation::FilledHead ||
                        mark.style == Annotation::BothHeads;
    QVector<QPolygonF> heads;
    const auto head = [&](QPointF &tip, QPointF from) {
      const auto [left, right] = wings(tip, from);
      if (filled) {
        heads.append(QPolygonF{tip, left, right});
        // The shaft stops inside the head, so a thick line keeps a sharp tip.
        const QLineF back(tip, from);
        tip = back.pointAt(std::min(0.9, wing * 0.6 / std::max(1.0, back.length())));
      } else {
        heads.append(QPolygonF{left, tip, right});
      }
    };
    if (mark.style != Annotation::NoHead)
      head(line.last(), line[line.size() - 2]);
    if (mark.style == Annotation::BothHeads)
      head(line.first(), line[1]);
    painter.drawPolyline(line);
    for (const QPolygonF &polygon : heads) {
      if (filled) {
        painter.save();
        painter.setPen(QPen(mark.color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(mark.color);
        painter.drawPolygon(polygon);
        painter.restore();
      } else {
        painter.drawPolyline(polygon);
      }
    }
    break;
  }
  case Annotation::Pen:
    painter.drawPath(freehandPath(mark.points));
    break;
  case Annotation::Marker: {
    painter.setBrush(mark.color);
    painter.drawEllipse(start, size, size);
    painter.setPen(QColor(Qt::white));
    painter.setFont(textFont(size * 14 / 13));
    painter.drawText(QRectF(start.x() - size, start.y() - size, 2 * size, 2 * size),
                     Qt::AlignCenter, QString::number(mark.number));
    break;
  }
  case Annotation::Text: {
    // start is the middle of the first line, as the overlay's editor places it.
    const QFont font = textFont(size);
    painter.setFont(font);
    const QFontMetricsF metrics(font);
    const qreal lineHeight = metrics.lineSpacing();
    const qreal baseline = (lineHeight - metrics.height()) / 2 + metrics.ascent();
    const auto lines = mark.text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i)
      painter.drawText(QPointF(start.x(), start.y() - lineHeight / 2 +
                                              i * lineHeight + baseline),
                       lines[i]);
    break;
  }
  case Annotation::Redact: {
    // Solid, whatever the color: a redaction must show nothing beneath it.
    // Without antialiasing a pixel is either covered or not, and half a
    // pixel more on each side covers every pixel the area touches.
    QColor solid = mark.color;
    solid.setAlpha(255);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(QRectF(start, end).normalized().adjusted(-0.5, -0.5, 0.5, 0.5), solid);
    break;
  }
  }
  painter.restore();
}

qreal Renderer::size(const Annotation &mark) {
  return mark.size > 0 ? mark.size : Annotation::defaultSize(mark.type);
}

QVector<QPointF> Renderer::vertices(const Annotation &arrow) {
  return QVector<QPointF>{arrow.start} + arrow.points + QVector<QPointF>{arrow.end};
}

QRectF Renderer::extent(const Annotation &mark) {
  const qreal size = Renderer::size(mark);
  if (mark.type == Annotation::Marker)
    return QRectF(mark.start - QPointF(size, size), QSizeF(2 * size, 2 * size));
  if (mark.type == Annotation::Text) {
    const QFontMetricsF metrics(textFont(size));
    const auto lines = mark.text.split(QLatin1Char('\n'));
    qreal width = 0;
    for (const QString &line : lines)
      width = std::max(width, metrics.horizontalAdvance(line));
    const qreal lineHeight = metrics.lineSpacing();
    return QRectF(mark.start.x(), mark.start.y() - lineHeight / 2, width,
                  lineHeight * lines.size());
  }
  qreal left = std::min(mark.start.x(), mark.end.x());
  qreal right = std::max(mark.start.x(), mark.end.x());
  qreal top = std::min(mark.start.y(), mark.end.y());
  qreal bottom = std::max(mark.start.y(), mark.end.y());
  for (const QPointF &point : mark.points) {
    left = std::min(left, point.x());
    right = std::max(right, point.x());
    top = std::min(top, point.y());
    bottom = std::max(bottom, point.y());
  }
  return QRectF(QPointF(left, top), QPointF(right, bottom));
}

QRectF Renderer::bounds(const Annotation &mark) {
  const qreal pad = 14 + headLength(size(mark));
  return extent(mark).adjusted(-pad, -pad, pad, pad);
}

QImage Renderer::render(const QRectF &selection,
                        const QVector<CaptureMonitor> &monitors,
                        const QVector<Annotation> &marks, QPointF offset) {
  if (selection.isEmpty())
    return {};
  // Only monitors the selection touches decide the export resolution.
  qreal scale = 1;
  const CaptureMonitor *source = nullptr;
  int touched = 0;
  for (const auto &monitor : monitors) {
    if (!monitor.geometry.intersects(selection))
      continue;
    scale = std::max(scale, monitor.image.width() / monitor.geometry.width());
    source = &monitor;
    ++touched;
  }
  // Reuse the captured pixels when no compositing or resampling is needed.
  if (marks.isEmpty() && touched == 1 && source->geometry.contains(selection) &&
      source->geometry.size() * scale == QSizeF(source->image.size())) {
    const QRectF pixels((selection.topLeft() - source->geometry.topLeft()) * scale,
                        selection.size() * scale);
    const QRect rect = pixels.toRect();
    if (!rect.isEmpty() && pixels == QRectF(rect))
      return rect == source->image.rect() ? source->image : source->image.copy(rect);
  }
  QImage result(qMax(1, qRound(selection.width() * scale)),
                qMax(1, qRound(selection.height() * scale)),
                QImage::Format_ARGB32_Premultiplied);
  if (result.isNull())
    return {};
  result.fill(Qt::transparent);
  QPainter painter(&result);
  painter.setRenderHint(QPainter::SmoothPixmapTransform);
  painter.scale(scale, scale);
  painter.translate(-selection.topLeft());
  for (const auto &monitor : monitors) {
    const QRectF shared = selection.intersected(monitor.geometry);
    if (shared.isEmpty())
      continue;
    const qreal sx = monitor.image.width() / monitor.geometry.width();
    const qreal sy = monitor.image.height() / monitor.geometry.height();
    painter.drawImage(shared, monitor.image,
                      QRectF((shared.x() - monitor.geometry.x()) * sx,
                             (shared.y() - monitor.geometry.y()) * sy,
                             shared.width() * sx, shared.height() * sy));
  }
  paint(painter, marks, offset);
  return result;
}
