#include "ContinuousRect.hpp"

#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace lerp::kit::detail {

namespace {

constexpr double kAppleSmoothing = 0.60; // Figma 60% == Apple CALayerCornerCurve.continuous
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

CornerParams computeCornerParams(double rawR, double edgeA, double edgeB,
                                 double minHalfDim, CornerCurve curve) noexcept {
  CornerParams out{};
  const double maxR = std::min(edgeA, edgeB);
  const double r = std::clamp(rawR, 0.0, maxR);
  out.r = r;
  out.p = r;
  if (r <= 1e-4) return out;

  // Automatic capsule / circle fallback: when radius reaches half the shorter box side
  // (or caller explicitly requested Circular), use an exact 90-degree circular arc.
  if (curve == CornerCurve::Circular || rawR >= minHalfDim * 0.995) {
    return out;
  }

  // Continuously taper smoothing to 0 as r approaches maxR so rectangular squircles
  // morph smoothly into circular capsules without a discontinuity.
  const double maxSmooth = std::max(0.0, (maxR / r) - 1.0);
  const double s = std::min(kAppleSmoothing, maxSmooth);
  if (s <= 1e-3) {
    return out;
  }

  const double beta = kQuarterPi * s;
  const double halfBeta = beta * 0.5;
  const double tanHalf = std::tan(halfBeta);
  const double sinBeta = std::sin(beta);
  const double cosBeta = std::cos(beta);

  // Exact G2 match: kappa(0) = 0 at straight edge, kappa(1) = 1/r at circular arc join.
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

// Clamp per-corner radii proportionally per CSS/Apple rules so adjacent corners never overlap.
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

// Append corner contour points in clockwise order from edgeA (inward along u) to edgeB (inward along v).
// Corner local transform: P(u, v) = origin + u * dirA + v * dirB.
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

  // Segment 1: cubic ease-in from straight edge A (p, 0) to arc start (uArc, vArc).
  const Pt2 c1p0{cp.p, 0.0};
  const Pt2 c1p1{cp.uP1, 0.0};
  const Pt2 c1p2{cp.uP2, 0.0};
  const Pt2 c1p3{cp.uArc, cp.vArc};
  for (int i = 0; i <= cubicSegs; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(cubicSegs);
    const Pt2 q = evalCubic(c1p0, c1p1, c1p2, c1p3, t);
    pushUnique(mapPt(q.x, q.y));
  }

  // Segment 2: circular arc from angle beta to (pi/2 - beta).
  const double a0 = cp.beta;
  const double a1 = kHalfPi - cp.beta;
  for (int i = 1; i <= arcSegs; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(arcSegs);
    const double a = a0 + (a1 - a0) * t;
    const double u = cp.r * (1.0 - std::sin(a));
    const double v = cp.r * (1.0 - std::cos(a));
    pushUnique(mapPt(u, v));
  }

  // Segment 3: symmetric cubic ease-out from arc end (vArc, uArc) to straight edge B (0, p).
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
  const double minHalf = std::min(w, h) * 0.5;

  // Each corner's available lead-in along each edge is bounded so neighboring corners never collide.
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

  const CornerParams cpTL = computeCornerParams(rawRadii.topLeft, leftShareTL, topShareTL, minHalf, curve);
  const CornerParams cpTR = computeCornerParams(rawRadii.topRight, topShareTR, rightShareTR, minHalf, curve);
  const CornerParams cpBR = computeCornerParams(rawRadii.bottomRight, rightShareBR, botShareBR, minHalf, curve);
  const CornerParams cpBL = computeCornerParams(rawRadii.bottomLeft, botShareBL, leftShareBL, minHalf, curve);

  pts.reserve(96);
  // Clockwise order starting at Top-Left (from left edge -> top edge), TR, BR, BL.
  appendCornerPoints(pts, Pt2{x0, y0},         Pt2{0.0, 1.0},  Pt2{1.0, 0.0},  cpTL, dpr);
  appendCornerPoints(pts, Pt2{x0 + w, y0},     Pt2{-1.0, 0.0}, Pt2{0.0, 1.0},  cpTR, dpr);
  appendCornerPoints(pts, Pt2{x0 + w, y0 + h}, Pt2{0.0, -1.0}, Pt2{-1.0, 0.0}, cpBR, dpr);
  appendCornerPoints(pts, Pt2{x0, y0 + h},     Pt2{1.0, 0.0},  Pt2{0.0, -1.0}, cpBL, dpr);

  // Deduplicate closing vertex if it coincides with first vertex.
  if (pts.size() > 2) {
    const double dx = pts.back().x - pts.front().x;
    const double dy = pts.back().y - pts.front().y;
    if (dx * dx + dy * dy < 1e-6) pts.pop_back();
  }
  return pts;
}

// Compute unit outward vertex normals (miter-clamped for sharp 90-deg corners) for a clockwise polygon.
std::vector<Pt2> computeOutwardNormals(const std::vector<Pt2>& poly) {
  const std::size_t n = poly.size();
  std::vector<Pt2> normals(n);
  if (n < 3) return normals;

  for (std::size_t i = 0; i < n; ++i) {
    const Pt2& prev = poly[(i + n - 1) % n];
    const Pt2& cur = poly[i];
    const Pt2& next = poly[(i + 1) % n];

    double e1x = cur.x - prev.x;
    double e1y = cur.y - prev.y;
    const double l1 = std::hypot(e1x, e1y);
    if (l1 > 1e-6) { e1x /= l1; e1y /= l1; }

    double e2x = next.x - cur.x;
    double e2y = next.y - cur.y;
    const double l2 = std::hypot(e2x, e2y);
    if (l2 > 1e-6) { e2x /= l2; e2y /= l2; }

    // For clockwise polygon in y-down screen coordinates, outward normal of edge (ex, ey) is (ey, -ex).
    const double n1x = e1y, n1y = -e1x;
    const double n2x = e2y, n2y = -e2x;
    double nx = n1x + n2x;
    double ny = n1y + n2y;
    const double nl = std::hypot(nx, ny);
    if (nl > 1e-6) {
      nx /= nl;
      ny /= nl;
      const double dot = std::max(0.5, nx * n1x + ny * n1y);
      const double miter = std::min(1.41421356, 1.0 / dot);
      normals[i] = Pt2{nx * miter, ny * miter};
    } else {
      normals[i] = Pt2{n1x, n1y};
    }
  }
  return normals;
}

struct PremulColor {
  unsigned char r, g, b, a;
};

inline PremulColor toPremul(const QColor& c) noexcept {
  const double a = std::clamp<double>(c.alphaF(), 0.0, 1.0);
  return PremulColor{
      static_cast<unsigned char>(std::clamp(std::lround(c.redF() * a * 255.0), 0L, 255L)),
      static_cast<unsigned char>(std::clamp(std::lround(c.greenF() * a * 255.0), 0L, 255L)),
      static_cast<unsigned char>(std::clamp(std::lround(c.blueF() * a * 255.0), 0L, 255L)),
      static_cast<unsigned char>(std::clamp(std::lround(a * 255.0), 0L, 255L)),
  };
}

inline void pushTri(std::vector<QSGGeometry::ColoredPoint2D>& verts,
                    Pt2 a, PremulColor ca,
                    Pt2 b, PremulColor cb,
                    Pt2 c, PremulColor cc) {
  QSGGeometry::ColoredPoint2D va, vb, vc;
  va.set(static_cast<float>(a.x), static_cast<float>(a.y), ca.r, ca.g, ca.b, ca.a);
  vb.set(static_cast<float>(b.x), static_cast<float>(b.y), cb.r, cb.g, cb.b, cb.a);
  vc.set(static_cast<float>(c.x), static_cast<float>(c.y), cc.r, cc.g, cc.b, cc.a);
  verts.push_back(va);
  verts.push_back(vb);
  verts.push_back(vc);
}

inline void pushQuad(std::vector<QSGGeometry::ColoredPoint2D>& verts,
                     Pt2 p0, PremulColor c0,
                     Pt2 p1, PremulColor c1,
                     Pt2 p2, PremulColor c2,
                     Pt2 p3, PremulColor c3) {
  pushTri(verts, p0, c0, p1, c1, p2, c2);
  pushTri(verts, p0, c0, p2, c2, p3, c3);
}

class ContinuousRectSGNode final : public QSGGeometryNode {
public:
  ContinuousRectSGNode() {
    auto* geom = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    geom->setDrawingMode(QSGGeometry::DrawTriangles);
    setGeometry(geom);
    setFlag(QSGNode::OwnsGeometry, true);
    setMaterial(&m_mat);
    setFlag(QSGNode::OwnsMaterial, false);
  }

