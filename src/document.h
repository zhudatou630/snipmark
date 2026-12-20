// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "annotation.h"

#include <QHash>
#include <QObject>
#include <QRectF>
#include <QTimer>

#include <optional>

// What the user chose and drew on a capture: the selection, the marks with
// their undo history, and the pointer gestures that change them. A mark can be
// selected to move, resize, recolor or delete it. Holds no pixels; all
// coordinates are desktop logical ones.
class Document final : public QObject {
  Q_OBJECT
  Q_PROPERTY(QRectF selection READ selection NOTIFY selectionChanged)
  Q_PROPERTY(QRectF hovered READ hovered NOTIFY hoveredChanged)
  Q_PROPERTY(bool selected READ selected NOTIFY selectedChanged)
  Q_PROPERTY(bool adjustingSelection READ adjustingSelection NOTIFY adjustingSelectionChanged)
  Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
  Q_PROPERTY(QString annotationColor READ annotationColor WRITE
                 setAnnotationColor NOTIFY annotationColorChanged)
  Q_PROPERTY(int annotationCount READ annotationCount NOTIFY annotationsChanged)
  Q_PROPERTY(bool canUndo READ canUndo NOTIFY annotationsChanged)
  Q_PROPERTY(bool canRedo READ canRedo NOTIFY annotationsChanged)
  // The Qt::CursorShape for the pointer: a mark or handle under it, else the tool's.
  Q_PROPERTY(int cursorShape READ cursorShape NOTIFY cursorShapeChanged)
  // The current tool's line width, text size or marker radius; 0 if it has none.
  Q_PROPERTY(qreal toolSize READ toolSize NOTIFY sizesChanged)
  // The text tool's size, which the editor types in.
  Q_PROPERTY(qreal textSize READ textSize NOTIFY sizesChanged)
  // What the wheel and the size slider set: the selected mark's size, else
  // the tool's; 0, with no range, when it has none.
  Q_PROPERTY(qreal size READ size NOTIFY sizesChanged)
  Q_PROPERTY(qreal sizeMinimum READ sizeMinimum NOTIFY sizesChanged)
  Q_PROPERTY(qreal sizeMaximum READ sizeMaximum NOTIFY sizesChanged)
  Q_PROPERTY(int arrowStyle READ arrowStyle NOTIFY arrowStyleChanged)
  Q_PROPERTY(int toolbarScreen READ toolbarScreen NOTIFY selectionChanged)
  // Screen pixels per canvas pixel, so a canvas keeps its drag threshold and
  // hit tolerances in screen pixels; regions picked on the desktop ignore it.
  Q_PROPERTY(qreal canvasZoom READ canvasZoom WRITE setCanvasZoom NOTIFY canvasZoomChanged)

public:
  explicit Document(QObject *parent = nullptr);
  ~Document() override;

  // Starts over on these screens, each a pointer index, with the windows a
  // hover can pick besides whole screens.
  void reset(const QVector<QRectF> &screens = {},
             const QVector<QRectF> &windows = {});
  // Starts over on one canvas of this size, screen 0 at (0, 0), wholly
  // selected for good: no gesture or key changes or drops the selection,
  // until reset().
  void startCanvas(const QSizeF &size);
  QRectF selection() const { return m_selection; }
  QRectF hovered() const { return m_hovered; }
  bool selected() const { return m_selected; }
  bool adjustingSelection() const { return m_drag == Drag::Move || m_drag == Drag::Resize; }
  QString tool() const { return m_tool; }
  QString annotationColor() const { return m_annotationColor; }
  const QVector<Annotation> &annotations() const { return m_annotations; }
  int annotationCount() const { return m_annotations.size(); }
  bool canUndo() const { return !m_undo.isEmpty(); }
  bool canRedo() const { return !m_redo.isEmpty(); }
  // The mark that moves, resizes, recolors or deletes, or -1.
  int selectedMark() const { return m_selectedMark; }
  int cursorShape() const { return m_cursorShape; }
  qreal toolSize() const { return m_sizes.value(m_tool); }
  qreal textSize() const { return m_sizes.value(QStringLiteral("text")); }
  int arrowStyle() const { return m_arrowStyle; }
  qreal size() const;
  qreal sizeMinimum() const;
  qreal sizeMaximum() const;
  // The mark being drawn, not yet added.
  const std::optional<Annotation> &draft() const { return m_draft; }
  // Where the marks and the draft are drawn: their points plus this.
  QPointF annotationOffset() const { return m_offset; }
  // A mark being drawn, a polyline arrow included, is not added yet.
  bool drawing() const { return m_drag == Drag::Draw || m_drag == Drag::Polyline; }
  QPointF pointer() const { return m_pointer; }
  int toolbarScreen() const;
  qreal canvasZoom() const { return m_canvasZoom; }
  // Ignores zooms that are not positive and finite.
  void setCanvasZoom(qreal zoom);
  // The screen that shows rect's size: the one with its top-left corner, else
  // the one it covers most.
  Q_INVOKABLE int labelScreen(const QRectF &rect) const;

