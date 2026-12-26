#include "lerp/kit/Glyphs.hpp"

#include <QCache>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <numbers>
#include <string_view>
#include <tuple>

namespace lerp::kit {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr int kGlyphCacheMaxEntries = 256;

struct GlyphCacheKey {
  QString kind;
  int pixW = 0;
  int pixH = 0;
  QRgb rgba = 0;
  int levelQ = 60;
  bool flag = false;

  bool operator==(const GlyphCacheKey& o) const {
    return std::tie(pixW, pixH, rgba, levelQ, flag, kind)
        == std::tie(o.pixW, o.pixH, o.rgba, o.levelQ, o.flag, o.kind);
  }

  bool operator!=(const GlyphCacheKey& o) const {
    return !(*this == o);
  }
};

std::size_t qHash(const GlyphCacheKey& k, std::size_t seed = 0) noexcept {
  return qHashMulti(seed, k.kind, k.pixW, k.pixH, k.rgba, k.levelQ, k.flag);
}

struct GlyphImageCache {
  QMutex mutex;
  QCache<GlyphCacheKey, QImage> images{kGlyphCacheMaxEntries};
};

GlyphImageCache& glyphCache() {
  static GlyphImageCache cache;
  return cache;
}

class GlyphTextureNode final : public QSGSimpleTextureNode {
public:
  GlyphCacheKey cacheKey;
  QQuickWindow* textureWindow = nullptr;
};

int quantizeLevel(qreal level) {
  if (std::isnan(level))
    return 0;
  const qreal clamped = std::clamp<qreal>(level, -1000.0, 1000.0);
  const int q = qRound(clamped * 20.0);
  if (clamped > 0.0 && q == 0)
    return 1;
  return q;
}

// Converts an HTML5 Canvas 2D clockwise arc (y-down, radians: 0=3h, +PI/2=6h,
// -PI/2=12h, PI=9h) into QPainterPath CCW degrees (0=3h, +90=12h, -90=6h).
void canvasArcToPath(QPainterPath& path,
                     qreal cx,
                     qreal cy,
                     qreal r,
                     qreal a0Rad,
                     qreal a1Rad,
                     bool moveToStart) {
  const QRectF rect(cx - r, cy - r, r * 2.0, r * 2.0);
  const double diff = static_cast<double>(a1Rad) - static_cast<double>(a0Rad);

  double sweepRad = 0.0;
  if (diff >= kTwoPi - 1e-6) {
    sweepRad = kTwoPi;
  } else {
    sweepRad = std::fmod(diff, kTwoPi);
    if (sweepRad < 0.0)
      sweepRad += kTwoPi;
  }

  if (moveToStart && sweepRad >= kTwoPi - 1e-6) {
    path.addEllipse(rect);
    return;
  }

  const qreal startDeg = static_cast<qreal>(-static_cast<double>(a0Rad) * kRadToDeg);
  const qreal sweepDeg = static_cast<qreal>(-sweepRad * kRadToDeg);

  if (moveToStart)
    path.arcMoveTo(rect, startDeg);
  path.arcTo(rect, startDeg, sweepDeg);
}

enum class PathMode {
  OpenStroke,
  ClosedStroke,
  Fill,
  FillAndStroke,
};

struct GlyphCanvas {
  QPainter& p;
  QPen& pen;
  QBrush& brush;
  qreal level;
  bool flag;

  QPen activePen() const {
    if (p.compositionMode() == QPainter::CompositionMode_DestinationOut) {
      QPen ep = pen;
      ep.setColor(Qt::black);
      return ep;
    }
    return pen;
  }

  QBrush activeBrush() const {
    if (p.compositionMode() == QPainter::CompositionMode_DestinationOut)
      return QBrush(Qt::black);
    return brush;
  }

  void dot(qreal x, qreal y, qreal r) const {
    QPainterPath pp;
    pp.addEllipse(QPointF(x, y), r, r);
    p.fillPath(pp, activeBrush());
  }

  void ring(qreal x, qreal y, qreal r, qreal a0 = 0.0, qreal a1 = kTwoPi) const {
    QPainterPath pp;
    canvasArcToPath(pp, x, y, r, a0, a1, true);
    p.strokePath(pp, activePen());
  }

  void seg(qreal x1, qreal y1, qreal x2, qreal y2) const {
    QPainterPath pp;
    pp.moveTo(x1, y1);
    pp.lineTo(x2, y2);
    p.strokePath(pp, activePen());
  }

