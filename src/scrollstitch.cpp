// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "scrollstitch.h"

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>

// The matching thresholds follow omasnap's stitcher (MIT, Tobi Lütke).
namespace {
constexpr int kSampleColumns = 160;
constexpr int kMinOverlap = 32;
constexpr int kMaxEdge = 32767;          // the longest edge common viewers open
constexpr qint64 kMaxPixels = 64LL << 20; // 256 MiB of RGB32
constexpr double kStillError = 1.0;
constexpr double kMaxMatchError = 12.0;
constexpr double kMinConfidence = 1.1;
constexpr double kMinMargin = 0.75;
constexpr double kInf = std::numeric_limits<double>::infinity();

// Sampled luma, with the scrolling axis at full resolution.
struct Gray {
  const std::vector<uchar> &pixels;
  int cols;
  int at(int y, int c) const { return pixels[size_t(y) * cols + c]; }
};

// Sample columns as rows for horizontal motion without rotating the image.
std::vector<uchar> sample(const QImage &frame, bool horizontal) {
  const int width = horizontal ? frame.height() : frame.width();
  const int length = horizontal ? frame.width() : frame.height();
  const int cols = std::min(width, kSampleColumns);
  std::vector<uchar> gray(size_t(length) * cols);
  if (horizontal) {
    for (int c = 0; c < cols; ++c) {
      const int y = (2 * c + 1) * width / (2 * cols);
      const auto *line = reinterpret_cast<const QRgb *>(frame.constScanLine(y));
      for (int x = 0; x < length; ++x)
        gray[size_t(x) * cols + c] = qGray(line[x]);
    }
  } else {
    for (int y = 0; y < length; ++y) {
      const auto *line = reinterpret_cast<const QRgb *>(frame.constScanLine(y));
      for (int c = 0; c < cols; ++c)
        gray[size_t(y) * cols + c] = qGray(line[(2 * c + 1) * width / (2 * cols)]);
    }
  }
  return gray;
}

double rowError(const Gray &prev, int prevRow, const Gray &cur, int curRow) {
  int sum = 0;
  for (int c = 0; c < prev.cols; ++c)
    sum += std::abs(prev.at(prevRow, c) - cur.at(curRow, c));
  return double(sum) / prev.cols;
}

// Mean error when cur row y shows prev row y + shift, over every `step`th
// row where both lie in the band [top, top + band). Using the whole overlap
// lets sparse text outweigh the blank space around it.
double score(const Gray &prev, const Gray &cur, int top, int band, int shift,
             int step) {
  const int curStart = top + std::max(0, -shift);
  const int curEnd = top + band - std::max(0, shift);
  double sum = 0;
  int rows = 0;
  for (int y = curStart; y < curEnd; y += step, ++rows)
    sum += rowError(prev, y + shift, cur, y);
  return rows ? sum / rows : kInf;
}

struct Sample {
  int shift;
  double error;
};

struct Match {
  int shift = 0;
  double error = kInf;
  int fixedEdge = 0;
};

Match match(const std::vector<uchar> &previous, const std::vector<uchar> &pixels,
            int frameHeight) {
  const int cols = int(pixels.size() / frameHeight);
  const Gray prev{previous, cols};
  const Gray cur{pixels, cols};

  // Ignore stationary edges (a header, footer or fixed columns).
  const int maxEdge = frameHeight / 4;
  int lead = 0;
  while (lead < maxEdge && rowError(prev, lead, cur, lead) <= kStillError)
    ++lead;
  int trail = 0;
  while (trail < maxEdge && rowError(prev, frameHeight - 1 - trail, cur,
                                     frameHeight - 1 - trail) <= kStillError)
    ++trail;

  const int band = frameHeight - lead - trail;
  const int extent = std::max(band / 3, kMinOverlap);
  const int maxShift = band - extent;
  if (maxShift < 1)
    return {};
  const double still = score(prev, cur, lead, band, 0, 1);
  if (still <= kStillError)
    return {0, still};

  // Score every shift on a few rows, then refine the best few on all rows.
  // Zero takes part so an in-place change (hover) is not read as a scroll.
  const int coarseStep = std::max(1, extent / 32);
  std::vector<Sample> coarse;
  coarse.reserve(size_t(maxShift) * 2 + 1);
  for (int shift = -maxShift; shift <= maxShift; ++shift)
    coarse.push_back({shift, score(prev, cur, lead, band, shift, coarseStep)});
  std::stable_sort(coarse.begin(), coarse.end(),
                   [](const Sample &a, const Sample &b) { return a.error < b.error; });
  Sample best{0, kInf};
  for (size_t i = 0; i < std::min<size_t>(12, coarse.size()); ++i)
    for (int shift = coarse[i].shift - 1; shift <= coarse[i].shift + 1; ++shift)
      if (std::abs(shift) <= maxShift)
        if (const double e = score(prev, cur, lead, band, shift, 1); e < best.error)
          best = {shift, e};
  // A second, distant shift that fits nearly as well means repeated content.
  const int neighborhood = std::clamp(frameHeight / 256, 6, 16);
  double runner = kInf;
  int checked = 0;
  for (const Sample &s : coarse) {
    if (std::abs(s.shift - best.shift) <= neighborhood)
      continue;
    runner = std::min(runner, score(prev, cur, lead, band, s.shift, 1));
    if (++checked == 8)
      break;
  }
  if (best.error > kMaxMatchError || runner < best.error * kMinConfidence ||
      runner - best.error < kMinMargin)
    return {};
  return {best.shift, best.error, best.shift < 0 ? lead : trail};
}

QRect stripRect(bool horizontal, int start, int count, int cross) {
  return horizontal ? QRect(start, 0, count, cross) : QRect(0, start, cross, count);
}
} // namespace

