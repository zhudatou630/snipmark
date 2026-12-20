// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "document.h"
#include "renderer.h"

#include <QLineF>
#include <QPainterPath>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
const QStringList tools{QStringLiteral("rect"),   QStringLiteral("ellipse"),
                        QStringLiteral("arrow"),  QStringLiteral("pen"),
                        QStringLiteral("text"),   QStringLiteral("redact"),
                        QStringLiteral("marker")};

QPointF limited(const QPointF &p, const QRectF &rect) {
  return {std::clamp(p.x(), rect.left(), rect.right()),
          std::clamp(p.y(), rect.top(), rect.bottom())};
}

int resizeHandleAt(const QRectF &rect, const QPointF &point,
                   qreal hitRadius = 15) {
  const qreal middleX = rect.center().x();
  const qreal middleY = rect.center().y();
  struct Handle {
    QPointF center;
    int edges;
  };
  const Handle handles[] = {
      {{rect.left(), rect.top()}, 1 | 4},
      {{middleX, rect.top()}, 4},
      {{rect.right(), rect.top()}, 2 | 4},
      {{rect.left(), middleY}, 1},
      {{rect.right(), middleY}, 2},
      {{rect.left(), rect.bottom()}, 1 | 8},
      {{middleX, rect.bottom()}, 8},
      {{rect.right(), rect.bottom()}, 2 | 8},
  };
  qreal closest = std::numeric_limits<qreal>::max();
  int edges = 0;
  for (const auto &handle : handles) {
    const qreal dx = point.x() - handle.center.x();
    const qreal dy = point.y() - handle.center.y();
    if (std::abs(dx) > hitRadius || std::abs(dy) > hitRadius)
      continue;
    const qreal distance = dx * dx + dy * dy;
    if (distance < closest) {
      closest = distance;
      edges = handle.edges;
    }
  }
  return edges;
}


// The sizes a tool's marks take: line width, text pixels or marker radius.
struct SizeRange {
  qreal fallback, minimum, maximum, step;
};
std::optional<SizeRange> sizeRange(const QString &tool) {
  if (tool == QStringLiteral("text"))
    return SizeRange{Annotation::defaultSize(Annotation::Text), 10, 96, 2};
  if (tool == QStringLiteral("marker"))
    return SizeRange{Annotation::defaultSize(Annotation::Marker), 8, 40, 1};
  if (tool == QStringLiteral("rect") || tool == QStringLiteral("ellipse") ||
      tool == QStringLiteral("arrow") || tool == QStringLiteral("pen"))
    return SizeRange{Annotation::defaultSize(Annotation::Rect), 1, 30, 1};
  return std::nullopt;
}

qreal distanceToSegment(const QPointF &p, const QPointF &a, const QPointF &b) {
  const QPointF ab = b - a;
  const qreal length = QPointF::dotProduct(ab, ab);
  const qreal t = length > 0
                      ? std::clamp(QPointF::dotProduct(p - a, ab) / length, 0.0, 1.0)
                      : 0.0;
  return QLineF(p, a + ab * t).length();
}

