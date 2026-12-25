#include "MotionAndShadow.hpp"
#include "ContinuousRect.hpp"

#include <QImage>
#include <QPointer>
#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGTexture>
#include <QSGTextureMaterial>
#include <QVariantAnimation>

#include <private/qquickrectangle_p.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace lerp::kit::detail {

namespace {

struct ShadowLayerSpec {
  double dy;
  double sigma;
  double alpha;
};

struct ShadowPreset {
  qreal margin;
  ShadowLayerSpec layers[3];
  int count;
};

ShadowPreset presetFor(ShadowLevel level, bool dark) {
  // Multi-layered contact + ambient shadow specs tuned for Dark & Light palettes.
  switch (level) {
  case ShadowLevel::Popover:
    return ShadowPreset{
        28.0,
        {
            {0.0, 1.0, dark ? 0.28 : 0.07},
            {2.0, 4.2, dark ? 0.40 : 0.12},
            {9.0, 11.5, dark ? 0.50 : 0.16},
        },
        3,
    };
  case ShadowLevel::Dialog:
    return ShadowPreset{
        40.0,
        {
            {0.0, 1.2, dark ? 0.32 : 0.08},
            {3.0, 5.5, dark ? 0.44 : 0.14},
            {14.0, 16.5, dark ? 0.58 : 0.22},
        },
        3,
    };
  case ShadowLevel::Toast:
    return ShadowPreset{
        24.0,
        {
            {0.0, 1.0, dark ? 0.24 : 0.06},
            {2.0, 3.8, dark ? 0.36 : 0.11},
            {7.0, 9.5, dark ? 0.46 : 0.15},
        },
        3,
    };
  }
  return presetFor(ShadowLevel::Popover, dark);
}

// Exact analytical 2D Gaussian blur of a rounded rectangle (Evan Wallace algorithm).
double roundedBoxShadowSample(double px, double py, double hx, double hy, double r, double sigma) {
  if (sigma <= 0.01) return 0.0;
  const double invSqrt2Sigma = 1.0 / (sigma * 1.4142135623730951);
  const double invSigma = 1.0 / sigma;
  const double normY = 0.3989422804014327 * invSigma; // 1 / (sigma * sqrt(2*pi))

  const double low = std::max(py - 3.0 * sigma, -hy);
  const double high = std::min(py + 3.0 * sigma, hy);
  if (high <= low) return 0.0;

  constexpr int kSteps = 13;
  const double step = (high - low) / static_cast<double>(kSteps);
  const double innerY = std::max(0.0, hy - r);
  const double innerX = std::max(0.0, hx - r);

  double sum = 0.0;
  for (int i = 0; i < kSteps; ++i) {
    const double y = low + (static_cast<double>(i) + 0.5) * step;
    const double dy = std::max(0.0, std::abs(y) - innerY);
    double corner = r;
    if (r > 1e-4 && dy > 0.0) {
      // Superellipse squircle profile (n=3.5) matching ContinuousRect's smoother corner shoulder.
      const double u = std::clamp(dy / r, 0.0, 1.0);
      corner = r * std::pow(std::max(0.0, 1.0 - std::pow(u, 3.5)), 1.0 / 3.5);
    }
    const double halfW = innerX + corner;

    const double xInt = 0.5 * (std::erf((px + halfW) * invSqrt2Sigma) - std::erf((px - halfW) * invSqrt2Sigma));
    const double t = (y - py) * invSigma;
    const double yWeight = std::exp(-0.5 * t * t) * normY;
    sum += xInt * yWeight * step;
  }
  return std::clamp(sum, 0.0, 1.0);
}

struct CachedPatch {
  QImage image;
  int borderPx = 0;
};

CachedPatch getOrBuildShadowPatch(ShadowLevel level, qreal radius, bool dark) {
  const int rInt = std::clamp(static_cast<int>(std::lround(radius)), 0, 32);
  const std::uint64_t key =
      (static_cast<std::uint64_t>(static_cast<int>(level)) << 16) |
      (static_cast<std::uint64_t>(rInt) << 1) |
      static_cast<std::uint64_t>(dark ? 1 : 0);

  static std::mutex s_mu;
  static std::unordered_map<std::uint64_t, CachedPatch> s_cache;
  {
    std::lock_guard<std::mutex> lk(s_mu);
    if (auto it = s_cache.find(key); it != s_cache.end()) {
      return it->second;
    }
  }

  const ShadowPreset p = presetFor(level, dark);
  const int marginPx = static_cast<int>(std::ceil(p.margin));
  // Ensure the 9-slice border safely encloses both blur margin and full corner curve.
  const int borderPx = marginPx + rInt + 2;
  constexpr int kCenterPx = 6;
  const int side = borderPx * 2 + kCenterPx;

  const double cx = static_cast<double>(side) * 0.5;
  const double cy = static_cast<double>(side) * 0.5;
  const double hx = cx - static_cast<double>(marginPx);
  const double hy = cy - static_cast<double>(marginPx);
  const double clampedR = std::min<double>(static_cast<double>(rInt), std::min(hx, hy));

  QImage img(side, side, QImage::Format_ARGB32_Premultiplied);
  img.fill(Qt::transparent);

  for (int iy = 0; iy < side; ++iy) {
    auto* scan = reinterpret_cast<QRgb*>(img.scanLine(iy));
    const double py = (static_cast<double>(iy) + 0.5) - cy;
    for (int ix = 0; ix < side; ++ix) {
      const double px = (static_cast<double>(ix) + 0.5) - cx;
      double trans = 1.0;
      for (int li = 0; li < p.count; ++li) {
        const auto& L = p.layers[li];
        const double cov = roundedBoxShadowSample(px, py - L.dy, hx, hy, clampedR, L.sigma);
        const double a = std::clamp(cov * L.alpha, 0.0, 1.0);
        trans *= (1.0 - a);
      }
      const int alphaByte = std::clamp(static_cast<int>(std::lround((1.0 - trans) * 255.0)), 0, 255);
      // Premultiplied black: RGB = 0, A = alphaByte.
      scan[ix] = qRgba(0, 0, 0, alphaByte);
    }
  }

  CachedPatch out{std::move(img), borderPx};
  {
    std::lock_guard<std::mutex> lk(s_mu);
    if (s_cache.size() > 64) s_cache.clear();
    s_cache.emplace(key, out);
  }
  return out;
}

class ShadowSGNode final : public QSGGeometryNode {
public:
  ShadowSGNode() {
    auto* geom = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 54);
    geom->setDrawingMode(QSGGeometry::DrawTriangles);
    setGeometry(geom);
    setFlag(QSGNode::OwnsGeometry, true);