ScrollStitch::Result ScrollStitch::append(const QImage &input) {
  if (input.isNull())
    return Result::Retry;
  const QImage frame = input.convertToFormat(QImage::Format_RGB32);
  const int width = frame.width(), height = frame.height();
  if (m_strips.isEmpty()) {
    if (std::max(width, height) > kMaxEdge || qint64(width) * height > kMaxPixels)
      return Result::Full;
    m_strips = {frame};
    m_gray = sample(frame, false);
    m_frameSize = m_size = frame.size();
    return Result::Added;
  }
  if (frame.size() != m_frameSize)
    return Result::Retry;

  bool horizontal = m_horizontal;
  auto pixels = sample(frame, horizontal);
  Match motion = match(m_gray, pixels, horizontal ? width : height);
  if (!m_direction && (motion.shift || motion.error != 0)) {
    auto columns = sample(frame, true);
    const Match across = match(sample(m_strips.first(), true), columns, width);
    // Don't guess an axis when both explain the motion equally well.
    if (motion.shift && across.shift && std::abs(motion.error - across.error) < kMinMargin)
      return Result::Retry;
    if (across.error < motion.error) {
      horizontal = true;
      motion = across;
      pixels = std::move(columns);
    }
  }
  if (!motion.shift)
    return motion.error == kInf ? Result::Retry : Result::Unchanged;
  const int direction = motion.shift < 0 ? -1 : 1;
  if (m_direction && direction != m_direction)
    return Result::Retry;

  const int delta = std::abs(motion.shift);
  const QSize next = m_size + (horizontal ? QSize(delta, 0) : QSize(0, delta));
  if (std::max(next.width(), next.height()) > kMaxEdge ||
      qint64(next.width()) * next.height() > kMaxPixels)
    return Result::Full;

  // Replace the stationary edge on the growing end, never reverse the pixels.
  const bool prepend = direction < 0;
  const int cross = horizontal ? height : width;
  const int count = delta + motion.fixedEdge;
  const int start = prepend ? 0 : (horizontal ? width : height) - count;
  const QImage added = frame.copy(stripRect(horizontal, start, count, cross));
  if (added.isNull())
    return Result::Full;
  for (int cut = motion.fixedEdge; cut > 0;) {
    QImage &edge = prepend ? m_strips.first() : m_strips.last();
    const int length = horizontal ? edge.width() : edge.height();
    if (length > cut) {
      edge = edge.copy(stripRect(horizontal, prepend ? cut : 0, length - cut, cross));
      break;
    }
    cut -= length;
    if (prepend)
      m_strips.removeFirst();
    else
      m_strips.removeLast();
  }
  if (prepend)
    m_strips.prepend(added);
  else
    m_strips.append(added);
  m_horizontal = horizontal;
  m_direction = direction;
  m_gray = std::move(pixels);
  m_size = next;
  return Result::Added;
}

QImage ScrollStitch::image() const {
  return preview(m_size.width(), m_size.height());
}

QImage ScrollStitch::preview(int maxWidth, int maxHeight) const {
  if (m_strips.isEmpty() || maxWidth <= 0 || maxHeight <= 0)
    return {};
  const double scale = std::min({1.0, double(maxWidth) / m_size.width(),
                                 double(maxHeight) / m_size.height()});
  QImage result(std::max(1, qRound(m_size.width() * scale)),
                std::max(1, qRound(m_size.height() * scale)), QImage::Format_RGB32);
  if (result.isNull())
    return {};
  const int cross = m_horizontal ? result.height() : result.width();
  QPainter painter(&result);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, scale < 1);
  int offset = 0;
  for (const QImage &strip : m_strips) {
    const int start = qRound(offset * scale);
    offset += m_horizontal ? strip.width() : strip.height();
    const int end = qRound(offset * scale);
    if (end > start)
      painter.drawImage(stripRect(m_horizontal, start, end - start, cross), strip);
  }
  return result;
}