// Whether p touches the mark: strokes within a few pixels of their line, so a
// new mark can still start inside a box; filled marks anywhere they cover.
// pixel is one screen pixel, so the slack stays the same at any zoom.
bool touches(const Annotation &mark, const QPointF &p, qreal pixel) {
  const qreal reach = std::max(6 * pixel, Renderer::size(mark) / 2 + 3 * pixel);
  const QRectF box = QRectF(mark.start, mark.end).normalized();
  switch (mark.type) {
  case Annotation::Rect:
    return box.adjusted(-reach, -reach, reach, reach).contains(p) &&
           !box.adjusted(reach, reach, -reach, -reach).contains(p);
  case Annotation::Ellipse: {
    if (!box.adjusted(-reach, -reach, reach, reach).contains(p))
      return false;
    if (box.isEmpty())
      return distanceToSegment(p, mark.start, mark.end) <= reach;
    // Test the stroke, not a radial tolerance stretched along the long axis.
    QPainterPath outline;
    outline.addEllipse(box);
    // A stroke wider than the ellipse can fold back and leave a false hole.
    if (std::min(box.width(), box.height()) <= 2 * reach && outline.contains(p))
      return true;
    QPainterPathStroker stroke;
    stroke.setWidth(2 * reach);
    return stroke.createStroke(outline).contains(p);
  }
  case Annotation::Arrow:
  case Annotation::Pen: {
    QPointF from = mark.start;
    for (const QPointF &point : mark.points) {
      if (distanceToSegment(p, from, point) <= reach)
        return true;
      from = point;
    }
    return distanceToSegment(p, from, mark.end) <= reach;
  }
  case Annotation::Text:
  case Annotation::Redact:
  case Annotation::Marker: {
    // Zoomed out, tiny filled marks get slack; at 1x and in, none, as before.
    const qreal slack = std::max(0.0, 3 * (pixel - 1));
    return Renderer::extent(mark).adjusted(-slack, -slack, slack, slack).contains(p);
  }
  }
  return false;
}

void translate(Annotation &mark, const QPointF &delta) {
  mark.start += delta;
  mark.end += delta;
  for (QPointF &point : mark.points)
    point += delta;
}

// box with the given edges (1 left, 2 right, 4 top, 8 bottom) moved to p,
// never narrower or shorter than 2.
QRectF resized(const QRectF &box, int edges, const QPointF &p) {
  qreal left = box.left(), right = box.right();
  qreal top = box.top(), bottom = box.bottom();
  if (edges & 1)
    left = std::min(p.x(), right - 2);
  if (edges & 2)
    right = std::max(p.x(), left + 2);
  if (edges & 4)
    top = std::min(p.y(), bottom - 2);
  if (edges & 8)
    bottom = std::max(p.y(), top + 2);
  return QRectF(QPointF(left, top), QPointF(right, bottom));
}

// The Qt::CursorShape for resizing along box edges.
int edgeCursor(int edges) {
  if (edges == (1 | 4) || edges == (2 | 8))
    return Qt::SizeFDiagCursor;
  if (edges == (2 | 4) || edges == (1 | 8))
    return Qt::SizeBDiagCursor;
  return edges & (1 | 2) ? Qt::SizeHorCursor : Qt::SizeVerCursor;
}
} // namespace

Document::Document(QObject *parent) : QObject(parent) {
  const QColor stored(
      QSettings()
          .value(QStringLiteral("drawing/color"), m_annotationColor)
          .toString());
  if (stored.isValid() && stored.alpha() == 255)
    m_annotationColor = stored.name(QColor::HexRgb);
  QSettings settings;
  for (const QString &tool : tools)
    if (const auto range = sizeRange(tool))
      m_sizes.insert(tool, std::clamp(
          settings.value(QStringLiteral("drawing/size/") + tool, range->fallback).toReal(),
          range->minimum, range->maximum));
  m_arrowStyle = std::clamp(settings.value(QStringLiteral("drawing/arrowStyle")).toInt(),
                            int(Annotation::OpenHead), int(Annotation::NoHead));
  // size() follows the selected mark and its size.
  connect(this, &Document::selectedMarkChanged, this, &Document::sizesChanged);
  connect(this, &Document::annotationsChanged, this, &Document::sizesChanged);
  m_saveTimer.setSingleShot(true);
  m_saveTimer.setInterval(250);
  connect(&m_saveTimer, &QTimer::timeout, this,
          &Document::saveSettings);
}

Document::~Document() { saveSettings(); }

void Document::reset(const QVector<QRectF> &screens,
                     const QVector<QRectF> &windows) {
  cancelPointerAction();
  m_canvas = false;
  m_screens = screens;
  m_windows = windows;
  m_annotations.clear();
  m_undo.clear();
  m_redo.clear();
  setSelectedMark(-1);
  m_offset = {};
  m_selected = false;
  m_selection = {};
  m_hovered = {};
  m_pointer = {-1e9, -1e9};
  m_toolBeforeText = QStringLiteral("select");
  m_tool = QStringLiteral("select");
  emit selectionChanged();
  emit hoveredChanged();
  emit selectedChanged();
  emit toolChanged();
  emit annotationsChanged();
  updateCursor();
}