    m_mat.setFiltering(QSGTexture::Linear);
    m_mat.setMipmapFiltering(QSGTexture::None);
    m_mat.setHorizontalWrapMode(QSGTexture::ClampToEdge);
    m_mat.setVerticalWrapMode(QSGTexture::ClampToEdge);
    setMaterial(&m_mat);
    setFlag(QSGNode::OwnsMaterial, false);
  }

  void setTexture(std::unique_ptr<QSGTexture> tex) {
    m_tex = std::move(tex);
    m_mat.setTexture(m_tex.get());
    markDirty(QSGNode::DirtyMaterial);
  }

  void updateNineSlice(qreal w, qreal h, int patchSide, int borderPx) {
    if (w <= 0.0 || h <= 0.0 || patchSide <= 0) return;
    const qreal bx = std::min<qreal>(static_cast<qreal>(borderPx), w * 0.5);
    const qreal by = std::min<qreal>(static_cast<qreal>(borderPx), h * 0.5);

    const float xs[4] = {0.0f, static_cast<float>(bx), static_cast<float>(w - bx), static_cast<float>(w)};
    const float ys[4] = {0.0f, static_cast<float>(by), static_cast<float>(h - by), static_cast<float>(h)};

    const float uB = std::clamp(static_cast<float>(bx) / static_cast<float>(patchSide), 0.0f, 0.5f);
    const float vB = std::clamp(static_cast<float>(by) / static_cast<float>(patchSide), 0.0f, 0.5f);
    const QRectF sub = m_tex ? m_tex->normalizedTextureSubRect() : QRectF(0.0, 0.0, 1.0, 1.0);
    const float uMin = static_cast<float>(sub.left());
    const float uSpan = static_cast<float>(sub.width());
    const float vMin = static_cast<float>(sub.top());
    const float vSpan = static_cast<float>(sub.height());
    const float us[4] = {uMin, uMin + uB * uSpan, uMin + (1.0f - uB) * uSpan, uMin + uSpan};
    const float vs[4] = {vMin, vMin + vB * vSpan, vMin + (1.0f - vB) * vSpan, vMin + vSpan};

    auto* v = geometry()->vertexDataAsTexturedPoint2D();
    int idx = 0;
    for (int row = 0; row < 3; ++row) {
      for (int col = 0; col < 3; ++col) {
        const float x0 = xs[col], x1 = xs[col + 1];
        const float y0 = ys[row], y1 = ys[row + 1];
        const float u0 = us[col], u1 = us[col + 1];
        const float v0 = vs[row], v1 = vs[row + 1];

        v[idx++].set(x0, y0, u0, v0);
        v[idx++].set(x1, y0, u1, v0);
        v[idx++].set(x1, y1, u1, v1);

        v[idx++].set(x0, y0, u0, v0);
        v[idx++].set(x1, y1, u1, v1);
        v[idx++].set(x0, y1, u0, v1);
      }
    }
    markDirty(QSGNode::DirtyGeometry);
  }