  void path(std::initializer_list<qreal> pts, PathMode mode = PathMode::OpenStroke) const {
    if (pts.size() < 2)
      return;
    QPainterPath pp;
    auto it = pts.begin();
    const qreal x0 = *it++;
    const qreal y0 = *it++;
    pp.moveTo(x0, y0);
    while (it != pts.end()) {
      const qreal x = *it++;
      if (it == pts.end())
        break;
      const qreal y = *it++;
      pp.lineTo(x, y);
    }
    if (mode != PathMode::OpenStroke)
      pp.closeSubpath();
    if (mode == PathMode::Fill || mode == PathMode::FillAndStroke)
      p.fillPath(pp, activeBrush());
    if (mode == PathMode::OpenStroke || mode == PathMode::ClosedStroke || mode == PathMode::FillAndStroke)
      p.strokePath(pp, activePen());
  }

  void box(qreal x, qreal y, qreal w, qreal h, qreal r, bool fill = false) const {
    const qreal rad = std::min({r, w * 0.5, h * 0.5});
    QPainterPath pp;
    pp.addRoundedRect(QRectF(x, y, w, h), rad, rad);
    if (fill)
      p.fillPath(pp, activeBrush());
    else
      p.strokePath(pp, activePen());
  }

  void filledArc(qreal x, qreal y, qreal r, qreal a0, qreal a1) const {
    QPainterPath pp;
    canvasArcToPath(pp, x, y, r, a0, a1, true);
    pp.closeSubpath();
    p.fillPath(pp, activeBrush());
  }

