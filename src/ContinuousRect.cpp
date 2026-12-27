#include "ContinuousRect.hpp"
#include "PrivateHelpers.hpp"

#include <QSGFlatColorMaterial>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGMaterialShader>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>

namespace lerp::kit::detail {

namespace {

constexpr double kContinuousLeadRatio = 1.528665;                   // G2 continuous supercircle lead-in ratio
constexpr double kContinuousSmoothing = kContinuousLeadRatio - 1.0; // 0.528665 (matches continuous_rect.frag)
constexpr double kPi = std::numbers::pi;
constexpr double kHalfPi = kPi * 0.5;
constexpr double kQuarterPi = kPi * 0.25;

struct Pt2 {
  double x = 0.0;
  double y = 0.0;
};

inline Pt2 evalCubic(Pt2 p0, Pt2 p1, Pt2 p2, Pt2 p3, double t) noexcept {
  const double u = 1.0 - t;
  const double u2 = u * u;
  const double t2 = t * t;
  const double w0 = u2 * u;
  const double w1 = 3.0 * u2 * t;
  const double w2 = 3.0 * u * t2;
  const double w3 = t2 * t;
  return Pt2{
      w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x,
      w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y,
  };
}

// Compute exact G2-continuous corner geometry in local corner-inward coordinates (u, v)
// where (0, 0) is the sharp corner vertex, +u runs along edge A, +v runs along edge B.
struct CornerParams {
  double r = 0.0;
  double p = 0.0;       // lead-in distance along straight edges
  double beta = 0.0;    // angle consumed by each ease-in cubic
  double uP1 = 0.0;     // cubic P1 u-coord (v=0)
  double uP2 = 0.0;     // cubic P2 u-coord (v=0)
  double uArc = 0.0;    // arc start u-coord
  double vArc = 0.0;    // arc start v-coord
  bool isContinuous = false;
};

CornerParams computeCornerParams(double clampedR, double edgeA, double edgeB,
                                 CornerCurve curve) noexcept {
  CornerParams out{};
  const double maxR = std::min(edgeA, edgeB);
  const double r = std::clamp(clampedR, 0.0, maxR);
  out.r = r;
  out.p = r;
  if (r <= 1e-4) return out;

  if (curve == CornerCurve::Circular || r >= maxR * 0.995) {
    return out;
  }

  const double maxSmooth = std::max(0.0, (maxR / r) - 1.0);
  const double s = std::min(kContinuousSmoothing, maxSmooth);
  if (s <= 1e-3) {
    return out;
  }

  const double beta = kQuarterPi * s;
  const double halfBeta = beta * 0.5;
  const double tanHalf = std::tan(halfBeta);
  const double sinBeta = std::sin(beta);
  const double cosBeta = std::cos(beta);

  const double b = r * tanHalf;
  const double uP2 = r * (1.0 - tanHalf);
  const double d = (3.0 * b * b) / (2.0 * r * sinBeta);
  const double uP1 = uP2 + d;
  const double p = r * (1.0 + s);

  out.p = p;
  out.beta = beta;
  out.uP1 = uP1;
  out.uP2 = uP2;
  out.uArc = r * (1.0 - sinBeta);
  out.vArc = r * (1.0 - cosBeta);
  out.isContinuous = true;
  return out;
}

// Clamp per-corner radii proportionally so adjacent corners never overlap.
CornerRadii4 resolveClampedRadii(double w, double h, const CornerRadii4& raw) noexcept {
  double tl = std::max(0.0, raw.topLeft);
  double tr = std::max(0.0, raw.topRight);
  double br = std::max(0.0, raw.bottomRight);
  double bl = std::max(0.0, raw.bottomLeft);

  double f = 1.0;
  if (tl + tr > w && tl + tr > 0.0) f = std::min(f, w / (tl + tr));
  if (bl + br > w && bl + br > 0.0) f = std::min(f, w / (bl + br));
  if (tl + bl > h && tl + bl > 0.0) f = std::min(f, h / (tl + bl));
  if (tr + br > h && tr + br > 0.0) f = std::min(f, h / (tr + br));

  return CornerRadii4{tl * f, tr * f, br * f, bl * f};
}

void appendCornerPoints(std::vector<Pt2>& pts, Pt2 origin, Pt2 dirA, Pt2 dirB,
                        const CornerParams& cp, double dpr) {
  auto mapPt = [&](double u, double v) noexcept -> Pt2 {
    return Pt2{
        origin.x + u * dirA.x + v * dirB.x,
        origin.y + u * dirA.y + v * dirB.y,
    };
  };
  auto pushUnique = [&](Pt2 p) {
    if (!pts.empty()) {
      const double dx = p.x - pts.back().x;
      const double dy = p.y - pts.back().y;
      if (dx * dx + dy * dy < 1e-6) return;
    }
    pts.push_back(p);
  };

  if (cp.r <= 1e-4) {
    pushUnique(origin);
    return;
  }

  const double physR = cp.r * std::max(1.0, dpr);
  if (!cp.isContinuous) {
    const int segs = std::clamp(static_cast<int>(std::ceil(physR * 0.45)), 8, 28);
    for (int i = 0; i <= segs; ++i) {
      const double a = kHalfPi * (static_cast<double>(i) / static_cast<double>(segs));
      const double u = cp.r * (1.0 - std::sin(a));
      const double v = cp.r * (1.0 - std::cos(a));
      pushUnique(mapPt(u, v));
    }
    return;
  }

  const int cubicSegs = std::clamp(static_cast<int>(std::ceil(physR * 0.22)), 5, 12);
  const int arcSegs = std::clamp(static_cast<int>(std::ceil(physR * 0.24)), 5, 14);

  const Pt2 c1p0{cp.p, 0.0};
  const Pt2 c1p1{cp.uP1, 0.0};
  const Pt2 c1p2{cp.uP2, 0.0};
  const Pt2 c1p3{cp.uArc, cp.vArc};
  for (int i = 0; i <= cubicSegs; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(cubicSegs);
    const Pt2 q = evalCubic(c1p0, c1p1, c1p2, c1p3, t);
    pushUnique(mapPt(q.x, q.y));
  }

  const double a0 = cp.beta;
  const double a1 = kHalfPi - cp.beta;
  for (int i = 1; i <= arcSegs; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(arcSegs);
    const double a = a0 + (a1 - a0) * t;
    const double u = cp.r * (1.0 - std::sin(a));
    const double v = cp.r * (1.0 - std::cos(a));
    pushUnique(mapPt(u, v));
  }

  const Pt2 c2p0{cp.vArc, cp.uArc};
  const Pt2 c2p1{0.0, cp.uP2};
  const Pt2 c2p2{0.0, cp.uP1};
  const Pt2 c2p3{0.0, cp.p};
  for (int i = 1; i <= cubicSegs; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(cubicSegs);
    const Pt2 q = evalCubic(c2p0, c2p1, c2p2, c2p3, t);
    pushUnique(mapPt(q.x, q.y));
  }
}

std::vector<Pt2> buildContour(double x0, double y0, double w, double h,
                              const CornerRadii4& rawRadii, CornerCurve curve, double dpr) {
  std::vector<Pt2> pts;
  if (w <= 1e-4 || h <= 1e-4) return pts;

  const CornerRadii4 r = resolveClampedRadii(w, h, rawRadii);

  const auto halfShare = [](double total, double rA, double rB) noexcept {
    if (rA + rB <= 1e-4) return total * 0.5;
    return total * (rA / (rA + rB));
  };

  const double topShareTL = halfShare(w, r.topLeft, r.topRight);
  const double topShareTR = w - topShareTL;
  const double botShareBL = halfShare(w, r.bottomLeft, r.bottomRight);
  const double botShareBR = w - botShareBL;
  const double leftShareTL = halfShare(h, r.topLeft, r.bottomLeft);
  const double leftShareBL = h - leftShareTL;
  const double rightShareTR = halfShare(h, r.topRight, r.bottomRight);
  const double rightShareBR = h - rightShareTR;

  const CornerParams cpTL = computeCornerParams(r.topLeft, leftShareTL, topShareTL, curve);
  const CornerParams cpTR = computeCornerParams(r.topRight, topShareTR, rightShareTR, curve);
  const CornerParams cpBR = computeCornerParams(r.bottomRight, rightShareBR, botShareBR, curve);
  const CornerParams cpBL = computeCornerParams(r.bottomLeft, botShareBL, leftShareBL, curve);

  pts.reserve(96);
  appendCornerPoints(pts, Pt2{x0, y0},         Pt2{0.0, 1.0},  Pt2{1.0, 0.0},  cpTL, dpr);
  appendCornerPoints(pts, Pt2{x0 + w, y0},     Pt2{-1.0, 0.0}, Pt2{0.0, 1.0},  cpTR, dpr);
  appendCornerPoints(pts, Pt2{x0 + w, y0 + h}, Pt2{0.0, -1.0}, Pt2{-1.0, 0.0}, cpBR, dpr);
  appendCornerPoints(pts, Pt2{x0, y0 + h},     Pt2{1.0, 0.0},  Pt2{0.0, -1.0}, cpBL, dpr);

  if (pts.size() > 2) {
    const double dx = pts.back().x - pts.front().x;
    const double dy = pts.back().y - pts.front().y;
    if (dx * dx + dy * dy < 1e-6) pts.pop_back();
  }
  return pts;
}

// 4-vertex batchable GPU SDF vertex layout (matches src/shaders/continuous_rect.vert).
struct ContinuousRectVertex {
  float x, y;                         // loc 0: qt_VertexPosition (batch-transformed)
  float lx, ly, halfW, halfH;         // loc 1: aLocalAndHalf (untransformed local dp from center + halfSize)
  float rTL, rTR, rBR, rBL;           // loc 2: aRadii
  float fR, fG, fB, fA;               // loc 3: aFill (premultiplied RGBA)
  float bR, bG, bB, bA;               // loc 4: aBorder (premultiplied RGBA)
  float borderW, aaHalf, curve, pad;  // loc 5: aParams
};
static_assert(sizeof(ContinuousRectVertex) == 22 * sizeof(float),
              "ContinuousRectVertex must be tightly packed (88 bytes)");

const QSGGeometry::AttributeSet& continuousRectAttributes() noexcept {
  static const QSGGeometry::Attribute kAttrs[] = {
      QSGGeometry::Attribute::createWithAttributeType(0, 2, QSGGeometry::FloatType, QSGGeometry::PositionAttribute),
      QSGGeometry::Attribute::createWithAttributeType(1, 4, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
      QSGGeometry::Attribute::createWithAttributeType(2, 4, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
      QSGGeometry::Attribute::createWithAttributeType(3, 4, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
      QSGGeometry::Attribute::createWithAttributeType(4, 4, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
      QSGGeometry::Attribute::createWithAttributeType(5, 4, QSGGeometry::FloatType, QSGGeometry::UnknownAttribute),
  };
  static const QSGGeometry::AttributeSet kSet = {6, static_cast<int>(sizeof(ContinuousRectVertex)), kAttrs};
  return kSet;
}

class ContinuousRectShader final : public QSGMaterialShader {
public:
  ContinuousRectShader() {
    setShaderFileName(VertexStage, QStringLiteral(":/lerpkit/shaders/continuous_rect.vert.qsb"));
    setShaderFileName(FragmentStage, QStringLiteral(":/lerpkit/shaders/continuous_rect.frag.qsb"));
  }

  bool updateUniformData(RenderState& state, QSGMaterial*, QSGMaterial*) override {
    bool changed = false;
    QByteArray* buf = state.uniformData();
    if (!buf || buf->size() < 68) return false;
    if (state.isMatrixDirty()) {
      const QMatrix4x4 m = state.combinedMatrix();
      std::memcpy(buf->data(), m.constData(), 64);
      changed = true;
    }
    if (state.isOpacityDirty()) {
      const float opacity = state.opacity();
      std::memcpy(buf->data() + 64, &opacity, 4);
      changed = true;
    }
    return changed;
  }
};

// Stateless batchable material: compare() always returns 0 so every ContinuousRect
// of any color, radius, size, or border merges into a single GPU draw call.
class ContinuousRectMaterial final : public QSGMaterial {
public:
  static QSGMaterialType* staticType() noexcept {
    static QSGMaterialType s_type;
    return &s_type;
  }

  ContinuousRectMaterial() {
    setFlag(Blending, true);
    setFlag(RequiresFullMatrix, false);
  }

  QSGMaterialType* type() const override {
    return staticType();
  }

  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override {
    return new ContinuousRectShader();
  }

  int compare(const QSGMaterial*) const override {
    return 0;
  }
};

// Exact flush-seam fast-path node for sharp borderless rects.
// Uses QSGFlatColorMaterial (Blending=false for alpha==255 -> Early-Z opaque pass;
// Blending=true for alpha<255 -> exact quad with zero SDF/discard overhead).
class FlatRectSGNode final : public QSGGeometryNode {
public:
  FlatRectSGNode() {
    auto* geom = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4);
    geom->setDrawingMode(QSGGeometry::DrawTriangleStrip);
    setGeometry(geom);
    setFlag(QSGNode::OwnsGeometry, true);
    setMaterial(&m_mat);
    setFlag(QSGNode::OwnsMaterial, false);
  }

  void update(double w, double h, const QColor& fill) {
    QSGNode::DirtyState dirty;
    if (!m_initialized || m_lastW != w || m_lastH != h) {
      QSGGeometry::updateRectGeometry(geometry(), QRectF(0.0, 0.0, w, h));
      m_lastW = w;
      m_lastH = h;
      dirty |= QSGNode::DirtyGeometry;
    }
    if (!m_initialized || m_mat.color() != fill) {
      m_mat.setColor(fill);
      m_mat.setFlag(QSGMaterial::Blending, fill.alpha() < 255);
      dirty |= QSGNode::DirtyMaterial;
    }
    m_initialized = true;
    if (dirty) markDirty(dirty);
  }

private:
  QSGFlatColorMaterial m_mat;
  double m_lastW = -1.0;
  double m_lastH = -1.0;
  bool m_initialized = false;
};

class ContinuousRectSGNode final : public QSGGeometryNode {
public:
  ContinuousRectSGNode() {
    auto* geom = new QSGGeometry(continuousRectAttributes(), 4, 6, QSGGeometry::UnsignedShortType);
    geom->setDrawingMode(QSGGeometry::DrawTriangles);
    auto* idx = geom->indexDataAsUShort();
    idx[0] = 0; idx[1] = 1; idx[2] = 2;
    idx[3] = 0; idx[4] = 2; idx[5] = 3;
    setGeometry(geom);
    setFlag(QSGNode::OwnsGeometry, true);
    setMaterial(&m_mat);
    setFlag(QSGNode::OwnsMaterial, false);
  }

  void updateQuad(double w, double h, const CornerRadii4& radii,
                  const QColor& fill, const QColor& border,
                  double borderWidth, double dpr, CornerCurve curve) {
    const float halfW = static_cast<float>(w * 0.5);
    const float halfH = static_cast<float>(h * 0.5);
    const double safeDpr = std::max(1.0, dpr);
    const float aaHalf = static_cast<float>(0.5 / safeDpr);
    const float pad = static_cast<float>(std::max(2.0 / safeDpr, 1.0));

    const PremulRgba fillP = toPremul(fill);
    const PremulRgba borderP = toPremul(border);

    const float bw = (borderP.a > 0.0f && borderWidth > 0.0) ? static_cast<float>(borderWidth) : 0.0f;
    const float curveFlag = (curve == CornerCurve::Continuous) ? 1.0f : 0.0f;

    const float x0 = -pad;
    const float y0 = -pad;
    const float x1 = static_cast<float>(w) + pad;
    const float y1 = static_cast<float>(h) + pad;

    const float lx0 = -halfW - pad;
    const float ly0 = -halfH - pad;
    const float lx1 = halfW + pad;
    const float ly1 = halfH + pad;

    ContinuousRectVertex base{};
    base.halfW = halfW;
    base.halfH = halfH;
    base.rTL = static_cast<float>(radii.topLeft);
    base.rTR = static_cast<float>(radii.topRight);
    base.rBR = static_cast<float>(radii.bottomRight);
    base.rBL = static_cast<float>(radii.bottomLeft);
    base.fR = fillP.r; base.fG = fillP.g; base.fB = fillP.b; base.fA = fillP.a;
    base.bR = borderP.r; base.bG = borderP.g; base.bB = borderP.b; base.bA = borderP.a;
    base.borderW = bw;
    base.aaHalf = aaHalf;
    base.curve = curveFlag;
    base.pad = 0.0f;

    auto* v = static_cast<ContinuousRectVertex*>(geometry()->vertexData());
    v[0] = base; v[0].x = x0; v[0].y = y0; v[0].lx = lx0; v[0].ly = ly0;
    v[1] = base; v[1].x = x1; v[1].y = y0; v[1].lx = lx1; v[1].ly = ly0;
    v[2] = base; v[2].x = x1; v[2].y = y1; v[2].lx = lx1; v[2].ly = ly1;
    v[3] = base; v[3].x = x0; v[3].y = y1; v[3].lx = lx0; v[3].ly = ly1;

    markDirty(QSGNode::DirtyGeometry);
  }

private:
  ContinuousRectMaterial m_mat;
};

} // namespace

QPainterPath buildContinuousRectPath(const QRectF& rect, const CornerRadii4& radii, CornerCurve curve) {
  QPainterPath path;
  if (rect.width() <= 0.0 || rect.height() <= 0.0) return path;

  const auto pts = buildContour(rect.x(), rect.y(), rect.width(), rect.height(), radii, curve, 2.0);
  if (pts.size() < 3) {
    path.addRect(rect);
    return path;
  }
  path.moveTo(pts[0].x, pts[0].y);
  for (std::size_t i = 1; i < pts.size(); ++i) {
    path.lineTo(pts[i].x, pts[i].y);
  }
  path.closeSubpath();
  return path;
}

ContinuousRect::ContinuousRect(QQuickItem* parent)
    : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
}

void ContinuousRect::setColor(const QColor& color) {
  if (m_color == color) return;
  m_color = color;
  m_dirty = true;
  update();
}

void ContinuousRect::setBorderColor(const QColor& color) {
  if (m_borderColor == color) return;
  m_borderColor = color;
  m_dirty = true;
  update();
}

void ContinuousRect::setBorderWidth(qreal width) {
  const qreal clamped = std::max<qreal>(0.0, width);
  if (std::abs(m_borderWidth - clamped) < 1e-4) return;
  m_borderWidth = clamped;
  m_dirty = true;
  update();
}

void ContinuousRect::setRadius(qreal radius) {
  const qreal clamped = std::max<qreal>(0.0, radius);
  if (!m_usePerCorner && std::abs(m_uniformRadius - clamped) < 1e-4) return;
  m_uniformRadius = clamped;
  m_usePerCorner = false;
  m_dirty = true;
  update();
}

void ContinuousRect::setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft) {
  CornerRadii4 next{
      std::max<qreal>(0.0, topLeft),
      std::max<qreal>(0.0, topRight),
      std::max<qreal>(0.0, bottomRight),
      std::max<qreal>(0.0, bottomLeft),
  };
  if (m_usePerCorner &&
      std::abs(m_perCorner.topLeft - next.topLeft) < 1e-4 &&
      std::abs(m_perCorner.topRight - next.topRight) < 1e-4 &&
      std::abs(m_perCorner.bottomRight - next.bottomRight) < 1e-4 &&
      std::abs(m_perCorner.bottomLeft - next.bottomLeft) < 1e-4) {
    return;
  }
  m_perCorner = next;
  m_usePerCorner = true;
  m_dirty = true;
  update();
}

CornerRadii4 ContinuousRect::cornerRadii() const noexcept {
  if (m_usePerCorner) return m_perCorner;
  return CornerRadii4{m_uniformRadius, m_uniformRadius, m_uniformRadius, m_uniformRadius};
}

void ContinuousRect::setCornerCurve(CornerCurve curve) {
  if (m_curve == curve) return;
  m_curve = curve;
  m_dirty = true;
  update();
}

void ContinuousRect::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (newGeo.size() != oldGeo.size()) {
    m_dirty = true;
    update();
  }
}

void ContinuousRect::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
    const qreal dpr = itemDpr(this);
    if (!qFuzzyCompare(m_lastDpr, dpr)) {
      m_lastDpr = dpr;
      m_dirty = true;
      update();
    }
  }
}

