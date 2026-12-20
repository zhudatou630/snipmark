// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "document.h"

#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

// Paints the marks on one screen's overlay with the export's Renderer. The
// added marks repaint only when they or the selection change; a draft layer
// holds the mark being drawn and covers only that mark's extent.
class AnnotationLayer : public QQuickPaintedItem {
  Q_OBJECT
  QML_ELEMENT
  // Set once. Not named document: QML would resolve `document: document` to
  // the property itself.
  Q_PROPERTY(Document *annotations MEMBER m_document)
  Q_PROPERTY(bool draft MEMBER m_draft)
  Q_PROPERTY(QRectF screenRect MEMBER m_screenRect NOTIFY screenRectChanged)

public:
  using QQuickPaintedItem::QQuickPaintedItem;
  void componentComplete() override;
  void paint(QPainter *painter) override;

signals:
  void screenRectChanged();

private:
  void refresh();
  QRectF local(const QRectF &desktop) const;

  Document *m_document = nullptr;
  QRectF m_screenRect;
  bool m_draft = false;
};
