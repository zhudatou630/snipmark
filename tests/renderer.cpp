// SPDX-FileCopyrightText: 2026 zhudatou630
// SPDX-License-Identifier: GPL-3.0-only

#include "capture.h"
#include "clipboard.h"
#include "renderer.h"

#include <QGuiApplication>
#include <QTest>

namespace {
const QColor red("#ff4b55");

// A monitor with fine detail, alternating every pixel.
CaptureMonitor monitor(QRectF geometry, int scale) {
  CaptureMonitor result;
  result.geometry = geometry;
  result.image = QImage((geometry.size() * scale).toSize(), QImage::Format_RGB32);
  for (int y = 0; y < result.image.height(); ++y)
    for (int x = 0; x < result.image.width(); ++x)
      result.image.setPixel(x, y, (x + y) % 2 ? 0xff202020 : 0xffe0e0e0);
  return result;
}

Annotation mark(Annotation::Type type, QPointF start, QPointF end = {}) {
  Annotation result{type, start, end.isNull() ? start : end};
  result.color = red;
  return result;
}

int count(const QImage &image, QRect area, const QColor &color) {
  int found = 0;
  for (int y = area.top(); y <= area.bottom(); ++y)
    for (int x = area.left(); x <= area.right(); ++x)
      found += image.pixelColor(x, y) == color;
  return found;
}
} // namespace

class RendererTest : public QObject {
  Q_OBJECT
  const QVector<CaptureMonitor> m_monitors{monitor({0, 0, 100, 100}, 2)};
  const QRectF m_all{0, 0, 100, 100};

private slots:
  void eachMarkReachesTheExport() {
    Annotation pen = mark(Annotation::Pen, {10, 80}, {50, 80});
    pen.points = {{10, 80}, {30, 80}, {50, 80}};
    Annotation text = mark(Annotation::Text, {10, 60});
    text.text = QStringLiteral("Hi\nHi");
    Annotation marker = mark(Annotation::Marker, {70, 30});
    marker.number = 7;
    // Each mark and an export pixel that only it paints.
    const QList<std::pair<Annotation, QPoint>> cases{
        {mark(Annotation::Rect, {10, 10}, {50, 50}), {20, 60}},
        {mark(Annotation::Ellipse, {10, 10}, {50, 50}), {20, 60}},
        {mark(Annotation::Arrow, {10, 10}, {50, 50}), {60, 60}},
        {pen, {60, 160}},
        {marker, {124, 60}},
    };
    for (const auto &[item, pixel] : cases) {
      const QImage image = Renderer::render(m_all, m_monitors, {item}, {});
      QCOMPARE(image.size(), QSize(200, 200));
      QCOMPARE(image.pixelColor(pixel), red);
    }
    const QImage image = Renderer::render(m_all, m_monitors, {text}, {});
    // Both lines, the second one line height below the first.
    QVERIFY(count(image, QRect(20, 100, 60, 25), red) > 20);
    QVERIFY(count(image, QRect(20, 150, 60, 25), red) > 20);
    // The offset moves every mark.
    const QImage moved = Renderer::render(
        m_all, m_monitors, {mark(Annotation::Rect, {10, 10}, {50, 50})}, {10, 0});
    QCOMPARE(moved.pixelColor(40, 60), red);
    QVERIFY(moved.pixelColor(20, 60) != red);
  }

  void redactionCoversEveryPixelButNotMarks() {
    const Annotation rect = mark(Annotation::Rect, {20, 20}, {40, 40});
    // Fractional edges, at twice the scale: pixels 20 to 119 each touch it.
    Annotation redaction = mark(Annotation::Redact, {10.3, 10.3}, {59.7, 59.7});
    // A see-through color would let the screenshot show.
    redaction.color = QColor(0, 0, 0, 40);
    const QImage image = Renderer::render(m_all, m_monitors, {rect, redaction}, {});
    // Nothing of the screenshot shows through, edges included: another
    // screenshot gives the same pixels there.
    QVector<CaptureMonitor> inverted = m_monitors;
    inverted.first().image.invertPixels();
    const QRect covered(20, 20, 100, 100);
    QCOMPARE(Renderer::render(m_all, inverted, {rect, redaction}, {}).copy(covered),
             image.copy(covered));
    QCOMPARE(image.pixelColor(covered.topLeft()), QColor(Qt::black));
    QCOMPARE(image.pixelColor(covered.bottomRight()), QColor(Qt::black));
    // Outside it the detail stays; added later, it is beneath the rect.
    QVERIFY(image.pixelColor(150, 150) != image.pixelColor(151, 150));
    QCOMPARE(image.pixelColor(40, 60), red);
  }

  void resolutionFollowsOnlyTouchedMonitors() {
    const QVector<CaptureMonitor> monitors{monitor({0, 0, 100, 100}, 1),
                                           monitor({100, 0, 100, 100}, 2)};
    QCOMPARE(Renderer::render({10, 10, 50, 50}, monitors, {}, {}).size(),
             QSize(50, 50));
    const QImage both = Renderer::render({50, 10, 100, 50}, monitors, {}, {});
    QCOMPARE(both.size(), QSize(200, 100));
    // The 1x monitor is upscaled into its half, the 2x one copied.
    QCOMPARE(both.pixelColor(150, 50), monitors[1].image.pixelColor(50, 70));
  }

  void unmarkedWholePixelsAreTheScreenshotItself() {
    const QImage &screenshot = m_monitors.first().image;
    QCOMPARE(Renderer::render(m_all, m_monitors, {}, {}).cacheKey(), screenshot.cacheKey());
    QCOMPARE(Renderer::render({10.5, 20, 30, 40}, m_monitors, {}, {}),
             screenshot.copy(21, 40, 60, 80));
    // Half a source pixel, or a mark, still paints.
    const auto painted = QImage::Format_ARGB32_Premultiplied;
    QCOMPARE(Renderer::render({10.25, 20, 30, 40}, m_monitors, {}, {}).format(), painted);
    QCOMPARE(Renderer::render(m_all, m_monitors, {mark(Annotation::Rect, {10, 10}, {20, 20})}, {})
                 .format(),
             painted);
  }

  void pngIsLosslessAndCompressed() {
    const QImage image = Renderer::render({0, 0, 200, 100}, {monitor({0, 0, 200, 100}, 2)},
                                          {}, {});
    const QByteArray png = encodePng(image);
    QVERIFY(!png.isEmpty());
    // Uncompressed would be 400x200x4 bytes; the checkerboard packs tightly.
    QVERIFY(png.size() < image.sizeInBytes() / 10);
    QCOMPARE(QImage::fromData(png).convertToFormat(image.format()), image);
  }
};

int main(int argc, char **argv) {
  // Text needs fonts, which need a QGuiApplication.
  QGuiApplication app(argc, argv);
  RendererTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "renderer.moc"
