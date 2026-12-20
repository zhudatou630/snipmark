// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QColor>
#include <QPointF>
#include <QString>
#include <QVector>

struct Annotation {
  // In the order of the toolbar's tool names, see Document::setTool().
  enum Type { Rect, Ellipse, Arrow, Pen, Text, Redact, Marker };
  enum ArrowStyle { OpenHead, FilledHead, BothHeads, NoHead };
  Type type = Rect;
  QPointF start, end;
  QVector<QPointF> points; // pen samples; an arrow's bends between start and end
  QColor color;
  QString text;   // text
  int number = 0; // marker
  // Line width, a text's pixel size or a marker's radius; 0 is the type's
  // default, see defaultSize().
  qreal size = 0;
  int style = OpenHead; // arrow

  static constexpr qreal defaultSize(Type type) {
    return type == Text ? 22 : type == Marker ? 13 : 3;
  }
};