  int patchSide = 0;
  int borderPx = 0;

private:
  std::unique_ptr<QSGTexture> m_tex;
  QSGTextureMaterial m_mat;
};

struct AnimKey {
  const QObject* owner = nullptr;
  std::string tag;

  bool operator==(const AnimKey& o) const noexcept { return owner == o.owner && tag == o.tag; }
};

struct AnimKeyHash {
  std::size_t operator()(const AnimKey& k) const noexcept {
    const std::size_t h1 = std::hash<const QObject*>{}(k.owner);
    const std::size_t h2 = std::hash<std::string>{}(k.tag);
    return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
  }
};

std::unordered_map<AnimKey, QPointer<QVariantAnimation>, AnimKeyHash>& animRegistry() {
  static std::unordered_map<AnimKey, QPointer<QVariantAnimation>, AnimKeyHash> s_map;
  return s_map;
}

} // namespace

DropShadowItem::DropShadowItem(ShadowLevel level, qreal radius, QQuickItem* parent)
    : QQuickItem(parent), m_level(level), m_radius(radius) {
  setFlag(ItemHasContents, true);
  setAcceptedMouseButtons(Qt::NoButton);
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    m_texDirty = true;
    update();
  });
}

void DropShadowItem::setCornerRadius(qreal radius) {
  if (qFuzzyCompare(m_radius, radius)) return;
  m_radius = radius;
  m_texDirty = true;
  update();
}

void DropShadowItem::setLevel(ShadowLevel level) {
  if (m_level == level) return;
  m_level = level;
  m_texDirty = true;
  update();
}

qreal DropShadowItem::spreadMargin() const noexcept {
  return presetFor(m_level, Theme::instance().isDark()).margin;
}

void DropShadowItem::syncToTarget(const QQuickItem* target, QQuickItem::TransformOrigin targetOrigin) {
  if (!target) return;
  const qreal m = spreadMargin();
  const qreal tw = target->width();
  const qreal th = target->height();
  setPosition(QPointF(target->x() - m, target->y() - m));
  setSize(QSizeF(tw + 2.0 * m, th + 2.0 * m));

  // Lock the shadow's scale pivot to the exact same window-space point as target's pivot.
  QPointF pivotInTarget(tw * 0.5, th * 0.5);
  switch (targetOrigin) {
  case QQuickItem::TopLeft:     pivotInTarget = QPointF(0.0, 0.0); break;
  case QQuickItem::Top:         pivotInTarget = QPointF(tw * 0.5, 0.0); break;
  case QQuickItem::TopRight:    pivotInTarget = QPointF(tw, 0.0); break;
  case QQuickItem::Left:        pivotInTarget = QPointF(0.0, th * 0.5); break;
  case QQuickItem::Center:      pivotInTarget = QPointF(tw * 0.5, th * 0.5); break;
  case QQuickItem::Right:       pivotInTarget = QPointF(tw, th * 0.5); break;
  case QQuickItem::BottomLeft:  pivotInTarget = QPointF(0.0, th); break;
  case QQuickItem::Bottom:      pivotInTarget = QPointF(tw * 0.5, th); break;
  case QQuickItem::BottomRight: pivotInTarget = QPointF(tw, th); break;
  }
  setTransformOriginPoint(QPointF(pivotInTarget.x() + m, pivotInTarget.y() + m));
  setScale(target->scale());
  setOpacity(target->opacity());
  setVisible(target->isVisible());
}