void Document::startCanvas(const QSizeF &size) {
  const QRectF canvas(QPointF(0, 0), size);
  reset({canvas});
  m_canvas = true;
  m_selection = canvas;
  m_selected = true;
  emit selectionChanged();
  emit selectedChanged();
  updateCursor();
}

QRectF Document::desktop() const {
  QRectF desktop;
  for (const QRectF &screen : m_screens)
    desktop = desktop.united(screen);
  return desktop;
}

QPointF Document::globalPoint(int screenIndex, qreal x,
                                       qreal y) const {
  if (screenIndex < 0 || screenIndex >= m_screens.size())
    return {};
  return m_screens[screenIndex].topLeft() + QPointF(x, y);
}

QRectF Document::candidateAt(const QPointF &point) const {
  QRectF best;
  qreal bestArea = std::numeric_limits<qreal>::max();
  // The smallest screen or window under the pointer; a window wins a tie.
  for (const QVector<QRectF> *rects : {&m_screens, &m_windows})
    for (const QRectF &rect : *rects) {
      const qreal area = rect.width() * rect.height();
      if (rect.contains(point) &&
          (area < bestArea || (area == bestArea && rects == &m_windows))) {
        best = rect;
        bestArea = area;
      }
    }
  return best;
}

void Document::setSelection(const QRectF &rect) {
  if (m_selection == rect)
    return;
  m_selection = rect;
  emit selectionChanged();
}

void Document::setHovered(const QRectF &rect) {
  if (m_hovered == rect)
    return;
  m_hovered = rect;
  emit hoveredChanged();
}

int Document::toolbarScreen() const { return overlapScreen(m_selection); }

void Document::setCanvasZoom(qreal zoom) {
  if (!std::isfinite(zoom) || zoom <= 0 || m_canvasZoom == zoom)
    return;
  m_canvasZoom = zoom;
  emit canvasZoomChanged();
  updateCursor();
}

int Document::labelScreen(const QRectF &rect) const {
  for (int i = 0; i < m_screens.size(); ++i)
    if (m_screens[i].contains(rect.topLeft()))
      return i;
  return overlapScreen(rect);
}

int Document::overlapScreen(const QRectF &rect) const {
  int best = -1;
  qreal area = 0;
  for (int i = 0; i < m_screens.size(); ++i) {
    const auto shared = rect.intersected(m_screens[i]);
    const qreal sharedArea = shared.width() * shared.height();
    if (sharedArea > area) {
      best = i;
      area = sharedArea;
    }
  }
  return best;
}

void Document::setTool(const QString &tool) {
  if ((!tools.contains(tool) && tool != QStringLiteral("select")) ||
      m_tool == tool)
    return;
  finishPolyline();
  if (tool == QStringLiteral("text"))
    m_toolBeforeText = m_tool;
  m_tool = tool;
  emit toolChanged();
  emit sizesChanged();
  updateCursor();
}

void Document::restoreToolBeforeText() {
  if (m_tool == QStringLiteral("text"))
    setTool(m_toolBeforeText);
}

void Document::setAnnotationColor(const QString &color) {
  const QColor parsed(color);
  if (!parsed.isValid() || parsed.alpha() != 255)
    return;
  const QString normalized = parsed.name(QColor::HexRgb);
  // A selected mark takes the color too; a run of picks undoes as one step.
  if (m_selectedMark >= 0 && m_drag == Drag::None &&
      m_annotations[m_selectedMark].color != parsed) {
    restyle(Restyle::Color);
    m_annotations[m_selectedMark].color = parsed;
    emit annotationsChanged();
  }
  if (m_annotationColor == normalized)
    return;
  m_annotationColor = normalized;
  markSettingsDirty();
  emit annotationColorChanged();
}