  void setVertices(const std::vector<QSGGeometry::ColoredPoint2D>& verts) {
    QSGGeometry* g = geometry();
    g->allocate(static_cast<int>(verts.size()));
    if (!verts.empty()) {
      std::copy(verts.begin(), verts.end(), g->vertexDataAsColoredPoint2D());
    }
    markDirty(QSGNode::DirtyGeometry);
  }

private:
  QSGVertexColorMaterial m_mat;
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
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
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
  const bool hasBorder = (m_borderWidth > 0.0 && m_borderColor.alpha() > 0);
  if (w <= 0.0 || h <= 0.0 || (!hasFill && !hasBorder)) {
    delete oldNode;
    return nullptr;
  }

  auto* node = static_cast<ContinuousRectSGNode*>(oldNode);
  if (!node) {
    node = new ContinuousRectSGNode();
    m_dirty = true;
  }

  const double dpr = window() ? std::max(1.0, window()->effectiveDevicePixelRatio()) : 1.0;
  if (!qFuzzyCompare(m_lastDpr, dpr)) {
    m_lastDpr = dpr;
    m_dirty = true;
  }

  if (!m_dirty) return node;
  m_dirty = false;

  const CornerRadii4 radii = cornerRadii();
  const bool isSharp = (radii.topLeft <= 0.01 && radii.topRight <= 0.01 &&
                        radii.bottomRight <= 0.01 && radii.bottomLeft <= 0.01);