QSGNode* ContinuousRect::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  const double w = width();
  const double h = height();
  const bool hasFill = (m_color.alpha() > 0);
  const bool hasBorder = (m_borderWidth > 1e-4 && m_borderColor.alpha() > 0);
  if (w <= 0.0 || h <= 0.0 || (!hasFill && !hasBorder)) {
    delete oldNode;
    return nullptr;
  }

  const CornerRadii4 clamped = resolveClampedRadii(w, h, cornerRadii());
  const bool isSharp = clamped.topLeft <= 1e-4 && clamped.topRight <= 1e-4 &&
                       clamped.bottomRight <= 1e-4 && clamped.bottomLeft <= 1e-4;
  const bool useFlatFastPath = isSharp && !hasBorder;

  const auto isContinuousNode = [](const QSGNode* n) noexcept -> bool {
    if (!n || n->type() != QSGNode::GeometryNodeType) return false;
    const auto* gn = static_cast<const QSGGeometryNode*>(n);
    return gn->material() && gn->material()->type() == ContinuousRectMaterial::staticType();
  };

  if (useFlatFastPath) {
    if (oldNode && isContinuousNode(oldNode)) {
      delete oldNode;
      oldNode = nullptr;
    }
    auto* node = static_cast<FlatRectSGNode*>(oldNode);
    if (!node) {
      node = new FlatRectSGNode();
      m_dirty = true;
    }
    if (!m_dirty) return node;
    m_dirty = false;
    node->update(w, h, m_color);
    return node;
  }

  if (oldNode && !isContinuousNode(oldNode)) {
    delete oldNode;
    oldNode = nullptr;
  }
  auto* node = static_cast<ContinuousRectSGNode*>(oldNode);
  if (!node) {
    node = new ContinuousRectSGNode();
    m_dirty = true;
  }

  const double dpr = std::max<qreal>(1.0, itemDpr(this));
  if (!qFuzzyCompare(m_lastDpr, dpr)) {
    m_lastDpr = dpr;
    m_dirty = true;
  }

  if (!m_dirty) return node;
  m_dirty = false;

  node->updateQuad(w, h, clamped, m_color, m_borderColor, m_borderWidth, dpr, m_curve);
  return node;
}

} // namespace lerp::kit::detail