void Document::setAnnotationColorFromHsv(qreal hue, qreal saturation,
                                                  qreal value) {
  setAnnotationColor(
      QColor::fromHsvF(std::clamp(hue, qreal(0), qreal(1)),
                       std::clamp(saturation, qreal(0), qreal(1)),
                       std::clamp(value, qreal(0), qreal(1)))
          .name(QColor::HexRgb));
}

void Document::saveSettings() {
  if (!m_settingsDirty)
    return;
  m_saveTimer.stop();
  QSettings settings;
  settings.setValue(QStringLiteral("drawing/color"), m_annotationColor);
  for (auto size = m_sizes.cbegin(); size != m_sizes.cend(); ++size)
    settings.setValue(QStringLiteral("drawing/size/") + size.key(), size.value());
  settings.setValue(QStringLiteral("drawing/arrowStyle"), m_arrowStyle);
  settings.sync();
  m_settingsDirty = false;
}

void Document::adjustSelectionEdge(int key, bool shrink) {
  if (m_canvas || !m_selected || m_tool != QStringLiteral("select") ||
      m_selection.isEmpty() || m_screens.isEmpty())
    return;

  const QRectF desktop = this->desktop();

  qreal left = m_selection.left();
  qreal right = m_selection.right();
  qreal top = m_selection.top();
  qreal bottom = m_selection.bottom();
  switch (key) {
  case Qt::Key_Up:
    top = shrink ? std::min(top + 1, bottom - 2)
                 : std::max(top - 1, desktop.top());
    break;
  case Qt::Key_Down:
    bottom = shrink ? std::max(bottom - 1, top + 2)
                    : std::min(bottom + 1, desktop.bottom());
    break;
  case Qt::Key_Left:
    left = shrink ? std::min(left + 1, right - 2)
                  : std::max(left - 1, desktop.left());
    break;
  case Qt::Key_Right:
    right = shrink ? std::max(right - 1, left + 2)
                   : std::min(right + 1, desktop.right());
    break;
  default:
    return;
  }
  const QRectF next(QPointF(left, top), QPointF(right, bottom));
  if (next != m_selection) {
    clearRedo();
    setSelection(next);
  }
}

void Document::pointerMove(int screenIndex, qreal x, qreal y) {
  const QPointF point = globalPoint(screenIndex, x, y);
  m_pointer = point;
  if (m_drag == Drag::None) {
    if (!m_selected)
      setHovered(candidateAt(point));
    updateCursor();
    return;
  }
  if (m_drag == Drag::Polyline) {
    m_draft->end = limited(point, m_selection) - m_offset;
    emit draftChanged();
    return;
  }
  if (QLineF(m_press, point).length() > 4 * screenPixel())
    m_moved = true;
  if (m_drag == Drag::Select) {
    if (m_moved)
      setSelection(QRectF(m_press, point).normalized());
  } else if (m_drag == Drag::Move) {
    QRectF next = m_initialSelection.translated(point - m_press);
    // Keep the selection on the desktop so it never exports transparent
    // padding or hides its handles off screen. A window that already pokes
    // off screen keeps its place on a click.
    const QRectF bounds = desktop().united(m_initialSelection);
    next.moveLeft(std::max(bounds.left(),
                           std::min(next.left(), bounds.right() - next.width())));
    next.moveTop(std::max(bounds.top(),
                          std::min(next.top(), bounds.bottom() - next.height())));
    // The marks follow through the offset, so a move never copies them.
    m_offset = m_initialOffset + next.topLeft() - m_initialSelection.topLeft();
    setSelection(next);
  } else if (m_drag == Drag::Resize) {
    // A plain click in a handle's enlarged hit area must not snap the edge
    // to the pointer; only a real drag does.
    if (!m_moved)
      return;
    setSelection(resized(m_initialSelection, m_resizeEdges, point));
  } else if (m_drag == Drag::MarkMove || m_drag == Drag::MarkResize) {
    // Like the selection, a mark stays put until a real drag.
    if (!m_moved)
      return;
    Annotation mark = m_marksBeforeDrag[m_selectedMark];
    const QPointF p = point - m_offset;
    if (m_drag == Drag::MarkMove) {
      translate(mark, point - m_press);
    } else if (m_markHandle >= ArrowBend) {
      mark.points[m_markHandle - ArrowBend] = p;
    } else if (m_markHandle & (ArrowStart | ArrowEnd)) {
      (m_markHandle == ArrowStart ? mark.start : mark.end) = p;
    } else {
      const QRectF box = resized(QRectF(mark.start, mark.end).normalized(), m_markHandle, p);
      mark.start = box.topLeft();
      mark.end = box.bottomRight();
    }
    m_annotations[m_selectedMark] = mark;
    emit annotationsChanged();
  } else if (m_drag == Drag::Draw) {
    const QPointF inside = limited(point, m_selection) - m_offset;
    if (m_draft->type == Annotation::Pen &&
        QLineF(m_draft->points.last(), inside).length() >= 2)
      m_draft->points.append(inside);
    m_draft->end = inside;
    emit draftChanged();
  }
}