  void slash() const {
    p.setOpacity(1.0);
    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    pen.setWidthF(2.6);
    seg(2.5, 2.5, 15.5, 15.5);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    pen.setWidthF(1.35);
    seg(2.5, 2.5, 15.5, 15.5);
  }
};

void drawArch(GlyphCanvas& c) {
  QPainterPath pp;
  pp.moveTo(9.0, 2.2);
  pp.quadTo(8.1, 4.8, 6.8, 7.2);
  pp.lineTo(8.4, 8.2);
  pp.lineTo(6.4, 7.9);
  pp.quadTo(4.8, 11.4, 3.0, 15.5);
  pp.quadTo(5.1, 14.3, 6.9, 14.1);
  pp.quadTo(6.8, 12.6, 7.5, 11.4);
  pp.quadTo(8.2, 10.2, 9.0, 10.2);
  pp.quadTo(9.8, 10.2, 10.5, 11.4);
  pp.quadTo(11.2, 12.6, 11.1, 14.1);
  pp.quadTo(12.9, 14.3, 15.0, 15.5);
  pp.quadTo(12.2, 9.4, 9.0, 2.2);
  pp.closeSubpath();
  c.p.fillPath(pp, c.brush);
}

void drawWifi(GlyphCanvas& c) {
  constexpr qreal wr[] = {8.2, 5.5, 2.8};
  c.pen.setWidthF(1.7);
  for (int wi = 0; wi < 3; ++wi) {
    c.p.setOpacity(c.level >= 3 - wi ? 1.0 : 0.28);
    c.ring(9.0, 13.8, wr[wi], -0.75 * kPi, -0.25 * kPi);
  }
  c.p.setOpacity(c.level > 0.0 ? 1.0 : 0.28);
  c.dot(9.0, 14.0, 1.2);
  if (c.flag)
    c.slash();
}

void drawBluetooth(GlyphCanvas& c) {
  c.pen.setWidthF(1.35);
  c.path({5.1, 5.8, 12.9, 12.1, 9.0, 15.6, 9.0, 2.4, 12.9, 5.9, 5.1, 12.2});
  if (c.flag)
    c.slash();
}

void drawAirplane(GlyphCanvas& c) {
  c.path({
      9.0, 2.2, 10.0, 4.6, 10.0, 6.8, 15.4, 10.6, 15.4, 12.0,
      10.0, 10.2, 10.0, 13.2, 12.3, 14.8, 12.3, 15.8, 9.0, 14.8,
      5.7, 15.8, 5.7, 14.8, 8.0, 13.2, 8.0, 10.2, 2.6, 12.0,
      2.6, 10.6, 8.0, 6.8, 8.0, 4.6
  }, PathMode::Fill);
}

void drawMoon(GlyphCanvas& c) {
  c.dot(8.8, 9.2, 5.2);
  c.p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
  c.dot(11.4, 6.8, 3.9);
}

void drawSun(GlyphCanvas& c) {
  const qreal lvSun = std::clamp<qreal>(c.level, 0.5, 3.0);
  const qreal sr = lvSun <= 1.5 ? 2.4 : 3.2;
  const qreal r1 = sr + (lvSun <= 1.5 ? 1.8 : 2.1);
  const qreal r2 = r1 + (lvSun <= 1.5 ? 0.9 : 1.7);
  c.dot(9.0, 9.0, sr);
  c.pen.setWidthF(lvSun <= 1.5 ? 1.45 : 1.55);
  for (int i = 0; i < 8; ++i) {
    const double a = i * kPi / 4.0;
    c.seg(9.0 + std::cos(a) * r1, 9.0 + std::sin(a) * r1,
          9.0 + std::cos(a) * r2, 9.0 + std::sin(a) * r2);
  }
}

void drawNightshift(GlyphCanvas& c) {
  c.ring(9.0, 11.2, 3.5, kPi, 0.0);
  for (double ra : {-kPi / 2.0, -kPi / 2.0 - 0.65, -kPi / 2.0 + 0.65}) {
    c.seg(9.0 + std::cos(ra) * 5.2, 11.2 + std::sin(ra) * 5.2,
          9.0 + std::cos(ra) * 6.8, 11.2 + std::sin(ra) * 6.8);
  }
  c.seg(2.5, 11.2, 15.5, 11.2);
  c.seg(4.6, 14.0, 13.4, 14.0);
}

void drawCoffee(GlyphCanvas& c) {
  QPainterPath cup;
  cup.moveTo(3.5, 7.6);
  cup.lineTo(11.5, 7.6);
  cup.lineTo(11.5, 12.5);
  cup.quadTo(11.5, 14.5, 9.5, 14.5);
  cup.lineTo(5.5, 14.5);
  cup.quadTo(3.5, 14.5, 3.5, 12.5);
  cup.closeSubpath();
  c.p.strokePath(cup, c.pen);
  c.ring(11.5, 10.2, 2.2, -kPi / 2.0, kPi / 2.0);
  QPainterPath steam;
  steam.moveTo(6.0, 5.4);
  steam.quadTo(5.2, 4.0, 6.2, 2.6);
  steam.moveTo(9.0, 5.4);
  steam.quadTo(8.2, 4.0, 9.2, 2.6);
  c.p.strokePath(steam, c.pen);
}

void drawSpeakerLevel(GlyphCanvas& c, qreal lv) {
  c.pen.setWidthF(1.1);
  c.path({2.4, 7.2, 4.7, 7.2, 8.2, 4.1, 8.2, 13.9, 4.7, 10.8, 2.4, 10.8}, PathMode::FillAndStroke);
  c.pen.setWidthF(1.35);
  if (lv <= 0.0) {
    c.seg(11.0, 6.8, 15.2, 11.2);
    c.seg(15.2, 6.8, 11.0, 11.2);
  } else if (lv >= 2.0) {
    c.ring(8.6, 9.0, 2.7, -0.35 * kPi, 0.35 * kPi);
    if (lv >= 2.5)
      c.ring(8.6, 9.0, 5.0, -0.37 * kPi, 0.37 * kPi);
    if (lv >= 3.0)
      c.ring(8.6, 9.0, 7.2, -0.38 * kPi, 0.38 * kPi);
  }
}

void drawSpeaker(GlyphCanvas& c) { drawSpeakerLevel(c, c.level); }
void drawVolume(GlyphCanvas& c) { drawSpeakerLevel(c, 3.0); }

void drawAirplayAudio(GlyphCanvas& c) {
  c.pen.setWidthF(1.35);
  for (qreal r : {2.9, 5.1, 7.3})
    c.ring(9.0, 9.8, r, 0.78 * kPi, 2.22 * kPi);
  c.pen.setWidthF(1.2);
  c.path({9.0, 10.6, 6.2, 15.0, 11.8, 15.0}, PathMode::FillAndStroke);
}

void drawRecord(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 6.4);
  c.dot(9.0, 9.0, 3.0);
}

void drawStopRec(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 6.4);
  c.box(6.4, 6.4, 5.2, 5.2, 1.0, true);
}

void drawMic(GlyphCanvas& c) {
  c.box(7.1, 2.5, 3.8, 7.0, 1.9);
  c.ring(9.0, 7.6, 4.0, 0.0, kPi);
  c.seg(9.0, 11.6, 9.0, 15.2);
  c.seg(6.2, 15.2, 11.8, 15.2);
  if (c.flag)
    c.slash();
}

void drawKeyboard(GlyphCanvas& c) {
  c.box(2.2, 4.5, 13.6, 9.0, 1.8);
  for (qreal col : {4.6, 7.5, 10.5, 13.4}) {
    c.seg(col - 0.3, 7.2, col + 0.3, 7.2);
    c.seg(col - 0.3, 9.4, col + 0.3, 9.4);
  }
  c.seg(5.8, 11.5, 12.2, 11.5);
}