QSGNode* DropShadowItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  if (width() <= 0.0 || height() <= 0.0 || !window()) {
    delete oldNode;
    return nullptr;
  }
  auto* node = static_cast<ShadowSGNode*>(oldNode);
  if (!node) {
    node = new ShadowSGNode();
    m_texDirty = true;
  }
  if (m_texDirty) {
    m_texDirty = false;
    const CachedPatch patch = getOrBuildShadowPatch(m_level, m_radius, Theme::instance().isDark());
    std::unique_ptr<QSGTexture> tex(window()->createTextureFromImage(
        patch.image,
        QQuickWindow::CreateTextureOptions(QQuickWindow::TextureHasAlphaChannel | QQuickWindow::TextureCanUseAtlas)));
    if (!tex) {
      delete node;
      return nullptr;
    }
    node->patchSide = patch.image.width();
    node->borderPx = patch.borderPx;
    node->setTexture(std::move(tex));
  }
  node->updateNineSlice(width(), height(), node->patchSide, node->borderPx);
  return node;
}

void DropShadowItem::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (newGeo.size() != oldGeo.size()) update();
}

void stopTaggedAnim(QObject* owner, const char* tag) {
  if (!owner || !tag) return;
  auto& reg = animRegistry();
  const AnimKey key{owner, std::string(tag)};
  auto it = reg.find(key);
  if (it != reg.end()) {
    if (QVariantAnimation* anim = it->second) {
      anim->stop();
      anim->deleteLater();
    }
    reg.erase(it);
  }
}

void animateScalar(QObject* owner, const char* tag, qreal from, qreal to, int durationMs,
                   QEasingCurve::Type easing, std::function<void(qreal)> onStep,
                   std::function<void()> onDone) {
  if (!owner) {
    if (onStep) onStep(to);
    if (onDone) onDone();
    return;
  }
  stopTaggedAnim(owner, tag);
  if (Theme::instance().reduceMotion() || durationMs <= 0 || std::abs(from - to) < 1e-6) {
    if (onStep) onStep(to);
    if (onDone) onDone();
    return;
  }

  auto* anim = new QVariantAnimation(owner);
  anim->setStartValue(from);
  anim->setEndValue(to);
  anim->setDuration(durationMs);
  anim->setEasingCurve(QEasingCurve(easing));

  const AnimKey key{owner, std::string(tag ? tag : "")};
  animRegistry()[key] = anim;

  QPointer<QObject> safeOwner(owner);
  QObject::connect(anim, &QVariantAnimation::valueChanged, owner,
                   [onStep](const QVariant& val) {
                     if (onStep) onStep(val.toReal());
                   });
  QObject::connect(anim, &QVariantAnimation::finished, owner,
                   [key, anim, safeOwner, onStep, onDone, to]() {
                     auto& reg = animRegistry();
                     if (auto it = reg.find(key); it != reg.end() && it->second == anim) {
                       reg.erase(it);
                     }
                     anim->deleteLater();
                     if (safeOwner) {
                       if (onStep) onStep(to);
                       if (safeOwner && onDone) onDone();
                     }
                   });
  QObject::connect(owner, &QObject::destroyed, anim, [key, anim]() {
    auto& reg = animRegistry();
    if (auto it = reg.find(key); it != reg.end() && it->second == anim) {
      reg.erase(it);
    }
  });

  if (onStep) onStep(from);
  anim->start();
}