void Document::pointerPress(int screenIndex, qreal x, qreal y) {
  const QPointF point = globalPoint(screenIndex, x, y);
  m_pointer = point;
  m_press = point;
  m_moved = false;
  // Each click of a polyline adds a bend, even over another mark.
  if (m_drag == Drag::Polyline) {
    const QPointF bend = limited(point, m_selection) - m_offset;
    m_draft->points.append(bend);
    m_draft->end = bend;
    emit draftChanged();
    return;
  }
  if (m_selected && m_tool != QStringLiteral("select")) {
    if (grabMark(point) || !m_selection.contains(point) ||
        m_tool == QStringLiteral("text"))
      return;
    m_drag = Drag::Draw;
    const QPointF start = point - m_offset;
    m_draft = Annotation{Annotation::Type(tools.indexOf(m_tool)), start, start};
    m_draft->color = QColor(m_annotationColor);
    m_draft->size = toolSize();
    m_draft->style = m_arrowStyle;
    if (m_draft->type == Annotation::Pen)
      m_draft->points.append(start);
    emit draftChanged();
    return;
  }
  if (m_selected && m_tool == QStringLiteral("select")) {
    // A canvas has no selection handles, so marks near its edges stay grabbable.
    m_resizeEdges = m_canvas ? 0 : resizeHandleAt(m_selection, point);
    if (m_resizeEdges) {
      m_initialSelection = m_selection;
      m_drag = Drag::Resize;
      emit adjustingSelectionChanged();
      return;
    }
    if (grabMark(point))
      return;
  }
  if (m_canvas)
    return;
  const qreal edge = 7;
  if (m_selected && m_selection.adjusted(-edge, -edge, edge, edge).contains(point)) {
    m_initialSelection = m_selection;
    m_resizeEdges = 0;
    if (std::abs(point.x() - m_selection.left()) <= edge)
      m_resizeEdges |= 1;
    if (std::abs(point.x() - m_selection.right()) <= edge)
      m_resizeEdges |= 2;
    if (std::abs(point.y() - m_selection.top()) <= edge)
      m_resizeEdges |= 4;
    if (std::abs(point.y() - m_selection.bottom()) <= edge)
      m_resizeEdges |= 8;
    m_drag = m_resizeEdges ? Drag::Resize : Drag::Move;
    if (m_drag == Drag::Move)
      m_initialOffset = m_offset;
    emit adjustingSelectionChanged();
    return;
  }
  // A new selection starts over, history included.
  dropSelection();
  setHovered(candidateAt(point));
  m_drag = Drag::Select;
}

void Document::dropSelection() {
  if (!m_annotations.isEmpty() || canUndo() || canRedo()) {
    m_annotations.clear();
    m_undo.clear();
    m_redo.clear();
    emit annotationsChanged();
  }
  setSelectedMark(-1);
  m_offset = {};
  m_selected = false;
  emit selectedChanged();
  setSelection({});
}