  std::vector<QSGGeometry::ColoredPoint2D> verts;
  const PremulColor fillC = toPremul(m_color);
  const PremulColor fillZero{0, 0, 0, 0};
  const double aaHalf = 0.5 / dpr; // exact 1-physical-pixel analytic AA feather

  if (isSharp && !hasBorder) {
    // Fast-path: sharp axis-aligned solid rectangle (2 triangles, 6 vertices).
    verts.reserve(6);
    pushQuad(verts,
             Pt2{0.0, 0.0}, fillC,
             Pt2{w, 0.0},   fillC,
             Pt2{w, h},     fillC,
             Pt2{0.0, h},   fillC);
    node->setVertices(verts);
    return node;
  }

  const auto poly = buildContour(0.0, 0.0, w, h, radii, m_curve, dpr);
  const std::size_t n = poly.size();
  if (n < 3) {
    node->setVertices(verts);
    return node;
  }
  const auto normals = computeOutwardNormals(poly);
  const Pt2 center{w * 0.5, h * 0.5};

  // Shrink slightly inward for the solid interior so the 1px AA fringe straddles the exact boundary.
  const double maxHalf = std::min(w, h) * 0.5;
  const double inOff = std::min(aaHalf, maxHalf * 0.25);

  if (hasFill) {
    verts.reserve(n * 9 + (hasBorder ? n * 18 : 0));
    // 1) Interior solid triangle fan
    for (std::size_t i = 0; i < n; ++i) {
      const std::size_t j = (i + 1) % n;
      const Pt2 a{poly[i].x - normals[i].x * inOff, poly[i].y - normals[i].y * inOff};
      const Pt2 b{poly[j].x - normals[j].x * inOff, poly[j].y - normals[j].y * inOff};
      pushTri(verts, center, fillC, a, fillC, b, fillC);
    }
    // 2) Outer 1-physical-pixel analytic AA feather ring
    for (std::size_t i = 0; i < n; ++i) {
      const std::size_t j = (i + 1) % n;
      const Pt2 inA{poly[i].x - normals[i].x * inOff, poly[i].y - normals[i].y * inOff};
      const Pt2 inB{poly[j].x - normals[j].x * inOff, poly[j].y - normals[j].y * inOff};
      const Pt2 outA{poly[i].x + normals[i].x * aaHalf, poly[i].y + normals[i].y * aaHalf};
      const Pt2 outB{poly[j].x + normals[j].x * aaHalf, poly[j].y + normals[j].y * aaHalf};
      pushQuad(verts, inA, fillC, inB, fillC, outB, fillZero, outA, fillZero);
    }
  }

  if (hasBorder) {
    const double bw = std::min(m_borderWidth, maxHalf);
    const PremulColor bc = toPremul(m_borderColor);
    const PremulColor bZero{0, 0, 0, 0};

    // Border occupies [0 .. bw] inward from the outer contour, with crisp 1px AA on both edges.
    const double outerIn = std::min(aaHalf, bw * 0.4);
    const double innerOut = std::max(outerIn, bw - aaHalf);
    const double innerIn = std::min(maxHalf, bw + aaHalf);

    for (std::size_t i = 0; i < n; ++i) {
      const std::size_t j = (i + 1) % n;
      const Pt2 nA = normals[i];
      const Pt2 nB = normals[j];

      const Pt2 oOutA{poly[i].x + nA.x * aaHalf, poly[i].y + nA.y * aaHalf};
      const Pt2 oOutB{poly[j].x + nB.x * aaHalf, poly[j].y + nB.y * aaHalf};
      const Pt2 oInA{poly[i].x - nA.x * outerIn, poly[i].y - nA.y * outerIn};
      const Pt2 oInB{poly[j].x - nB.x * outerIn, poly[j].y - nB.y * outerIn};
      const Pt2 iOutA{poly[i].x - nA.x * innerOut, poly[i].y - nA.y * innerOut};
      const Pt2 iOutB{poly[j].x - nB.x * innerOut, poly[j].y - nB.y * innerOut};
      const Pt2 iInA{poly[i].x - nA.x * innerIn, poly[i].y - nA.y * innerIn};
      const Pt2 iInB{poly[j].x - nB.x * innerIn, poly[j].y - nB.y * innerIn};

      // Outer AA feather -> solid border band -> inner AA feather
      pushQuad(verts, oInA, bc, oInB, bc, oOutB, bZero, oOutA, bZero);
      if (innerOut > outerIn + 1e-4) {
        pushQuad(verts, iOutA, bc, iOutB, bc, oInB, bc, oInA, bc);
      }
      pushQuad(verts, iInA, bZero, iInB, bZero, iOutB, bc, iOutA, bc);
    }
  }

  node->setVertices(verts);
  return node;
}

} // namespace lerp::kit::detail