void animateSpring(QObject* owner, const char* tag, int durationMs, qreal dampingRatio, qreal stiffness,
                   std::function<void(qreal)> onStep, std::function<void()> onDone) {
  if (!owner) {
    if (onStep) onStep(1.0);
    if (onDone) onDone();
    return;
  }
  const double zeta = std::clamp<double>(dampingRatio, 0.25, 1.0);
  const double omega0 = std::sqrt(std::max<double>(10.0, stiffness));
  const double totalSec = static_cast<double>(std::max(1, durationMs)) * 0.001;

  auto evalSpring = [zeta, omega0, totalSec](qreal u) -> qreal {
    if (u <= 0.0) return 0.0;
    if (u >= 1.0) return 1.0;
    const double t = static_cast<double>(u) * totalSec;
    if (zeta < 0.999) {
      const double omegaD = omega0 * std::sqrt(1.0 - zeta * zeta);
      const double decay = std::exp(-zeta * omega0 * t);
      return 1.0 - decay * (std::cos(omegaD * t) + (zeta * omega0 / omegaD) * std::sin(omegaD * t));
    }
    const double decay = std::exp(-omega0 * t);
    return 1.0 - decay * (1.0 + omega0 * t);
  };

  animateScalar(
      owner, tag, 0.0, 1.0, durationMs, QEasingCurve::Linear,
      [evalSpring, onStep = std::move(onStep)](qreal u) {
        if (onStep) onStep(evalSpring(u));
      },
      std::move(onDone));
}

void animateColor(QObject* owner, const char* tag, const QColor& from, const QColor& to, int durationMs,
                  std::function<void(const QColor&)> onStep) {
  if (!owner || !from.isValid() || !to.isValid() || from == to || durationMs <= 0) {
    if (onStep) onStep(to);
    return;
  }
  // Interpolate in premultiplied-alpha space so fading between Qt::transparent (0,0,0,0)
  // and light/colored surfaces never flashes dark gray/black at intermediate frames.
  const qreal a0 = from.alphaF();
  const qreal a1 = to.alphaF();
  const qreal r0 = (a0 > 0.0) ? (from.redF() * a0) : 0.0;
  const qreal g0 = (a0 > 0.0) ? (from.greenF() * a0) : 0.0;
  const qreal b0 = (a0 > 0.0) ? (from.blueF() * a0) : 0.0;
  const qreal r1 = (a1 > 0.0) ? (to.redF() * a1) : 0.0;
  const qreal g1 = (a1 > 0.0) ? (to.greenF() * a1) : 0.0;
  const qreal b1 = (a1 > 0.0) ? (to.blueF() * a1) : 0.0;

  animateScalar(owner, tag, 0.0, 1.0, durationMs, QEasingCurve::OutCubic,
                [a0, a1, r0, g0, b0, r1, g1, b1, from, to, onStep = std::move(onStep)](qreal t) {
                  if (!onStep) return;
                  const qreal k = std::clamp<qreal>(t, 0.0, 1.0);
                  if (k <= 0.0) { onStep(from); return; }
                  if (k >= 1.0) { onStep(to); return; }
                  const qreal a = a0 + (a1 - a0) * k;
                  if (a <= 1e-4) {
                    onStep(QColor(0, 0, 0, 0));
                    return;
                  }
                  const qreal r = std::clamp((r0 + (r1 - r0) * k) / a, 0.0, 1.0);
                  const qreal g = std::clamp((g0 + (g1 - g0) * k) / a, 0.0, 1.0);
                  const qreal b = std::clamp((b0 + (b1 - b0) * k) / a, 0.0, 1.0);
                  onStep(QColor::fromRgbF(static_cast<float>(r), static_cast<float>(g),
                                          static_cast<float>(b), static_cast<float>(std::clamp(a, 0.0, 1.0))));
                });
}

qreal detectItemCornerRadius(const QQuickItem* item, qreal fallback) {
  if (!item) return fallback;
  if (auto* cr = dynamic_cast<const ContinuousRect*>(item)) {
    const auto rr = cr->cornerRadii();
    const qreal m = std::max({rr.topLeft, rr.topRight, rr.bottomRight, rr.bottomLeft});
    return m > 0.0 ? m : fallback;
  }
  if (auto* r = qobject_cast<const QQuickRectangle*>(item)) {
    return r->radius() > 0.0 ? r->radius() : fallback;
  }
  const auto kids = item->childItems();
  for (const QQuickItem* kid : kids) {
    if (auto* cr = dynamic_cast<const ContinuousRect*>(kid)) {
      if (cr->z() < 0.0) {
        const auto rr = cr->cornerRadii();
        const qreal m = std::max({rr.topLeft, rr.topRight, rr.bottomRight, rr.bottomLeft});
        if (m > 0.0) return m;
      }
    }
    if (auto* r = qobject_cast<const QQuickRectangle*>(kid)) {
      if (r->z() < 0.0 && r->radius() > 0.0) return r->radius();
    }
  }
  return fallback;
}

} // namespace lerp::kit::detail