void drawHeadphones(GlyphCanvas& c) {
  QPainterPath band;
  band.moveTo(3.2, 11.2);
  band.lineTo(3.2, 9.2);
  canvasArcToPath(band, 9.0, 9.2, 5.8, kPi, 0.0, false);
  band.lineTo(14.8, 11.2);
  c.p.strokePath(band, c.pen);
  c.box(2.5, 9.8, 2.4, 4.8, 1.1, true);
  c.box(13.1, 9.8, 2.4, 4.8, 1.1, true);
}

void drawMonitor(GlyphCanvas& c) {
  c.box(2.4, 3.4, 13.2, 8.8, 1.4);
  c.seg(9.0, 12.2, 9.0, 14.8);
  c.seg(5.8, 14.8, 12.2, 14.8);
}

void drawCamera(GlyphCanvas& c) {
  c.box(2.5, 5.2, 13.0, 9.4, 1.8);
  c.path({5.8, 5.2, 6.8, 3.4, 11.2, 3.4, 12.2, 5.2});
  c.ring(9.0, 9.9, 2.5);
}

void drawGamepad(GlyphCanvas& c) {
  QPainterPath pp;
  pp.moveTo(5.6, 5.6);
  pp.lineTo(12.4, 5.6);
  pp.quadTo(14.6, 5.6, 15.2, 9.0);
  pp.quadTo(15.6, 12.8, 13.8, 13.2);
  pp.quadTo(12.4, 13.4, 11.4, 11.2);
  pp.lineTo(6.6, 11.2);
  pp.quadTo(5.6, 13.4, 4.2, 13.2);
  pp.quadTo(2.4, 12.8, 2.8, 9.0);
  pp.quadTo(3.4, 5.6, 5.6, 5.6);
  pp.closeSubpath();
  c.p.strokePath(pp, c.pen);
  c.seg(4.6, 8.6, 7.0, 8.6);
  c.seg(5.8, 7.4, 5.8, 9.8);
  c.dot(11.4, 9.3, 0.75);
  c.dot(13.0, 7.9, 0.75);
}

void drawEthernet(GlyphCanvas& c) {
  c.path({5.6, 5.4, 2.5, 9.0, 5.6, 12.6});
  c.path({12.4, 5.4, 15.5, 9.0, 12.4, 12.6});
  for (qreal x : {6.6, 9.0, 11.4})
    c.dot(x, 9.0, 0.85);
}

void drawMouse(GlyphCanvas& c) {
  c.box(5.0, 2.6, 8.0, 12.8, 4.0);
  c.box(8.2, 4.8, 1.6, 3.0, 0.8, true);
}

void drawPhone(GlyphCanvas& c) {
  c.box(4.8, 2.2, 8.4, 13.6, 1.6);
  c.seg(7.6, 4.2, 10.4, 4.2);
  c.dot(9.0, 13.5, 0.8);
}

void drawPlay(GlyphCanvas& c) {
  c.pen.setWidthF(1.6);
  c.path({5.2, 4.0, 14.0, 9.0, 5.2, 14.0}, PathMode::FillAndStroke);
}

void drawPause(GlyphCanvas& c) {
  c.box(4.8, 4.0, 2.8, 10.0, 1.0, true);
  c.box(10.4, 4.0, 2.8, 10.0, 1.0, true);
}

void drawNext(GlyphCanvas& c) {
  c.pen.setWidthF(1.4);
  c.path({2.0, 4.6, 8.2, 9.0, 2.0, 13.4}, PathMode::FillAndStroke);
  c.path({9.8, 4.6, 16.0, 9.0, 9.8, 13.4}, PathMode::FillAndStroke);
}

void drawPrev(GlyphCanvas& c) {
  c.pen.setWidthF(1.4);
  c.path({16.0, 4.6, 9.8, 9.0, 16.0, 13.4}, PathMode::FillAndStroke);
  c.path({8.2, 4.6, 2.0, 9.0, 8.2, 13.4}, PathMode::FillAndStroke);
}

void drawNote(GlyphCanvas& c) {
  c.dot(5.4, 13.2, 1.9);
  c.dot(12.6, 11.8, 1.9);
  c.seg(7.0, 13.2, 7.0, 4.6);
  c.seg(14.2, 11.8, 14.2, 3.2);
  c.pen.setWidthF(2.2);
  c.seg(7.0, 4.6, 14.2, 3.2);
}

void drawSearch(GlyphCanvas& c) {
  c.pen.setWidthF(1.45);
  c.ring(7.6, 7.6, 4.9);
  c.seg(11.2, 11.2, 15.5, 15.5);
}

