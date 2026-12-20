// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QImage>
#include <QList>
#include <QRectF>
#include <QStringList>

#include <atomic>
#include <functional>

// Copies each named output through ext-image-copy-capture-v1 on a private
// Wayland connection. A null image means the caller must capture that output
// another way (protocol missing, transformed output, failure or timeout).
QList<QImage> captureOutputs(const QStringList &names, int timeoutMs);

// Blocks a worker thread, passing consume the selected pixels of one output
// at its native resolution, without the pointer, whenever they change (the
// first frame always). relativeRegion is in logical pixels from the output's
// top-left; logicalOutputSize maps it to buffer pixels. Ends when consume
// returns false or within ~20 ms of stop; returns empty then, else the error.
// Rotated or flipped outputs are refused.
QString streamRegion(const QString &outputName, const QRectF &relativeRegion,
                     const QSizeF &logicalOutputSize,
                     const std::atomic_bool &stop,
                     const std::function<bool(const QImage &)> &consume);