bool Document::stepBack() {
  if (finishPolyline())
    return true;
  if (m_drag != Drag::None) {
    const bool picking = m_drag == Drag::Select;
    cancelPointerAction();
    if (picking)
      dropSelection();
  } else if (m_selectedMark >= 0) {
    setSelectedMark(-1);
  } else if (m_selected && !m_canvas && m_annotations.isEmpty()) {
    dropSelection();
    setHovered(candidateAt(m_pointer));
  } else if (!m_selected) {
    return false;
  }
  updateCursor();
  return true;
}

void Document::pointerRelease(int screenIndex, qreal x, qreal y) {
  if (m_drag == Drag::None)
    return;
  pointerMove(screenIndex, x, y);
  if (m_drag == Drag::Polyline)
    return;
  // A click with the arrow tool starts a polyline; later clicks add bends.
  if (m_drag == Drag::Draw && m_draft->type == Annotation::Arrow && !m_moved) {
    m_drag = Drag::Polyline;
    return;
  }
  if (m_drag == Drag::Draw && m_draft->type == Annotation::Pen) {
    const QPointF release =
        limited(globalPoint(screenIndex, x, y), m_selection) - m_offset;
    if (m_draft->points.last() != release) {
      m_draft->points.append(release);
      emit draftChanged();
    }
  }
  if (m_drag == Drag::Select) {
    if (!m_moved)
      setSelection(candidateAt(m_press));
    if (m_selection.width() >= 2 && m_selection.height() >= 2) {
      m_selected = true;
      emit selectedChanged();
      setHovered({});
    } else
      setSelection({});
  } else if (m_drag == Drag::Draw &&
             (m_moved || m_tool == QStringLiteral("marker"))) {
    const QRectF area = QRectF(m_draft->start, m_draft->end).normalized();
    if (m_draft->type != Annotation::Redact ||
        (area.width() >= 2 && area.height() >= 2)) {
      if (m_draft->type == Annotation::Marker) {
        m_draft->number = 1;
        for (const Annotation &mark : m_annotations)
          if (mark.type == Annotation::Marker)
            m_draft->number = std::max(m_draft->number, mark.number + 1);
      }
      appendAnnotation(*m_draft);
    }
  }
  if (m_drag == Drag::Draw) {
    m_draft.reset();
    emit draftChanged();
  }
  const bool adjusted = adjustingSelection();
  if (m_moved && adjusted)
    clearRedo();
  if (m_moved && (m_drag == Drag::MarkMove || m_drag == Drag::MarkResize)) {
    m_undo.append(m_marksBeforeDrag);
    m_redo.clear();
    m_restyling = Restyle::None;
    emit annotationsChanged();
  }
  m_marksBeforeDrag.clear();
  m_drag = Drag::None;
  if (adjusted)
    emit adjustingSelectionChanged();
  updateCursor();
}

void Document::cancelPointerAction() {
  if (m_moved && (m_drag == Drag::MarkMove || m_drag == Drag::MarkResize)) {
    m_annotations = m_marksBeforeDrag;
    emit annotationsChanged();
  }
  m_marksBeforeDrag.clear();
  const bool adjusted = adjustingSelection();
  m_drag = Drag::None;
  if (adjusted)
    emit adjustingSelectionChanged();
  m_resizeEdges = 0;
  if (m_draft) {
    m_draft.reset();
    emit draftChanged();
  }
}

void Document::addText(qreal x, qreal y, const QString &text) {
  if (!m_selected || text.trimmed().isEmpty())
    return;
  const QPointF point = limited(QPointF(x, y), m_selection) - m_offset;
  Annotation mark{Annotation::Text, point, point};
  mark.color = QColor(m_annotationColor);
  mark.size = textSize();
  mark.text = text;
  appendAnnotation(mark);
}

void Document::commit() {
  m_undo.append(m_annotations);
  m_redo.clear();
  m_restyling = Restyle::None;
}

void Document::clearRedo() {
  if (m_redo.isEmpty())
    return;
  m_redo.clear();
  emit annotationsChanged();
}