void drawControlCenter(GlyphCanvas& c) {
  c.pen.setWidthF(1.25);
  c.box(2.0, 2.7, 14.0, 5.4, 2.7);
  c.dot(4.8, 5.4, 1.75);
  c.box(2.0, 9.9, 14.0, 5.4, 2.7, true);
  c.p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
  c.dot(13.2, 12.6, 1.85);
}

void drawBolt(GlyphCanvas& c) {
  c.path({10.2, 2.2, 4.4, 9.8, 8.8, 9.8, 7.8, 15.8, 13.6, 8.2, 9.2, 8.2}, PathMode::Fill);
}

void drawAppStore(GlyphCanvas& c) {
  c.seg(9.7, 3.2, 3.8, 13.8);
  c.seg(3.0, 11.4, 15.0, 11.4);
  c.p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
  c.pen.setWidthF(3.2);
  c.seg(8.3, 3.2, 14.2, 13.8);
  c.p.setCompositionMode(QPainter::CompositionMode_SourceOver);
  c.pen.setWidthF(1.5);
  c.seg(8.3, 3.2, 14.2, 13.8);
}

void drawFolder(GlyphCanvas& c) {
  QPainterPath pp;
  pp.moveTo(3.6, 4.2);
  pp.lineTo(7.2, 4.2);
  pp.lineTo(8.6, 5.8);
  pp.lineTo(14.4, 5.8);
  pp.quadTo(15.5, 5.8, 15.5, 6.9);
  pp.lineTo(15.5, 13.0);
  pp.quadTo(15.5, 14.1, 14.4, 14.1);
  pp.lineTo(3.6, 14.1);
  pp.quadTo(2.5, 14.1, 2.5, 13.0);
  pp.lineTo(2.5, 5.3);
  pp.quadTo(2.5, 4.2, 3.6, 4.2);
  pp.closeSubpath();
  c.p.strokePath(pp, c.pen);
}

void drawLayers(GlyphCanvas& c) {
  c.path({9.0, 3.0, 15.0, 6.2, 9.0, 9.4, 3.0, 6.2}, PathMode::ClosedStroke);
  c.path({3.0, 9.2, 9.0, 12.4, 15.0, 9.2});
  c.path({3.0, 12.2, 9.0, 15.4, 15.0, 12.2});
}

void drawClipboard(GlyphCanvas& c) {
  c.box(4.2, 4.0, 9.6, 11.5, 1.4);
  c.p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
  c.box(6.2, 2.4, 5.6, 2.8, 1.0, true);
  c.p.setCompositionMode(QPainter::CompositionMode_SourceOver);
  c.box(6.6, 2.6, 4.8, 2.4, 0.8);
}

void drawSmile(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 6.2);
  c.dot(6.8, 7.5, 0.85);
  c.dot(11.2, 7.5, 0.85);
  c.ring(9.0, 9.2, 3.2, 0.18 * kPi, 0.82 * kPi);
}

void drawDoc(GlyphCanvas& c) {
  c.path({4.0, 2.5, 10.5, 2.5, 14.0, 6.0, 14.0, 15.5, 4.0, 15.5}, PathMode::ClosedStroke);
  c.path({10.5, 2.5, 10.5, 6.0, 14.0, 6.0});
  c.seg(6.4, 9.5, 11.6, 9.5);
  c.seg(6.4, 12.2, 10.2, 12.2);
}

void drawLink(GlyphCanvas& c) {
  c.p.translate(9.0, 9.0);
  c.p.rotate(-45.0);
  c.ring(-3.6, 0.0, 2.2, kPi / 2.0, 1.5 * kPi);
  c.seg(-3.6, -2.2, -0.8, -2.2);
  c.seg(-3.6, 2.2, -0.8, 2.2);
  c.ring(3.6, 0.0, 2.2, -kPi / 2.0, kPi / 2.0);
  c.seg(3.6, 2.2, 0.8, 2.2);
  c.seg(3.6, -2.2, 0.8, -2.2);
  c.seg(-2.2, 0.0, 2.2, 0.0);
}

void drawPhoto(GlyphCanvas& c) {
  c.box(2.8, 3.5, 12.4, 11.0, 1.6);
  c.path({3.2, 13.0, 7.2, 8.8, 10.0, 11.6, 12.2, 9.4, 14.8, 13.0});
  c.dot(6.2, 6.6, 1.0);
}

void drawReturn(GlyphCanvas& c) {
  c.path({14.2, 4.5, 14.2, 10.5, 4.5, 10.5});
  c.path({7.2, 7.8, 4.2, 10.5, 7.2, 13.2});
}

