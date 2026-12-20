// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "scrollstitch.h"

#include <QPainter>
#include <QRandomGenerator>
#include <QTest>

namespace {
// A page of random pixels; its red channel rises from top to bottom.
QImage noisePage(int width, int height, quint32 seed = 1) {
  QRandomGenerator random(seed);
  QImage page(width, height, QImage::Format_RGB32);
  for (int y = 0; y < height; ++y) {
    auto *line = reinterpret_cast<QRgb *>(page.scanLine(y));
    for (int x = 0; x < width; ++x)
      line[x] = qRgb(y * 255 / height, random.bounded(256), random.bounded(256));
  }
  return page;
}

// Text-like: 20-row lines of dark word blocks with white gaps between.
QImage linesPage(int width, int height) {
  QRandomGenerator random(7);
  QImage page(width, height, QImage::Format_RGB32);
  page.fill(Qt::white);
  QPainter painter(&page);
  for (int y = 0; y < height; y += 20)
    for (int x = 8; x < width - 40;) {
      const int word = 10 + random.bounded(40);
      painter.fillRect(x, y + 4, word, 12, QColor(random.bounded(80), 0, 0));
      x += word + 6 + random.bounded(10);
    }
  return page;
}

// A sparse document: short paragraphs of dark antialiased text with wide
// margins, blank gaps, headings and thin rules; `gapAt` opens a long blank.
QImage textPage(int width, int height, int gapAt = -1, int gapHeight = 0) {
  static const QStringList words = {
      "scroll", "capture", "the",   "of",     "window", "frame",  "stitch",
      "a",      "image",   "when",  "region", "rows",   "pixels", "match",
      "and",    "is",      "page",  "down",   "text",   "line"};
  QRandomGenerator random(11);
  QImage page(width, height, QImage::Format_RGB32);
  page.fill(Qt::white);
  QPainter painter(&page);
  painter.setRenderHint(QPainter::TextAntialiasing);
  QFont body = painter.font();
  body.setPixelSize(13);
  QFont heading = body;
  heading.setPixelSize(20);
  heading.setBold(true);
  int y = 30;
  while (y < height) {
    if (gapAt >= 0 && y >= gapAt && y < gapAt + gapHeight) {
      y = gapAt + gapHeight;
      continue;
    }
    if (random.bounded(4) == 0) {
      painter.setFont(heading);
      painter.setPen(QColor(20, 20, 20));
      painter.drawText(40, y + 20, words[random.bounded(words.size())].toUpper());
      y += 34;
    }
    painter.setFont(body);
    painter.setPen(QColor(40, 40, 40));
    for (int line = 1 + random.bounded(4); line > 0; --line, y += 18) {
      QString text;
      while (text.size() < 20 + random.bounded(25))
        text += words[random.bounded(words.size())] + ' ';
      painter.drawText(40, y + 13, text);
    }
    if (random.bounded(3) == 0)
      painter.fillRect(40, y + 8, width - 160, 1, QColor(200, 200, 200));
    y += 25 + random.bounded(45);
  }
  return page;
}

QImage frameAt(const QImage &page, int y, int height) {
  return page.copy(0, y, page.width(), height);
}
} // namespace

class ScrollStitchTest : public QObject {
  Q_OBJECT

private slots:
  void firstFrameIsAdded() {
    const QImage page = noisePage(120, 300);
    ScrollStitch stitch;
    QVERIFY(stitch.image().isNull());
    QCOMPARE(stitch.append(page), ScrollStitch::Result::Added);
    QCOMPARE(stitch.size().height(), 300);
    QCOMPARE(stitch.image(), page);
  }

  void locksFirstMotion_data() {
    QTest::addColumn<QPoint>("step");
    QTest::newRow("down") << QPoint(0, 60);
    QTest::newRow("up") << QPoint(0, -60);
    QTest::newRow("right") << QPoint(60, 0);
    QTest::newRow("left") << QPoint(-60, 0);
  }

