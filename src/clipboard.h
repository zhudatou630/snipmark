// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QString>

class QImage;

// Blocking; call off the GUI thread for large images.
QByteArray encodePng(const QImage &image);
// Hands bytes to wl-copy, which keeps serving them after this returns.
bool copyToClipboard(const QByteArray &bytes, const QString &mimeType,
                     QString *error);