void drawDots(GlyphCanvas& c) {
  for (qreal x : {4.2, 9.0, 13.8})
    c.dot(x, 9.0, 1.3);
}

void drawLock(GlyphCanvas& c) {
  c.box(4.2, 8.2, 9.6, 7.2, 1.4);
  QPainterPath shackle;
  shackle.moveTo(6.0, 8.2);
  shackle.lineTo(6.0, 5.8);
  canvasArcToPath(shackle, 9.0, 5.8, 3.0, kPi, 0.0, false);
  shackle.lineTo(12.0, 8.2);
  c.p.strokePath(shackle, c.pen);
  c.dot(9.0, 11.8, 1.0);
}

void drawShield(GlyphCanvas& c) {
  QPainterPath pp;
  pp.moveTo(9.0, 1.6);
  pp.cubicTo(11.0, 3.0, 13.4, 3.6, 15.4, 3.8);
  pp.lineTo(15.4, 8.4);
  pp.cubicTo(15.4, 12.4, 12.8, 15.0, 9.0, 16.6);
  pp.cubicTo(5.2, 15.0, 2.6, 12.4, 2.6, 8.4);
  pp.lineTo(2.6, 3.8);
  pp.cubicTo(4.6, 3.6, 7.0, 3.0, 9.0, 1.6);
  pp.closeSubpath();
  c.p.fillPath(pp, c.brush);
}

void drawPower(GlyphCanvas& c) {
  c.ring(9.0, 9.5, 5.5, -0.32 * kPi, 1.32 * kPi);
  c.seg(9.0, 2.5, 9.0, 8.5);
}

void drawRestart(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 5.4, -0.25 * kPi, 1.45 * kPi);
  c.path({12.8, 3.6, 13.4, 6.2, 10.8, 5.8});
}

void drawLogout(GlyphCanvas& c) {
  c.path({9.5, 3.2, 4.2, 3.2, 4.2, 14.8, 9.5, 14.8});
  c.seg(8.0, 9.0, 14.8, 9.0);
  c.path({12.2, 6.2, 15.0, 9.0, 12.2, 11.8});
}

void drawContrast(GlyphCanvas& c) {
  c.pen.setWidthF(1.75);
  c.ring(9.0, 9.0, 6.2);
  c.filledArc(9.0, 9.0, 4.3, kPi / 2.0, 1.5 * kPi);
}

void drawCheck(GlyphCanvas& c) {
  c.path({3.8, 9.4, 7.4, 13.0, 14.2, 5.2});
}

void drawChevL(GlyphCanvas& c) {
  c.path({11.2, 4.2, 6.2, 9.0, 11.2, 13.8});
}

void drawChevR(GlyphCanvas& c) {
  c.path({6.8, 4.2, 11.8, 9.0, 6.8, 13.8});
}

void drawBell(GlyphCanvas& c) {
  c.seg(9.0, 2.2, 9.0, 2.8);
  QPainterPath body;
  body.moveTo(5.4, 6.4);
  canvasArcToPath(body, 9.0, 6.4, 3.6, kPi, 0.0, false);
  body.quadTo(12.6, 10.4, 14.6, 12.6);
  body.lineTo(3.4, 12.6);
  body.quadTo(5.4, 10.4, 5.4, 6.4);
  body.closeSubpath();
  c.p.strokePath(body, c.pen);
  c.ring(9.0, 13.2, 1.6, 0.0, kPi);
}

void drawClose(GlyphCanvas& c) {
  c.seg(4.5, 4.5, 13.5, 13.5);
  c.seg(13.5, 4.5, 4.5, 13.5);
}

void drawGear(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 2.3);
  c.ring(9.0, 9.0, 4.5);
  for (int gi = 0; gi < 8; ++gi) {
    const double ga = gi * kPi / 4.0;
    c.seg(9.0 + std::cos(ga) * 4.7,
          9.0 + std::sin(ga) * 4.7,
          9.0 + std::cos(ga) * 6.4,
          9.0 + std::sin(ga) * 6.4);
  }
}

void drawMenuAbout(GlyphCanvas& c) {
  QPainterPath pp;
  pp.moveTo(6.4, 6.8);
  canvasArcToPath(pp, 9.0, 5.2, 2.6, kPi, 0.0, false);
  pp.quadTo(13.2, 9.6, 13.0, 13.2);
  pp.quadTo(9.0, 15.2, 5.0, 13.2);
  pp.quadTo(4.8, 9.6, 6.4, 6.8);
  pp.closeSubpath();
  c.p.strokePath(pp, c.pen);
  c.ring(9.0, 11.4, 2.2, kPi, 0.0);
  c.dot(9.0, 5.6, 0.85);
}