  void locksFirstMotion() {
    QFETCH(QPoint, step);
    const QImage page = noisePage(800, 700);
    const QRect start(250, 220, 280, 180);
    const auto frame = [&](QPoint offset) { return page.copy(start.translated(offset)); };
    ScrollStitch stitch;
    using Result = ScrollStitch::Result;
    QCOMPARE(stitch.append(frame({})), Result::Added);
    QCOMPARE(stitch.append(frame({})), Result::Unchanged);
    QCOMPARE(stitch.append(frame({50, 50})), Result::Retry);
    QCOMPARE(stitch.append(frame(step)), Result::Added);
    QCOMPARE(stitch.append(frame({})), Result::Retry);
    QCOMPARE(stitch.append(frame(step + QPoint(step.y(), step.x()))), Result::Retry);
    QCOMPARE(stitch.image(), page.copy(start.united(start.translated(step))));
    QCOMPARE(stitch.append(frame(step * 2)), Result::Added);
    const QImage expected = page.copy(start.united(start.translated(step * 2)));
    QCOMPARE(stitch.size(), expected.size());
    QCOMPARE(stitch.image(), expected);
    QCOMPARE(stitch.preview(800, 700), expected);
    QCOMPARE(stitch.preview(140, 150).size(), expected.size().scaled(140, 150, Qt::KeepAspectRatio));
  }

  void stitchesDownward_data() {
    QTest::addColumn<QImage>("page");
    QTest::newRow("noise") << noisePage(200, 1200);
    QTest::newRow("text") << linesPage(400, 1200);
  }

  void stitchesDownward() {
    QFETCH(QImage, page);
    ScrollStitch stitch;
    int last = 0;
    for (int y : {0, 3, 60, 200, 390, 391, 590}) {
      QCOMPARE(stitch.append(frameAt(page, y, 300)), ScrollStitch::Result::Added);
      last = y;
    }
    QCOMPARE(stitch.size().height(), last + 300);
    QCOMPARE(stitch.image(), frameAt(page, 0, last + 300));
  }

  void stitchesSparseText() {
    const QImage page = textPage(480, 2400);
    ScrollStitch stitch;
    int y = 0;
    QCOMPARE(stitch.append(frameAt(page, 0, 320)), ScrollStitch::Result::Added);
    for (int step : {1, 5, 39, 1, 64, 90, 17, 80, 2, 70, 90, 33, 88, 60, 90, 45}) {
      y += step;
      QCOMPARE(stitch.append(frameAt(page, y, 320)), ScrollStitch::Result::Added);
    }
    QCOMPARE(stitch.size().height(), y + 320);
    QCOMPARE(stitch.image(), frameAt(page, 0, y + 320));
  }

  void neverGuessesInBlankSpace() {
    const QImage page = textPage(480, 2400, 500, 900);
    ScrollStitch stitch;
    for (int y = 0; y + 320 <= 1700; y += 60) {
      const ScrollStitch::Result result = stitch.append(frameAt(page, y, 320));
      // Once the frame shows nothing but blank, its position is unknowable.
      if (y >= 500 && y + 320 <= 1400)
        QVERIFY(result != ScrollStitch::Result::Added);
    }
    QCOMPARE(stitch.image(), frameAt(page, 0, stitch.size().height()));
  }

  void ignoresHoverChanges() {
    const QImage page = textPage(480, 1600);
    ScrollStitch stitch;
    stitch.append(frameAt(page, 100, 320));
    QImage hovered = frameAt(page, 100, 320);
    QPainter painter(&hovered);
    painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    painter.fillRect(30, 140, 300, 20, QColor(215, 230, 255));
    painter.fillRect(400, 20, 60, 24, QColor(180, 180, 180));
    painter.end();
    QCOMPARE(stitch.append(hovered), ScrollStitch::Result::Unchanged);
    QCOMPARE(stitch.size().height(), 320);
    QCOMPARE(stitch.append(frameAt(page, 170, 320)), ScrollStitch::Result::Added);
    QCOMPARE(stitch.image(), frameAt(page, 100, 390));
  }

  void reportsUnchanged() {
    const QImage page = noisePage(120, 600);
    ScrollStitch stitch;
    stitch.append(frameAt(page, 0, 300));
    QCOMPARE(stitch.append(frameAt(page, 0, 300)), ScrollStitch::Result::Unchanged);
    QCOMPARE(stitch.size().height(), 300);
  }

  void refusesAndRecovers() {
    const QImage page = noisePage(160, 1200);
    ScrollStitch stitch;
    QCOMPARE(stitch.append(frameAt(page, 0, 300)), ScrollStitch::Result::Added);
    QCOMPARE(stitch.append(frameAt(page, 150, 300)), ScrollStitch::Result::Added);
    // Scrolled back up, too far down, unrelated, and of another size.
    QCOMPARE(stitch.append(frameAt(page, 100, 300)), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.append(frameAt(page, 800, 300)), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.append(noisePage(160, 300, 99)), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.append(frameAt(page, 200, 200)), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.append(QImage()), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.size().height(), 450);
    QCOMPARE(stitch.append(frameAt(page, 250, 300)), ScrollStitch::Result::Added);
    QCOMPARE(stitch.image(), frameAt(page, 0, 550));
  }

