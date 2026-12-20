// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "annotation.h"

#include <QImage>
#include <QRectF>

class QPainter;
struct CaptureMonitor;

// One drawing of the marks for both the overlay and the exported image.
// Marks are in desktop coordinates, moved by offset.
namespace Renderer {
// Redactions first, so they never hide a mark; the rest in the order added.
void paint(QPainter &painter, const QVector<Annotation> &marks, QPointF offset);
void paintMark(QPainter &painter, const Annotation &mark, QPointF offset);
// mark.size, or the type's default: line width 3, text 22 px, marker radius 13.
qreal size(const Annotation &mark);
// An arrow's start, bends and end.
QVector<QPointF> vertices(const Annotation &arrow);
// The area a mark covers: its box, its points, a marker's disc, a text's lines.
QRectF extent(const Annotation &mark);
// extent() with room for line caps and arrowheads; what a repaint must cover.
QRectF bounds(const Annotation &mark);
// The selection at the highest resolution of the monitors it touches.
QImage render(const QRectF &selection, const QVector<CaptureMonitor> &monitors,
              const QVector<Annotation> &marks, QPointF offset);
} // namespace Renderer