void drawMenuSettings(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 6.2);
  c.ring(9.0, 9.0, 3.2);
  c.filledArc(9.0, 9.0, 3.2, -kPi / 2.0, kPi / 2.0);
}

void drawMenuSleep(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 6.2);
  c.filledArc(9.0, 9.0, 6.2, 0.0, kPi);
}

void drawMenuRestart(GlyphCanvas& c) {
  c.path({13.2, 4.0, 4.4, 9.0, 13.2, 14.0}, PathMode::FillAndStroke);
}

void drawMenuPower(GlyphCanvas& c) {
  c.ring(9.0, 9.5, 5.2, -0.32 * kPi, 1.32 * kPi);
  c.seg(9.0, 2.6, 9.0, 8.4);
}

void drawMenuLock(GlyphCanvas& c) {
  c.box(4.4, 8.2, 9.2, 7.0, 1.4);
  QPainterPath shackle;
  shackle.moveTo(6.2, 8.2);
  shackle.lineTo(6.2, 5.8);
  canvasArcToPath(shackle, 9.0, 5.8, 2.8, kPi, 0.0, false);
  shackle.lineTo(11.8, 8.2);
  c.p.strokePath(shackle, c.pen);
  c.dot(9.0, 11.7, 1.0);
}

void drawMenuLogout(GlyphCanvas& c) {
  c.ring(9.0, 9.0, 6.2);
  c.ring(9.0, 7.0, 1.9);
  c.ring(9.0, 14.2, 3.8, -0.82 * kPi, -0.18 * kPi);
}

using GlyphDrawFn = void (*)(GlyphCanvas&);

struct GlyphEntry {
  std::string_view name;
  GlyphDrawFn draw;
};

constexpr std::array<GlyphEntry, 59> kGlyphTable = {{
    {"arch",         drawArch},
    {"wifi",         drawWifi},
    {"bluetooth",    drawBluetooth},
    {"airplane",     drawAirplane},
    {"moon",         drawMoon},
    {"sun",          drawSun},
    {"nightshift",   drawNightshift},
    {"coffee",       drawCoffee},
    {"speaker",      drawSpeaker},
    {"airplayaudio", drawAirplayAudio},
    {"record",       drawRecord},
    {"stoprec",      drawStopRec},
    {"mic",          drawMic},
    {"keyboard",     drawKeyboard},
    {"headphones",   drawHeadphones},
    {"monitor",      drawMonitor},
    {"camera",       drawCamera},
    {"gamepad",      drawGamepad},
    {"ethernet",     drawEthernet},
    {"mouse",        drawMouse},
    {"phone",        drawPhone},
    {"play",         drawPlay},
    {"pause",        drawPause},
    {"next",         drawNext},
    {"prev",         drawPrev},
    {"note",         drawNote},
    {"search",       drawSearch},
    {"cc",           drawControlCenter},
    {"volume",       drawVolume},
    {"bolt",         drawBolt},
    {"appstore",     drawAppStore},
    {"folder",       drawFolder},
    {"layers",       drawLayers},
    {"clipboard",    drawClipboard},
    {"smile",        drawSmile},
    {"doc",          drawDoc},
    {"link",         drawLink},
    {"photo",        drawPhoto},
    {"return",       drawReturn},
    {"dots",         drawDots},
    {"lock",         drawLock},
    {"shield",       drawShield},
    {"power",        drawPower},
    {"restart",      drawRestart},
    {"logout",       drawLogout},
    {"contrast",     drawContrast},
    {"check",        drawCheck},
    {"chevL",        drawChevL},
    {"chevR",        drawChevR},
    {"bell",         drawBell},
    {"close",        drawClose},
    {"gear",         drawGear},
    {"m_about",      drawMenuAbout},
    {"m_settings",   drawMenuSettings},
    {"m_sleep",      drawMenuSleep},
    {"m_restart",    drawMenuRestart},
    {"m_power",      drawMenuPower},
    {"m_lock",       drawMenuLock},
    {"m_logout",     drawMenuLogout},
}};

bool equalsAscii(const QString& q, std::string_view ascii) noexcept {
  if (static_cast<std::size_t>(q.size()) != ascii.size())
    return false;
  for (std::size_t i = 0; i < ascii.size(); ++i) {
    if (q[static_cast<qsizetype>(i)].unicode() != static_cast<unsigned char>(ascii[i]))
      return false;
  }
  return true;
}

const GlyphEntry* findGlyph(const QString& kind) noexcept {
  if (kind.isEmpty())
    return nullptr;
  for (const GlyphEntry& entry : kGlyphTable) {
    if (equalsAscii(kind, entry.name))
      return &entry;
  }
  return nullptr;
}

} // namespace