void Document::appendAnnotation(const Annotation &item) {
  commit();
  m_annotations.append(item);
  // A new mark stays selected, so it can be adjusted right away.
  setSelectedMark(m_annotations.size() - 1);
  emit annotationsChanged();
}

void Document::undo() {
  // Undo during a polyline or a mark drag drops just that.
  if (m_drag == Drag::Polyline) {
    cancelPointerAction();
    return;
  }
  if (m_drag == Drag::MarkMove || m_drag == Drag::MarkResize)
    cancelPointerAction();
  if (m_undo.isEmpty())
    return;
  m_redo.append(m_annotations);
  m_annotations = m_undo.takeLast();
  setSelectedMark(-1);
  emit annotationsChanged();
  updateCursor();
}

void Document::redo() {
  if (m_drag == Drag::MarkMove || m_drag == Drag::MarkResize)
    cancelPointerAction();
  if (m_redo.isEmpty())
    return;
  m_undo.append(m_annotations);
  m_annotations = m_redo.takeLast();
  setSelectedMark(-1);
  emit annotationsChanged();
  updateCursor();
}

void Document::deleteSelectedMark() {
  if (m_selectedMark < 0 || m_drag != Drag::None)
    return;
  commit();
  m_annotations.removeAt(m_selectedMark);
  setSelectedMark(-1);
  emit annotationsChanged();
  updateCursor();
}

void Document::setSelectedMark(int index) {
  if (m_selectedMark == index)
    return;
  m_selectedMark = index;
  m_restyling = Restyle::None;
  emit selectedMarkChanged();
}

int Document::markAt(const QPointF &point) const {
  if (!m_selection.contains(point))
    return -1;
  const QPointF p = point - m_offset;
  // Topmost first: marks over redactions, later over earlier, as painted.
  for (const bool redactions : {false, true})
    for (qsizetype i = m_annotations.size() - 1; i >= 0; --i)
      if ((m_annotations[i].type == Annotation::Redact) == redactions &&
          touches(m_annotations[i], p, screenPixel()))
        return int(i);
  return -1;
}

int Document::markHandleAt(const QPointF &point) const {
  if (m_selectedMark < 0 || !m_selection.contains(point))
    return 0;
  const Annotation &mark = m_annotations[m_selectedMark];
  const QPointF p = point - m_offset;
  const qreal reach = 8 * screenPixel();
  switch (mark.type) {
  case Annotation::Rect:
  case Annotation::Ellipse:
  case Annotation::Redact:
    return resizeHandleAt(QRectF(mark.start, mark.end).normalized(), p, reach);
  case Annotation::Arrow:
    if (QLineF(p, mark.start).length() <= reach)
      return ArrowStart;
    if (QLineF(p, mark.end).length() <= reach)
      return ArrowEnd;
    for (qsizetype i = 0; i < mark.points.size(); ++i)
      if (QLineF(p, mark.points[i]).length() <= reach)
        return ArrowBend + int(i);
    return 0;
  default:
    return 0;
  }
}

bool Document::markUnder(int screenIndex, qreal x, qreal y) const {
  const QPointF point = globalPoint(screenIndex, x, y);
  return m_selected && (markHandleAt(point) || markAt(point) >= 0);
}

bool Document::grabMark(const QPointF &point) {
  m_markHandle = markHandleAt(point);
  const int index = m_markHandle ? m_selectedMark : markAt(point);
  setSelectedMark(index);
  if (index < 0)
    return false;
  m_marksBeforeDrag = m_annotations;
  m_drag = m_markHandle ? Drag::MarkResize : Drag::MarkMove;
  updateCursor();
  return true;
}

