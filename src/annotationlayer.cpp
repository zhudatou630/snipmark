// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "annotationlayer.h"
#include "renderer.h"

#include <QPainter>

namespace {
// The selected mark's outline and handles, styled as the selection's. Only
// the overlay shows them; exports never do.
void paintSelection(QPainter &painter, const Annotation &mark, QPointF offset, qreal unit = 1) {
  painter.save();
  painter.translate(offset);
  const auto handle = [&painter, unit](QPointF center) {
    painter.setPen(QPen(QColor(0x39, 0x7e, 0xb8), unit));
    painter.setBrush(Qt::white);
    painter.drawRect(QRectF(center - QPointF(4, 4) * unit, QSizeF(8, 8) * unit));
  };
  if (mark.type == Annotation::Arrow) {
    for (const QPointF &vertex : Renderer::vertices(mark))
      handle(vertex);
  } else {
    const bool resizable = mark.type == Annotation::Rect ||
                           mark.type == Annotation::Ellipse ||
                           mark.type == Annotation::Redact;
    const QRectF box = resizable ? QRectF(mark.start, mark.end).normalized()
                                 : Renderer::extent(mark).adjusted(-4 * unit, -4 * unit, 4 * unit, 4 * unit);
    // Dark under light dashes reads on any screenshot.
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 0, 140), unit));
    painter.drawRect(box);
    painter.setPen(QPen(Qt::white, unit, Qt::DashLine));
    painter.drawRect(box);
    if (resizable)
      for (const qreal y : {box.top(), box.center().y(), box.bottom()})
        for (const qreal x : {box.left(), box.center().x(), box.right()})
          if (x != box.center().x() || y != box.center().y())
            handle({x, y});
  }
  painter.restore();
}
} // namespace

void AnnotationLayer::componentComplete() {
  QQuickPaintedItem::componentComplete();
  for (const auto signal : {&Document::selectionChanged, &Document::selectedChanged,
                            &Document::annotationsChanged, &Document::selectedMarkChanged})
    connect(m_document, signal, this, &AnnotationLayer::refresh);
  if (m_draft)
    connect(m_document, &Document::draftChanged, this, &AnnotationLayer::refresh);
  connect(this, &AnnotationLayer::screenRectChanged, this, &AnnotationLayer::refresh);
  refresh();
}

QRectF AnnotationLayer::local(const QRectF &desktop) const {
  return desktop.translated(-m_screenRect.topLeft());
}

void AnnotationLayer::refresh() {
  const auto &draft = m_document->draft();
  QRectF area;
  if (m_document->selected()) {
    area = m_document->selection().intersected(m_screenRect);
    if (m_draft)
      area = draft ? area.intersected(Renderer::bounds(*draft).translated(
                         m_document->annotationOffset()))
                   : QRectF();
    else {
      // Only where marks are: bounds() also covers a selected mark's outline
      // and handles. Without marks a moving selection costs no repaint.
      QRectF marks;
      for (const Annotation &mark : m_document->annotations())
        marks |= Renderer::bounds(mark);
      area &= marks.translated(m_document->annotationOffset());
    }
  }
  const QRect rect = local(area).toAlignedRect();
  setPosition(rect.topLeft());
  setSize(rect.size());
  // An explicit rect, as a null one would shrink to a later partial update.
  update(QRect(QPoint(), rect.size()));
}

void AnnotationLayer::paint(QPainter *painter) {
  painter->translate(-(position() + m_screenRect.topLeft()));
  painter->setClipRect(m_document->selection(), Qt::IntersectClip);
  const QPointF offset = m_document->annotationOffset();
  if (m_draft) {
    if (const auto &draft = m_document->draft())
      Renderer::paintMark(*painter, *draft, offset);
    return;
  }
  Renderer::paint(*painter, m_document->annotations(), offset);
  if (const int selected = m_document->selectedMark(); selected >= 0)
    paintSelection(*painter, m_document->annotations()[selected], offset);
}

void CanvasViewport::componentComplete() {
  QQuickPaintedItem::componentComplete();
  const auto refresh = [this] { update(); };
  connect(this, &CanvasViewport::imageChanged, this, refresh);
  connect(this, &CanvasViewport::targetRectChanged, this, refresh);
  for (const auto signal : {&Document::annotationsChanged, &Document::draftChanged,
                            &Document::selectedMarkChanged})
    connect(m_document, signal, this, refresh);
}

void CanvasViewport::paint(QPainter *painter) {
  const QRectF canvas = m_document->selection();
  if (m_image.isNull() || canvas.isEmpty() || m_target.isEmpty())
    return;
  painter->setRenderHint(QPainter::SmoothPixmapTransform);
  painter->setClipRect(m_target.intersected(boundingRect()));
  painter->translate(m_target.topLeft());
  painter->scale(m_target.width() / canvas.width(), m_target.height() / canvas.height());
  painter->drawImage(canvas, m_image);
  Renderer::paint(*painter, m_document->annotations(), {});
  if (const auto &draft = m_document->draft())
    Renderer::paintMark(*painter, *draft, {});
  if (const int selected = m_document->selectedMark(); selected >= 0)
    paintSelection(*painter, m_document->annotations()[selected], {}, canvas.width() / m_target.width());
}