  // x and y are logical coordinates on the screen at screenIndex.
  Q_INVOKABLE void pointerMove(int screenIndex, qreal x, qreal y);
  Q_INVOKABLE void pointerPress(int screenIndex, qreal x, qreal y);
  Q_INVOKABLE void pointerRelease(int screenIndex, qreal x, qreal y);
  Q_INVOKABLE void cancelPointerAction();
  // Whether a press there would take hold of a mark or its handle, which the
  // text tool must not cover with a new label.
  Q_INVOKABLE bool markUnder(int screenIndex, qreal x, qreal y) const;
  Q_INVOKABLE void deleteSelectedMark();
  // Grows or shrinks size() by wheel notches.
  Q_INVOKABLE void adjustSize(int notches);
  // Sets size(), rounded to the range's steps and kept within it.
  Q_INVOKABLE void setSize(qreal size);
  // The next arrow style, for new arrows and a selected one.
  Q_INVOKABLE void cycleArrowStyle();
  // Ends the polyline arrow being clicked out, adding it if it has a second
  // point; false if none was under way.
  Q_INVOKABLE bool finishPolyline();
  // Right-click: backs out one level, never losing a mark. Ends a polyline
  // or a drag, else deselects the mark, else drops a region with no marks
  // to pick again. With marks it keeps all; false only with no region,
  // when there is nothing to back out of and the capture may close.
  Q_INVOKABLE bool stepBack();
  // x and y are desktop coordinates of the first line's middle.
  Q_INVOKABLE void addText(qreal x, qreal y, const QString &text);
  Q_INVOKABLE void undo();
  Q_INVOKABLE void redo();
  Q_INVOKABLE void setTool(const QString &tool);
  Q_INVOKABLE void restoreToolBeforeText();
  Q_INVOKABLE void setAnnotationColor(const QString &color);
  Q_INVOKABLE void setAnnotationColorFromHsv(qreal hue, qreal saturation,
                                             qreal value);
  // Stores the color, the sizes and the arrow style for the next capture.
  Q_INVOKABLE void saveSettings();
  Q_INVOKABLE void adjustSelectionEdge(int key, bool shrink);

signals:
  void selectionChanged();
  void hoveredChanged();
  void selectedChanged();
  void adjustingSelectionChanged();
  void toolChanged();
  void annotationColorChanged();
  void annotationsChanged();
  void draftChanged();
  void selectedMarkChanged();
  void cursorShapeChanged();
  void sizesChanged();
  void arrowStyleChanged();
  void canvasZoomChanged();
  // A size just set by adjustSize(), for the overlay to show.
  void sizeAdjusted(qreal size);

private:
  // Polyline: an arrow clicked out one bend at a time, between button presses.
  enum class Drag { None, Select, Move, Resize, Draw, Polyline, MarkMove, MarkResize };
  // An arrow's ends and bends (ArrowBend + index), beside box edges 1, 2, 4, 8.
  enum { ArrowStart = 16, ArrowEnd = 32, ArrowBend = 64 };
  // What a run of restyling steps changes, so each run undoes as one step.
  enum class Restyle { None, Color, Size, ArrowStyle };

  QPointF globalPoint(int screenIndex, qreal x, qreal y) const;
  QRectF desktop() const;
  QRectF candidateAt(const QPointF &point) const;
  // The screen rect covers most, or -1.
  int overlapScreen(const QRectF &rect) const;
  void setSelection(const QRectF &rect);
  void setHovered(const QRectF &rect);
  void appendAnnotation(const Annotation &item);
  // Records the marks as they are, before a change, as one undo step.
  void commit();
  // Emits annotationsChanged, so canRedo follows.
  void clearRedo();
  void setSelectedMark(int index);
  // Drops the region and its marks and history, to pick a region again.
  void dropSelection();
  // Topmost mark under a desktop point inside the selection, or -1.
  int markAt(const QPointF &point) const;
  // The selected mark's handle under a desktop point: box edges, ArrowStart or
  // ArrowEnd; 0 for none.
  int markHandleAt(const QPointF &point) const;
  // Takes hold of the mark or handle under point; false if there is none.
  bool grabMark(const QPointF &point);
  void updateCursor();
  // Starts an undo step unless a run of the same restyling is under way.
  void restyle(Restyle kind);
  void markSettingsDirty();
  // The tool whose sizes size() follows: the selected mark's, else the current.
  QString sizeTool() const;
  bool sizingMark() const { return m_selectedMark >= 0 && m_drag == Drag::None; }
  // One screen pixel in document coordinates.
  qreal screenPixel() const { return m_canvas ? 1 / m_canvasZoom : 1; }

  QVector<QRectF> m_screens;
  QVector<QRectF> m_windows;
  QRectF m_selection;
  QRectF m_hovered;
  QRectF m_initialSelection;
  QPointF m_press;
  QPointF m_pointer{-1e9, -1e9};
  Drag m_drag = Drag::None;
  bool m_selected = false;
  bool m_canvas = false;
  qreal m_canvasZoom = 1;
  bool m_moved = false;
  int m_resizeEdges = 0;
  QString m_tool = QStringLiteral("select");
  QString m_toolBeforeText = QStringLiteral("select");
  QString m_annotationColor = QStringLiteral("#ff4b55");
  QTimer m_saveTimer;
  bool m_settingsDirty = false;
  QVector<Annotation> m_annotations;
  // Earlier and undone states of m_annotations, one per step.
  QVector<QVector<Annotation>> m_undo;
  QVector<QVector<Annotation>> m_redo;
  int m_selectedMark = -1;
  int m_markHandle = 0;
  // The marks when a mark drag began, for its undo step or a cancel.
  QVector<Annotation> m_marksBeforeDrag;
  Restyle m_restyling = Restyle::None;
  // Each drawing tool's size, see toolSize().
  QHash<QString, qreal> m_sizes;
  int m_arrowStyle = Annotation::OpenHead;
  int m_cursorShape = Qt::ArrowCursor;
  std::optional<Annotation> m_draft;
  QPointF m_offset;
  QPointF m_initialOffset;
};