const QStringList& SystemGlyph::allKinds() {
  static const QStringList list = []() {
    QStringList out;
    out.reserve(static_cast<qsizetype>(kGlyphTable.size()));
    for (const GlyphEntry& entry : kGlyphTable) {
      out.append(QString::fromLatin1(entry.name.data(), static_cast<qsizetype>(entry.name.size())));
    }
    return out;
  }();
  return list;
}

bool SystemGlyph::isKnownKind(const QString& kind) {
  return findGlyph(kind) != nullptr;
}

SystemGlyph::SystemGlyph(QQuickItem* parent)
    : QQuickItem(parent) {
  QQuickItem::setFlag(ItemHasContents, true);
  setImplicitWidth(18);
  setImplicitHeight(18);

  connect(this, &QQuickItem::widthChanged, this, &QQuickItem::update);
  connect(this, &QQuickItem::heightChanged, this, &QQuickItem::update);
}

void SystemGlyph::setKind(const QString& kind) {
  if (m_kind == kind)
    return;
  m_kind = kind;
  m_knownKind = isKnownKind(m_kind);
  emit kindChanged();
  update();
}

void SystemGlyph::setColor(const QColor& color) {
  if (m_color == color)
    return;
  m_color = color;
  emit colorChanged();
  update();
}

void SystemGlyph::setLevel(qreal level) {
  if (qFuzzyCompare(m_level + 1.0, level + 1.0))
    return;
  m_level = level;
  emit levelChanged();
  update();
}

void SystemGlyph::setFlag(bool flag) {
  if (m_flag == flag)
    return;
  m_flag = flag;
  emit flagChanged();
  update();
}

void SystemGlyph::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged
      || change == ItemSceneChange
      || change == ItemVisibleHasChanged) {
    update();
  }
}

QSGNode* SystemGlyph::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* /*updatePaintNodeData*/) {
  QQuickWindow* win = window();
  if (!isVisible() || m_kind.isEmpty() || !m_knownKind || width() <= 0.0 || height() <= 0.0 || !win) {
    delete oldNode;
    return nullptr;
  }

  const qreal dpr = win->effectiveDevicePixelRatio();
  const int pixW = std::max(1, qRound(width() * dpr));
  const int pixH = std::max(1, qRound(height() * dpr));

  GlyphCacheKey key;
  key.kind = m_kind;
  key.pixW = pixW;
  key.pixH = pixH;
  key.rgba = m_color.rgba();
  key.levelQ = quantizeLevel(m_level);
  key.flag = m_flag;

  auto* node = static_cast<GlyphTextureNode*>(oldNode);
  if (!node) {
    node = new GlyphTextureNode();
    node->setOwnsTexture(true);
    node->setFiltering(QSGTexture::Linear);
  }

  if (!node->texture() || node->textureWindow != win || node->cacheKey != key) {
    auto& cache = glyphCache();
    QImage img;
    {
      QMutexLocker lock(&cache.mutex);
      if (const QImage* hit = cache.images.object(key))
        img = *hit;
    }
    if (img.isNull()) {
      img = renderGlyph(m_kind, pixW, pixH, m_color, m_level, m_flag);
      QMutexLocker lock(&cache.mutex);
      cache.images.insert(key, new QImage(img), 1);
    }

    QSGTexture* tex = win->createTextureFromImage(img, QQuickWindow::TextureCanUseAtlas);
    if (!tex) {
      delete node;
      return nullptr;
    }
    node->setTexture(tex);
    node->cacheKey = key;
    node->textureWindow = win;
  }

  const QRectF targetRect(0.0, 0.0, width(), height());
  if (node->rect() != targetRect)
    node->setRect(targetRect);

  return node;
}

QImage SystemGlyph::renderGlyph(const QString& kind,
                                int pixW,
                                int pixH,
                                const QColor& color,
                                qreal level,
                                bool flag) {
  if (pixW <= 0 || pixH <= 0)
    return {};

  QImage img(pixW, pixH, QImage::Format_ARGB32_Premultiplied);
  img.fill(Qt::transparent);

  const GlyphEntry* entry = findGlyph(kind);
  if (!entry)
    return img;

  const qreal s = std::min(pixW, pixH) / 18.0;

  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);
  const qreal ox = (pixW - 18.0 * s) * 0.5;
  const qreal oy = (pixH - 18.0 * s) * 0.5;
  p.translate(ox, oy);
  p.scale(s, s);

  QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  QBrush brush(color);
  GlyphCanvas canvas{p, pen, brush, level, flag};
  entry->draw(canvas);
  return img;
}

} // namespace lerp::kit