namespace lerp::kit::Motion {

void stop(QObject* owner, const char* tag) {
  detail::stopTaggedAnim(owner, tag);
}

void animateScalar(QObject* owner, const char* tag, qreal from, qreal to, int durationMs,
                   QEasingCurve::Type easing, std::function<void(qreal)> onStep,
                   std::function<void()> onDone) {
  detail::animateScalar(owner, tag, from, to, durationMs, easing, std::move(onStep), std::move(onDone));
}

void animateSpring(QObject* owner, const char* tag, int durationMs, qreal dampingRatio, qreal stiffness,
                   std::function<void(qreal)> onStep, std::function<void()> onDone) {
  detail::animateSpring(owner, tag, durationMs, dampingRatio, stiffness, std::move(onStep), std::move(onDone));
}

void animateColor(QObject* owner, const char* tag, const QColor& from, const QColor& to, int durationMs,
                  std::function<void(const QColor&)> onStep) {
  detail::animateColor(owner, tag, from, to, durationMs, std::move(onStep));
}

void revealHeight(FlexItem* item, bool show, qreal targetHeight, int durationMs,
                  std::function<void()> onDone) {
  if (!item) {
    if (onDone) onDone();
    return;
  }
  detail::stopTaggedAnim(item, "motion_reveal_h");
  const qreal effTarget = targetHeight > 0.0 ? targetHeight : std::max<qreal>(1.0, item->implicitHeight());
  if (!item->window() || Theme::instance().reduceMotion() || durationMs <= 0) {
    item->setClip(false);
    if (targetHeight > 0.0) item->setFixedHeight(targetHeight);
    item->setOpacity(show ? 1.0 : 0.0);
    item->setVisibleInLayout(show);
    if (onDone) onDone();
    return;
  }

  QPointer<FlexItem> safe(item);
  if (show) {
    if (item->isVisible() && item->opacity() > 0.99 &&
        (targetHeight <= 0.0 || std::abs(item->height() - effTarget) < 1.0)) {
      if (targetHeight > 0.0) item->setFixedHeight(targetHeight);
      if (onDone) onDone();
      return;
    }
    const qreal startH = item->isVisible() ? std::max<qreal>(0.01, item->height()) : 0.01;
    const qreal startOp = item->isVisible() ? item->opacity() : 0.0;
    item->setClip(true);
    item->setFixedHeight(startH);
    item->setOpacity(startOp);
    item->setVisibleInLayout(true);
    detail::animateScalar(
        item, "motion_reveal_h", 0.0, 1.0, durationMs, QEasingCurve::OutCubic,
        [safe, startH, effTarget, startOp](qreal t) {
          if (!safe) return;
          safe->setFixedHeight(std::max<qreal>(0.01, startH + (effTarget - startH) * t));
          safe->setOpacity(std::clamp<qreal>(startOp + (1.0 - startOp) * std::min<qreal>(1.0, t * 1.35), 0.0, 1.0));
        },
        [safe, targetHeight, onDone = std::move(onDone)]() {
          if (!safe) return;
          safe->setFixedHeight(targetHeight > 0.0 ? targetHeight : 0.0);
          safe->setOpacity(1.0);
          safe->setClip(false);
          if (onDone) onDone();
        });
  } else {
    if (!item->isVisible()) {
      item->setClip(false);
      if (targetHeight > 0.0) item->setFixedHeight(targetHeight);
      item->setOpacity(1.0);
      if (onDone) onDone();
      return;
    }
    const qreal startH = item->height() > 1.0 ? item->height() : effTarget;
    const qreal startOp = item->opacity();
    item->setClip(true);
    detail::animateScalar(
        item, "motion_reveal_h", 1.0, 0.0, std::max(115, durationMs - 25), QEasingCurve::OutCubic,
        [safe, startH, startOp](qreal t) {
          if (!safe) return;
          safe->setFixedHeight(std::max<qreal>(0.01, startH * t));
          safe->setOpacity(std::clamp<qreal>(startOp * t, 0.0, 1.0));
        },
        [safe, targetHeight, onDone = std::move(onDone)]() {
          if (!safe) return;
          safe->setVisibleInLayout(false);
          safe->setFixedHeight(targetHeight > 0.0 ? targetHeight : 0.0);
          safe->setOpacity(1.0);
          safe->setClip(false);
          if (onDone) onDone();
        });
  }
}

void revealWidth(FlexItem* item, bool show, qreal targetWidth, QQuickItem* divider,
                 int durationMs, std::function<void()> onDone) {
  if (!item) {
    if (onDone) onDone();
    return;
  }
  detail::stopTaggedAnim(item, "motion_reveal_w");
  const qreal effTarget = targetWidth > 0.0 ? targetWidth : std::max<qreal>(1.0, item->implicitWidth());
  if (!item->window() || Theme::instance().reduceMotion() || durationMs <= 0) {
    item->setClip(false);
    if (targetWidth > 0.0) item->setFixedWidth(targetWidth);
    item->setOpacity(show ? 1.0 : 0.0);
    item->setVisibleInLayout(show);
    if (divider) {
      divider->setOpacity(show ? 1.0 : 0.0);
      divider->setVisible(show);
    }
    if (onDone) onDone();
    return;
  }

  QPointer<FlexItem> safe(item);
  QPointer<QQuickItem> safeDiv(divider);
  if (show) {
    if (item->isVisible() && item->opacity() > 0.99 &&
        (targetWidth <= 0.0 || std::abs(item->width() - effTarget) < 1.0)) {
      if (targetWidth > 0.0) item->setFixedWidth(targetWidth);
      if (safeDiv) { safeDiv->setOpacity(1.0); safeDiv->setVisible(true); }
      if (onDone) onDone();
      return;
    }
    const qreal startW = item->isVisible() ? std::max<qreal>(0.01, item->width()) : 0.01;
    const qreal startOp = item->isVisible() ? item->opacity() : 0.0;
    item->setClip(true);
    item->setFixedWidth(startW);
    item->setOpacity(startOp);
    item->setVisibleInLayout(true);
    if (safeDiv) {
      safeDiv->setOpacity(startOp);
      safeDiv->setVisible(true);
    }
    detail::animateScalar(
        item, "motion_reveal_w", 0.0, 1.0, durationMs, QEasingCurve::OutCubic,
        [safe, safeDiv, startW, effTarget, startOp](qreal t) {
          if (!safe) return;
          const qreal op = std::clamp<qreal>(startOp + (1.0 - startOp) * std::min<qreal>(1.0, t * 1.35), 0.0, 1.0);
          safe->setFixedWidth(std::max<qreal>(0.01, startW + (effTarget - startW) * t));
          safe->setOpacity(op);
          if (safeDiv) safeDiv->setOpacity(op);
        },
        [safe, safeDiv, targetWidth, onDone = std::move(onDone)]() {
          if (!safe) return;
          safe->setFixedWidth(targetWidth > 0.0 ? targetWidth : 0.0);
          safe->setOpacity(1.0);
          safe->setClip(false);
          if (safeDiv) safeDiv->setOpacity(1.0);
          if (onDone) onDone();
        });
  } else {
    if (!item->isVisible()) {
      item->setClip(false);
      if (targetWidth > 0.0) item->setFixedWidth(targetWidth);
      item->setOpacity(1.0);
      if (safeDiv) { safeDiv->setVisible(false); safeDiv->setOpacity(1.0); }
      if (onDone) onDone();
      return;
    }
    const qreal startW = item->width() > 1.0 ? item->width() : effTarget;
    const qreal startOp = item->opacity();
    item->setClip(true);
    detail::animateScalar(
        item, "motion_reveal_w", 1.0, 0.0, std::max(120, durationMs - 25), QEasingCurve::OutCubic,
        [safe, safeDiv, startW, startOp](qreal t) {
          if (!safe) return;
          const qreal op = std::clamp<qreal>(startOp * t, 0.0, 1.0);
          safe->setFixedWidth(std::max<qreal>(0.01, startW * t));
          safe->setOpacity(op);
          if (safeDiv) safeDiv->setOpacity(op);
        },
        [safe, safeDiv, targetWidth, onDone = std::move(onDone)]() {
          if (!safe) return;
          safe->setVisibleInLayout(false);
          safe->setFixedWidth(targetWidth > 0.0 ? targetWidth : 0.0);
          safe->setOpacity(1.0);
          safe->setClip(false);
          if (safeDiv) { safeDiv->setVisible(false); safeDiv->setOpacity(1.0); }
          if (onDone) onDone();
        });
  }
}

void fadeVisible(QQuickItem* item, bool show, int durationMs, qreal scaleFrom,
                 std::function<void()> onDone) {
  if (!item) {
    if (onDone) onDone();
    return;
  }
  detail::stopTaggedAnim(item, "motion_fade_vis");
  auto* flex = qobject_cast<FlexItem*>(item);
  if (!item->window() || Theme::instance().reduceMotion() || durationMs <= 0) {
    item->setScale(1.0);
    item->setOpacity(show ? 1.0 : 0.0);
    if (flex) flex->setVisibleInLayout(show);
    else item->setVisible(show);
    if (onDone) onDone();
    return;
  }

  QPointer<QQuickItem> safe(item);
  const bool doScale = !qFuzzyCompare(scaleFrom, 1.0);
  if (doScale) item->setTransformOrigin(QQuickItem::Center);

  if (show) {
    if (item->isVisible() && item->opacity() > 0.99 && qFuzzyCompare(item->scale(), 1.0)) {
      if (onDone) onDone();
      return;
    }
    const qreal startOp = item->isVisible() ? item->opacity() : 0.0;
    const qreal startSc = item->isVisible() ? item->scale() : scaleFrom;
    item->setOpacity(startOp);
    if (doScale) item->setScale(startSc);
    if (flex) flex->setVisibleInLayout(true);
    else item->setVisible(true);
    detail::animateScalar(
        item, "motion_fade_vis", 0.0, 1.0, durationMs, QEasingCurve::OutCubic,
        [safe, startOp, startSc, doScale](qreal t) {
          if (!safe) return;
          safe->setOpacity(startOp + (1.0 - startOp) * t);
          if (doScale) safe->setScale(startSc + (1.0 - startSc) * t);
        },
        [safe, doScale, onDone = std::move(onDone)]() {
          if (!safe) return;
          safe->setOpacity(1.0);
          if (doScale) safe->setScale(1.0);
          if (onDone) onDone();
        });
  } else {
    if (!item->isVisible()) {
      item->setOpacity(1.0);
      item->setScale(1.0);
      if (onDone) onDone();
      return;
    }
    const qreal startOp = item->opacity();
    const qreal startSc = item->scale();
    detail::animateScalar(
        item, "motion_fade_vis", 1.0, 0.0, std::max(100, durationMs - 20), QEasingCurve::OutCubic,
        [safe, startOp, startSc, scaleFrom, doScale](qreal t) {
          if (!safe) return;
          safe->setOpacity(startOp * t);
          if (doScale) safe->setScale(scaleFrom + (startSc - scaleFrom) * t);
        },
        [safe, flex, onDone = std::move(onDone)]() {
          if (!safe) return;
          if (flex) flex->setVisibleInLayout(false);
          else safe->setVisible(false);
          safe->setOpacity(1.0);
          safe->setScale(1.0);
          if (onDone) onDone();
        });
  }
}

void fadeIn(QQuickItem* item, int durationMs, qreal scaleFrom) {
  if (!item) return;
  detail::stopTaggedAnim(item, "motion_fade_in");
  if (!item->window() || Theme::instance().reduceMotion() || durationMs <= 0) {
    item->setOpacity(1.0);
    item->setScale(1.0);
    return;
  }
  const bool doScale = !qFuzzyCompare(scaleFrom, 1.0);
  if (doScale) item->setTransformOrigin(QQuickItem::Center);
  item->setOpacity(0.0);
  if (doScale) item->setScale(scaleFrom);
  QPointer<QQuickItem> safe(item);
  detail::animateScalar(
      item, "motion_fade_in", 0.0, 1.0, durationMs, QEasingCurve::OutCubic,
      [safe, scaleFrom, doScale](qreal t) {
        if (!safe) return;
        safe->setOpacity(t);
        if (doScale) safe->setScale(scaleFrom + (1.0 - scaleFrom) * t);
      },
      [safe, doScale]() {
        if (!safe) return;
        safe->setOpacity(1.0);
        if (doScale) safe->setScale(1.0);
      });
}

} // namespace lerp::kit::Motion
