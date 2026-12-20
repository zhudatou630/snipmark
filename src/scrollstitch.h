// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QImage>
#include <QList>

#include <vector>

// The first reliable displacement locks the axis and direction. Refused
// frames never replace the reference, so scrolling back into overlap resumes.
class ScrollStitch {
public:
  enum class Result { Added, Unchanged, Retry, Full };

  Result append(const QImage &frame);
  QImage image() const;
  QSize size() const { return m_size; }
  QImage preview(int maxWidth, int maxHeight) const;

private:
  QList<QImage> m_strips;    // always in reading order
  std::vector<uchar> m_gray; // sampled luma of the last accepted frame
  QSize m_frameSize;
  QSize m_size{0, 0};
  bool m_horizontal = false;
  int m_direction = 0; // -1 up/left, +1 down/right, 0 undecided
};