void Document::updateCursor() {
  int shape = m_selected && m_tool != QStringLiteral("select") ? Qt::CrossCursor
                                                               : Qt::ArrowCursor;
  if (m_drag == Drag::MarkMove) {
    shape = Qt::SizeAllCursor;
  } else if (m_drag == Drag::MarkResize) {
    shape = m_markHandle >= ArrowStart ? Qt::SizeAllCursor : edgeCursor(m_markHandle);
  } else if (m_drag == Drag::None && m_selected) {
    const int handle = markHandleAt(m_pointer);
    if (handle >= ArrowStart)
      shape = Qt::SizeAllCursor;
    else if (handle)
      shape = edgeCursor(handle);
    else if (markAt(m_pointer) >= 0)
      shape = Qt::SizeAllCursor;
  }
  if (m_cursorShape == shape)
    return;
  m_cursorShape = shape;
  emit cursorShapeChanged();
}

void Document::restyle(Restyle kind) {
  if (m_restyling == kind)
    return;
  commit();
  m_restyling = kind;
}

void Document::markSettingsDirty() {
  m_settingsDirty = true;
  m_saveTimer.start();
}

QString Document::sizeTool() const {
  return sizingMark() ? tools[m_annotations[m_selectedMark].type] : m_tool;
}

qreal Document::size() const {
  if (!sizeRange(sizeTool()))
    return 0;
  return sizingMark() ? Renderer::size(m_annotations[m_selectedMark])
                      : m_sizes.value(m_tool);
}

qreal Document::sizeMinimum() const {
  const auto range = sizeRange(sizeTool());
  return range ? range->minimum : 0;
}

qreal Document::sizeMaximum() const {
  const auto range = sizeRange(sizeTool());
  return range ? range->maximum : 0;
}

void Document::setSize(qreal size) {
  const QString tool = sizeTool();
  const auto range = sizeRange(tool);
  if (!range || m_drag == Drag::MarkMove || m_drag == Drag::MarkResize)
    return;
  const qreal next = std::clamp(
      range->minimum + std::round((size - range->minimum) / range->step) * range->step,
      range->minimum, range->maximum);
  if (next == this->size())
    return;
  // A selected mark resizes itself, and its tool's next marks follow it.
  if (sizingMark()) {
    restyle(Restyle::Size);
    m_annotations[m_selectedMark].size = next;
    emit annotationsChanged();
  } else if (m_draft) {
    m_draft->size = next;
    emit draftChanged();
  }
  m_sizes.insert(tool, next);
  markSettingsDirty();
  emit sizesChanged();
}

void Document::adjustSize(int notches) {
  const auto range = sizeRange(sizeTool());
  if (notches == 0 || !range || m_drag == Drag::MarkMove || m_drag == Drag::MarkResize)
    return;
  setSize(size() + notches * range->step);
  emit sizeAdjusted(size());
}

void Document::cycleArrowStyle() {
  const bool onArrow = m_selectedMark >= 0 && m_drag == Drag::None &&
                       m_annotations[m_selectedMark].type == Annotation::Arrow;
  // A selected arrow steps on from its own style.
  const int from = onArrow ? m_annotations[m_selectedMark].style : m_arrowStyle;
  m_arrowStyle = (from + 1) % (Annotation::NoHead + 1);
  if (onArrow) {
    restyle(Restyle::ArrowStyle);
    m_annotations[m_selectedMark].style = m_arrowStyle;
    emit annotationsChanged();
  }
  if (m_draft && m_draft->type == Annotation::Arrow) {
    m_draft->style = m_arrowStyle;
    emit draftChanged();
  }
  markSettingsDirty();
  emit arrowStyleChanged();
}

bool Document::finishPolyline() {
  if (m_drag != Drag::Polyline)
    return false;
  // The rubber band to the pointer is no bend: the last click ends the arrow,
  // and repeated clicks on one spot, as a double-click makes, count once.
  QVector<QPointF> line{m_draft->start};
  for (const QPointF &bend : std::as_const(m_draft->points))
    if (QLineF(line.last(), bend).length() >= 2 * screenPixel())
      line.append(bend);
  Annotation arrow = *m_draft;
  m_draft.reset();
  m_drag = Drag::None;
  emit draftChanged();
  if (line.size() >= 2) {
    arrow.start = line.takeFirst();
    arrow.end = line.takeLast();
    arrow.points = line;
    appendAnnotation(arrow);
  }
  updateCursor();
  return true;
}