  void ambiguousAxisDoesNotLock() {
    // On a diagonal pattern, down and right can be identical.
    QImage page(320, 320, QImage::Format_RGB32);
    QRandomGenerator random(9);
    for (int diagonal = 0; diagonal < 639; ++diagonal) {
      const QRgb color = random.generate() | 0xff000000;
      for (int x = std::max(0, diagonal - 319); x <= std::min(diagonal, 319); ++x)
        page.setPixel(x, diagonal - x, color);
    }
    ScrollStitch stitch;
    const QImage first = page.copy(0, 0, 240, 240);
    stitch.append(first);
    QCOMPARE(stitch.append(page.copy(40, 0, 240, 240)), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.image(), first);
  }

  void refusesRepeatedContent() {
    // Identical 20-row lines: a 10-row scroll fits as well as -10 or 30.
    QImage page(200, 1200, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter painter(&page);
    for (int y = 0; y < page.height(); y += 20)
      painter.fillRect(10, y + 4, 150, 12, Qt::black);
    painter.end();
    ScrollStitch stitch;
    stitch.append(frameAt(page, 0, 300));
    QCOMPARE(stitch.append(frameAt(page, 10, 300)), ScrollStitch::Result::Retry);
    QCOMPARE(stitch.size().height(), 300);
  }

  void keepsStickyHeaderAndFooterOnce() {
    const QImage content = noisePage(200, 1200);
    const QImage header = noisePage(200, 40, 2);
    const QImage footer = noisePage(200, 30, 3);
    const auto frame = [&](int y) {
      QImage image(200, 300, QImage::Format_RGB32);
      QPainter painter(&image);
      painter.drawImage(0, 0, header);
      painter.drawImage(0, 40, frameAt(content, y, 230));
      painter.drawImage(0, 270, footer);
      return image;
    };
    QImage expected(200, 40 + 260 + 230 + 30, QImage::Format_RGB32);
    QPainter painter(&expected);
    painter.drawImage(0, 0, header);
    painter.drawImage(0, 40, frameAt(content, 0, 260 + 230));
    painter.drawImage(0, 40 + 260 + 230, footer);
    painter.end();
    for (int degrees : {0, 90, 180, 270}) {
      const QTransform rotation = QTransform().rotate(degrees);
      ScrollStitch stitch;
      for (int y : {0, 50, 130, 131, 260})
        QCOMPARE(stitch.append(frame(y).transformed(rotation)), ScrollStitch::Result::Added);
      QCOMPARE(stitch.image(), expected.transformed(rotation));
    }
  }

  void stopsWhenFull() {
    const QImage page = noisePage(64, 34000);
    ScrollStitch stitch;
    int y = 0;
    ScrollStitch::Result result = stitch.append(frameAt(page, 0, 400));
    while (result == ScrollStitch::Result::Added && y + 250 + 400 <= page.height())
      result = stitch.append(frameAt(page, y += 250, 400));
    QCOMPARE(result, ScrollStitch::Result::Full);
    const int height = stitch.size().height();
    QVERIFY(height <= 32767);
    QVERIFY(height + 250 > 32767);
    QCOMPARE(stitch.image(), frameAt(page, 0, height));
    // A smaller step still fits.
    QCOMPARE(stitch.append(frameAt(page, y - 250 + 10, 400)), ScrollStitch::Result::Added);
    QCOMPARE(stitch.size().height(), height + 10);
  }

  void previewFits() {
    const QImage page = noisePage(200, 1200);
    ScrollStitch stitch;
    QVERIFY(stitch.preview(100, 100).isNull());
    for (int y : {0, 180, 360, 540, 720, 900})
      stitch.append(frameAt(page, y, 300));
    QCOMPARE(stitch.size().height(), 1200);

    const QImage small = stitch.preview(100, 300);
    QCOMPARE(small.size(), QSize(50, 300));
    // Strips land in place: red follows the page's top-to-bottom ramp.
    for (int y : {10, 150, 290})
      QVERIFY(std::abs(qRed(small.pixel(25, y)) - y * 255 / 300) <= 4);
    QCOMPARE(stitch.preview(1000, 5000).size(), QSize(200, 1200));
    QVERIFY(stitch.preview(0, 100).isNull());
  }
};

QTEST_MAIN(ScrollStitchTest)
#include "scrollstitch.moc"
