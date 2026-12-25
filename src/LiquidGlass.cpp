#include "lerp/kit/LiquidGlass.hpp"
#include "lerp/kit/LerpKit.hpp"
#include "LiquidGlassShaders.hpp"

#include <QImage>
#include <QPointer>
#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGMaterialShader>
#include <QSGTexture>
#include <QSGTextureProvider>
#include <rhi/qshader.h>

#include <QtQuick/private/qquickitem_p.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lerp::kit {

namespace {

constexpr int kMaxGlassNeighbors = 6;

// Optical coupling registry (mutex-protected across GUI and scenegraph render thread).
struct GlassGroupRegistry {
  std::mutex mu;
  std::unordered_set<const QQuickItem*> containers;
  std::unordered_set<const QQuickItem*> watchedDestroyed;
  std::unordered_map<const QQuickItem*, std::vector<LiquidGlassSurface*>> members;
};

GlassGroupRegistry& glassRegistry() {
  static GlassGroupRegistry s_reg;
  return s_reg;
}

std::mutex& backdropConnMutex() {
  static std::mutex s_mu;
  return s_mu;
}

void configureBackdropLayer(QQuickItem* source) {
  if (!source || !source->window()) return;
  auto* layer = QQuickItemPrivate::get(source)->layer();
  if (!source->isTextureProvider()) {
    if (!layer->enabled()) layer->setEnabled(true);
    if (!layer->smooth()) layer->setSmooth(true);
  }
  if (!layer->mipmap()) layer->setMipmap(true);
}

void refreshSubtreeGlassGroups(QQuickItem* root) {
  if (!root) return;
  if (auto* surf = qobject_cast<LiquidGlassSurface*>(root)) {
    surf->refreshGroupMembership();
  }
  const auto kids = root->childItems();
  for (QQuickItem* child : kids) {
    refreshSubtreeGlassGroups(child);
  }
}

} // namespace

void setLiquidGlassGroup(QQuickItem* container, bool enabled) {
  if (!container) return;
  auto& reg = glassRegistry();
  bool needConnect = false;
  {
    std::lock_guard<std::mutex> lk(reg.mu);
    if (enabled) {
      reg.containers.insert(container);
      needConnect = reg.watchedDestroyed.insert(container).second;
    } else {
      reg.containers.erase(container);
      reg.members.erase(container);
    }
  }
  if (needConnect) {
    QObject::connect(container, &QObject::destroyed, [container]() {
      auto& r = glassRegistry();
      std::lock_guard<std::mutex> lk(r.mu);
      r.containers.erase(container);
      r.watchedDestroyed.erase(container);
      r.members.erase(container);
    });
  }
  refreshSubtreeGlassGroups(container);
}

bool isLiquidGlassGroup(const QQuickItem* container) noexcept {
  if (!container) return false;
  auto& reg = glassRegistry();
  std::lock_guard<std::mutex> lk(reg.mu);
  return reg.containers.contains(container);
}

LiquidGlassConfig glassPreset(GlassStyle style, bool dark, const QColor& tintOverride) {
  LiquidGlassConfig cfg;
  cfg.style = style;
  cfg.enabled = (style != GlassStyle::None);
  cfg.tintColor = tintOverride;

  switch (style) {
  case GlassStyle::None:
    cfg.enabled = false;
    cfg.strength = 0.0;
    break;

  case GlassStyle::Regular:
    // Adaptive frosted Liquid Glass (Spotlight, toolbars, cards, popovers).
    cfg.strength = 1.0;
    cfg.rim = dark ? 0.54 : 0.62;
    cfg.splay = 0.52;
    cfg.bezelWidth = 24.0;
    cfg.thickness = 28.0;
    cfg.dispersion = 0.055;
    cfg.blurRadius = 24.0;
    cfg.tint = dark ? 0.46 : 0.40;
    cfg.saturation = dark ? 1.18 : 1.24;
    cfg.grain = 0.004;
    cfg.bodyOpacity = dark ? 0.82 : 0.86;
    break;

  case GlassStyle::Clear:
    // Mode-invariant crystal Liquid Glass (Dock, tooltips, floating media overlays).
    cfg.strength = 1.0;
    cfg.rim = 0.58;
    cfg.splay = 0.50;
    cfg.bezelWidth = 22.0;
    cfg.thickness = 30.0;
    cfg.dispersion = 0.065;
    cfg.blurRadius = 8.0;
    cfg.tint = 0.07;
    cfg.saturation = 1.22;
    cfg.grain = 0.003;
    cfg.bodyOpacity = 0.24;
    break;

  case GlassStyle::Control:
    // Mode-invariant translucent Control Center Liquid Glass.
    cfg.strength = 1.0;
    cfg.rim = 0.68;
    cfg.splay = 0.50;
    cfg.bezelWidth = 20.0;
    cfg.thickness = 72.0;
    cfg.dispersion = 0.0;
    cfg.blurRadius = 6.5;
    cfg.tint = 0.08;
    cfg.saturation = 1.28;
    cfg.grain = 0.002;
    cfg.bodyOpacity = 0.36;
    break;

  case GlassStyle::Tinted:
    // Tinted Liquid Glass (primary controls, keypad pills):
    // clean flat interior + diagonal crystalline meniscus + focused neighbor optics.
    cfg.strength = 1.0;
    cfg.rim = dark ? 0.38 : 0.44;
    cfg.splay = 0.72;
    cfg.bezelWidth = 16.0;
    cfg.thickness = 20.0;
    cfg.dispersion = 0.04;
    cfg.blurRadius = 12.5;
    cfg.tint = dark ? 0.68 : 0.62;
    cfg.saturation = 1.24;
    cfg.grain = 0.0;
    cfg.bodyOpacity = 1.0;
    break;

  case GlassStyle::Subtle:
    // Subtle rim and translucent edge (dark toolbar capsules, chrome orbs).
    cfg.strength = 0.90;
    cfg.rim = dark ? 0.36 : 0.44;
    cfg.splay = 0.68;
    cfg.bezelWidth = 16.0;
    cfg.thickness = 20.0;
    cfg.dispersion = 0.035;
    cfg.blurRadius = 14.0;
    cfg.tint = dark ? 0.30 : 0.24;
    cfg.saturation = 1.18;
    cfg.grain = 0.0;
    cfg.bodyOpacity = dark ? 0.54 : 0.68;
    break;
  }
  return cfg;
}

LiquidGlassConfig glassPreset(GlassStyle style, const QColor& tintOverride) {
  return glassPreset(style, Theme::instance().isDark(), tintOverride);
}

namespace {

// Must match std140 uniform block in src/shaders/liquid_glass.{vert,frag} byte-for-byte!
struct alignas(16) LiquidGlassUniforms {
  float qt_Matrix[16];            // offset 0
  float qt_Opacity;               // offset 64
  float dpr;                      // offset 68
  float hasBackdrop;              // offset 72
  float dark;                     // offset 76

  float sizeAndParams[4];         // offset 80:  xy = size (dp), z = bezelWidth, w = thickness
  float radii[4];                 // offset 96:  TL, TR, BR, BL (dp)
  float optical[4];               // offset 112: x = strength, y = rim, z = splay, w = dispersion
  float tintColor[4];             // offset 128: rgba
  float tintParams[4];            // offset 144: x = tintMix, y = saturation, z = grain, w = cornerCurve
  float lightAndPointer[4];       // offset 160: xy = lightDir, zw = pointerPos (dp)
  float pointerAndState[4];       // offset 176: x = pointerActive, y = hover, z = press, w = flipY
  float backdropRect[4];          // offset 192: xy = UV origin, zw = UV size
  float neighborMeta[4];          // offset 208: x = count, y = bleedStrength, z = blurRadius (dp), w = styleMode
  float neighborGeom[6][4];       // offset 224: xy = center (local dp), zw = halfSize (dp)
  float neighborColor[6][4];      // offset 320: rgb = neighbor color, a = emission weight
};
static_assert(sizeof(LiquidGlassUniforms) == 416, "LiquidGlassUniforms must match GLSL std140 layout");

QSGTexture* dummyBackdropTexture(QQuickWindow* win) {
  if (!win) return nullptr;
  static std::mutex s_mu;
  static std::unordered_map<QQuickWindow*, QSGTexture*> s_cache;
  {
    std::lock_guard<std::mutex> lk(s_mu);
    if (auto it = s_cache.find(win); it != s_cache.end() && it->second) {
      return it->second;
    }
  }
  QImage img(1, 1, QImage::Format_RGBA8888_Premultiplied);
  img.fill(Qt::transparent);
  QSGTexture* tex = win->createTextureFromImage(img);
  if (!tex) return nullptr;
  tex->setFiltering(QSGTexture::Linear);
  tex->setHorizontalWrapMode(QSGTexture::ClampToEdge);
  tex->setVerticalWrapMode(QSGTexture::ClampToEdge);
  {
    std::lock_guard<std::mutex> lk(s_mu);
    s_cache[win] = tex;
  }
  // Delete GPU texture on the render thread when the scenegraph tears down (never on GUI thread!).
  QObject::connect(win, &QQuickWindow::sceneGraphInvalidated, win, [win]() {
    QSGTexture* dead = nullptr;
    {
      std::lock_guard<std::mutex> lk(s_mu);
      if (auto it = s_cache.find(win); it != s_cache.end()) {
        dead = it->second;
        s_cache.erase(it);
      }
    }
    delete dead;
  }, Qt::DirectConnection);
  return tex;
}

// Compute ambient + pointer-steered light direction:
// vertical 12:00/6:00 for backdrop-refracting panels, diagonal 10:30/4:30 for self-lit controls.
QPointF computeLightDirection(qreal w, qreal h, QPointF pointerDp, bool hasPointer, bool hasBackdrop) {
  const double kAmbX = hasBackdrop ? 0.0 : -0.7071067811865476;
  const double kAmbY = hasBackdrop ? -1.0 : -0.7071067811865476;
  if (!hasPointer || w <= 0.0 || h <= 0.0) {
    return QPointF(kAmbX, kAmbY);
  }
  const double dx = pointerDp.x() - w * 0.5;
  const double dy = pointerDp.y() - h * 0.5;
  const double dist = std::hypot(dx, dy);
  if (dist < 1e-3) return QPointF(kAmbX, kAmbY);

  const double reach = std::max(std::max(w, h) * 1.25, 260.0);
  const double weight = 0.24 * std::exp(-dist / reach);
  const double dirX = dx / dist;
  const double dirY = dy / dist;

  const double bx = kAmbX + (dirX - kAmbX) * weight;
  const double by = std::min(-0.25, kAmbY + (dirY - kAmbY) * weight);
  const double len = std::hypot(bx, by);
  return len > 1e-4 ? QPointF(bx / len, by / len) : QPointF(kAmbX, kAmbY);
}

class LiquidGlassMaterial final : public QSGMaterial {
public:
  LiquidGlassMaterial() {
    setFlag(Blending, true);
    setFlag(RequiresFullMatrix, false);
  }

  QSGMaterialType* type() const override {
    static QSGMaterialType s_type;
    return &s_type;
  }

  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;

  int compare(const QSGMaterial* other) const override {
    const auto* o = static_cast<const LiquidGlassMaterial*>(other);
    if (texture != o->texture) return texture < o->texture ? -1 : 1;
    const int c = std::memcmp(&state, &o->state, sizeof(state));
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
  }

  struct State {
    float dpr = 1.0f;
    float hasBackdrop = 0.0f;
    float dark = 1.0f;
    float width = 0.0f;
    float height = 0.0f;
    float bezelWidth = 22.0f;
    float thickness = 28.0f;
    float radii[4] = {12.0f, 12.0f, 12.0f, 12.0f};
    float strength = 1.0f;
    float rim = 0.45f;
    float splay = 0.40f;
    float dispersion = 0.06f;
    float tintR = 0.14f, tintG = 0.14f, tintB = 0.15f, bodyAlpha = 0.72f;
    float tintMix = 0.35f;
    float saturation = 1.25f;
    float grain = 0.0f;
    float continuousCurve = 1.0f;
    float lightX = 0.0f, lightY = -1.0f;
    float ptrX = 0.0f, ptrY = 0.0f;
    float ptrActive = 0.0f;
    float hoverFactor = 0.0f;
    float pressFactor = 0.0f;
    float backdropFlipY = 0.0f;
    float backdropUv[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    float neighborCount = 0.0f;
    float neighborBleedStrength = 1.0f;
    float blurRadius = 22.0f;
    float styleMode = 0.0f;
    float neighborGeom[kMaxGlassNeighbors][4] = {};
    float neighborColor[kMaxGlassNeighbors][4] = {};
  };

  State state;
  QSGTexture* texture = nullptr;
  float lastGeomW = -1.0f;
  float lastGeomH = -1.0f;
};

class LiquidGlassShader final : public QSGMaterialShader {
public:
  LiquidGlassShader() {
    const QShader vert = QShader::fromSerialized(
        QByteArray::fromRawData(reinterpret_cast<const char*>(detail::kLiquidGlassVertQsb),
                                static_cast<qsizetype>(detail::kLiquidGlassVertQsbSize)));
    const QShader frag = QShader::fromSerialized(
        QByteArray::fromRawData(reinterpret_cast<const char*>(detail::kLiquidGlassFragQsb),
                                static_cast<qsizetype>(detail::kLiquidGlassFragQsbSize)));
    setShader(VertexStage, vert);
    setShader(FragmentStage, frag);
  }

  bool updateUniformData(RenderState& rstate, QSGMaterial* newMat, QSGMaterial* oldMat) override {
    QByteArray* buf = rstate.uniformData();
    if (!buf || buf->size() < static_cast<qsizetype>(sizeof(LiquidGlassUniforms))) {
      return false;
    }
    const auto* mat = static_cast<const LiquidGlassMaterial*>(newMat);
    const auto& s = mat->state;

    LiquidGlassUniforms u{};
    const QMatrix4x4 m = rstate.combinedMatrix();
    std::memcpy(u.qt_Matrix, m.constData(), sizeof(u.qt_Matrix));
    u.qt_Opacity = rstate.opacity();
    u.dpr = s.dpr;
    u.hasBackdrop = s.hasBackdrop;
    u.dark = s.dark;

    u.sizeAndParams[0] = s.width;
    u.sizeAndParams[1] = s.height;
    u.sizeAndParams[2] = s.bezelWidth;
    u.sizeAndParams[3] = s.thickness;

    std::memcpy(u.radii, s.radii, sizeof(u.radii));

    u.optical[0] = s.strength;
    u.optical[1] = s.rim;
    u.optical[2] = s.splay;
    u.optical[3] = s.dispersion;

    u.tintColor[0] = s.tintR;
    u.tintColor[1] = s.tintG;
    u.tintColor[2] = s.tintB;
    u.tintColor[3] = s.bodyAlpha;

    u.tintParams[0] = s.tintMix;
    u.tintParams[1] = s.saturation;
    u.tintParams[2] = s.grain;
    u.tintParams[3] = s.continuousCurve;

    u.lightAndPointer[0] = s.lightX;
    u.lightAndPointer[1] = s.lightY;
    u.lightAndPointer[2] = s.ptrX;
    u.lightAndPointer[3] = s.ptrY;

    u.pointerAndState[0] = s.ptrActive;
    u.pointerAndState[1] = s.hoverFactor;
    u.pointerAndState[2] = s.pressFactor;
    u.pointerAndState[3] = s.backdropFlipY;

    std::memcpy(u.backdropRect, s.backdropUv, sizeof(u.backdropRect));

    u.neighborMeta[0] = s.neighborCount;
    u.neighborMeta[1] = s.neighborBleedStrength;
    u.neighborMeta[2] = s.blurRadius;
    u.neighborMeta[3] = s.styleMode;
    std::memcpy(u.neighborGeom, s.neighborGeom, sizeof(u.neighborGeom));
    std::memcpy(u.neighborColor, s.neighborColor, sizeof(u.neighborColor));

    if (oldMat != nullptr && !rstate.isMatrixDirty() && !rstate.isOpacityDirty()
        && std::memcmp(buf->constData(), &u, sizeof(u)) == 0) {
      return false;
    }
    std::memcpy(buf->data(), &u, sizeof(u));
    return true;
  }

  void updateSampledImage(RenderState&, int binding, QSGTexture** texture,
                          QSGMaterial* newMat, QSGMaterial*) override {
    if (binding != 1) return;
    const auto* mat = static_cast<const LiquidGlassMaterial*>(newMat);
    if (mat->texture) {
      mat->texture->setFiltering(QSGTexture::Linear);
      if (mat->texture->hasMipmaps()) {
        mat->texture->setMipmapFiltering(QSGTexture::Linear);
      }
      mat->texture->setHorizontalWrapMode(QSGTexture::ClampToEdge);
      mat->texture->setVerticalWrapMode(QSGTexture::ClampToEdge);
      *texture = mat->texture;
    }
  }
};

QSGMaterialShader* LiquidGlassMaterial::createShader(QSGRendererInterface::RenderMode) const {
  return new LiquidGlassShader();
}

} // namespace

// LiquidGlassSurface
LiquidGlassSurface::LiquidGlassSurface(QQuickItem* parent)
    : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
  setAcceptedMouseButtons(Qt::NoButton);
  m_config = glassPreset(GlassStyle::Regular, Theme::instance().isDark());
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    if (!m_customConfig && m_config.enabled && m_config.style != GlassStyle::None) {
      m_config = glassPreset(m_config.style, Theme::instance().isDark(), m_tintOverride);
    }
    update();
  });
  refreshGroupMembership();
}

LiquidGlassSurface::~LiquidGlassSurface() {
  detachFromGroup();
  disconnectBackdropSignals();
}

QColor LiquidGlassSurface::effectiveTintColor() const {
  if (m_config.tintColor.isValid()) return m_config.tintColor;
  if (m_config.style == GlassStyle::Control) return QColor(19, 20, 24);
  const bool dark = Theme::instance().isDark();
  if (m_backdropSource) {
    return dark ? QColor(23, 23, 26) : QColor(247, 247, 249);
  }
  return dark ? resolveColor(ColorRole::SurfaceHigh) : resolveColor(ColorRole::Surface);
}

void LiquidGlassSurface::attachToGroup(QQuickItem* group) {
  if (m_groupContainer == group) return;
  detachFromGroup();
  if (!group) return;
  m_groupContainer = group;
  {
    auto& reg = glassRegistry();
    std::lock_guard<std::mutex> lk(reg.mu);
    auto& vec = reg.members[group];
    if (std::find(vec.begin(), vec.end(), this) == vec.end()) {
      vec.push_back(this);
    }
  }
  notifyGroupSiblings();
  update();
}

void LiquidGlassSurface::detachFromGroup() {
  if (!m_groupContainer) return;
  const QQuickItem* old = m_groupContainer.data();
  m_groupContainer.clear();
  std::vector<QPointer<LiquidGlassSurface>> siblings;
  {
    auto& reg = glassRegistry();
    std::lock_guard<std::mutex> lk(reg.mu);
    if (auto it = reg.members.find(old); it != reg.members.end()) {
      auto& vec = it->second;
      vec.erase(std::remove(vec.begin(), vec.end(), this), vec.end());
      siblings.reserve(vec.size());
      for (LiquidGlassSurface* sib : vec) {
        if (sib && sib != this) siblings.emplace_back(sib);
      }
    }
  }
  for (const auto& sib : siblings) {
    if (sib) sib->update();
  }
}

void LiquidGlassSurface::refreshGroupMembership() {
  QQuickItem* found = nullptr;
  for (QQuickItem* anc = parentItem(); anc != nullptr; anc = anc->parentItem()) {
    if (isLiquidGlassGroup(anc)) {
      found = anc;
      break;
    }
  }
  attachToGroup(found);
}

void LiquidGlassSurface::notifyGroupSiblings() {
  if (!m_groupContainer) return;
  std::vector<QPointer<LiquidGlassSurface>> siblings;
  {
    auto& reg = glassRegistry();
    std::lock_guard<std::mutex> lk(reg.mu);
    auto it = reg.members.find(m_groupContainer.data());
    if (it == reg.members.end()) return;
    siblings.reserve(it->second.size());
    for (LiquidGlassSurface* sib : it->second) {
      if (sib && sib != this && sib->isVisible()) siblings.emplace_back(sib);
    }
  }
  for (const auto& sib : siblings) {
    if (sib) sib->update();
  }
}

void LiquidGlassSurface::setStyle(GlassStyle style) {
  m_customConfig = false;
  m_config = glassPreset(style, Theme::instance().isDark(), m_tintOverride);
  setVisible(m_config.enabled);
  update();
  notifyGroupSiblings();
}

void LiquidGlassSurface::setConfig(const LiquidGlassConfig& cfg) {
  m_customConfig = true;
  m_config = cfg;
  if (cfg.tintColor.isValid()) m_tintOverride = cfg.tintColor;
  setVisible(m_config.enabled);
  update();
  notifyGroupSiblings();
}

void LiquidGlassSurface::setCornerRadius(qreal radius) {
  const qreal r = std::max<qreal>(0.0, radius);
  if (std::abs(m_radii[0] - r) < 1e-4 && std::abs(m_radii[1] - r) < 1e-4 &&
      std::abs(m_radii[2] - r) < 1e-4 && std::abs(m_radii[3] - r) < 1e-4) {
    return;
  }
  m_radii[0] = m_radii[1] = m_radii[2] = m_radii[3] = r;
  update();
}

void LiquidGlassSurface::setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft) {
  const qreal tl = std::max<qreal>(0.0, topLeft);
  const qreal tr = std::max<qreal>(0.0, topRight);
  const qreal br = std::max<qreal>(0.0, bottomRight);
  const qreal bl = std::max<qreal>(0.0, bottomLeft);
  if (std::abs(m_radii[0] - tl) < 1e-4 && std::abs(m_radii[1] - tr) < 1e-4 &&
      std::abs(m_radii[2] - br) < 1e-4 && std::abs(m_radii[3] - bl) < 1e-4) {
    return;
  }
  m_radii[0] = tl;
  m_radii[1] = tr;
  m_radii[2] = br;
  m_radii[3] = bl;
  update();
}

void LiquidGlassSurface::setCornerCurve(CornerCurve curve) {
  const bool next = (curve == CornerCurve::Continuous);
  if (m_continuous == next) return;
  m_continuous = next;
  update();
}

void LiquidGlassSurface::setTintColor(const QColor& color) {
  if (m_tintOverride == color && m_config.tintColor == color) return;
  m_tintOverride = color;
  m_config.tintColor = color;
  update();
  notifyGroupSiblings();
}

void LiquidGlassSurface::setHoverFactor(qreal factor01) {
  const qreal clamped = std::clamp<qreal>(factor01, 0.0, 1.0);
  if (std::abs(m_hoverFactor - clamped) < 1e-4) return;
  m_hoverFactor = clamped;
  update();
  notifyGroupSiblings();
}

void LiquidGlassSurface::setPressFactor(qreal factor01) {
  const qreal clamped = std::clamp<qreal>(factor01, 0.0, 1.0);
  if (std::abs(m_pressFactor - clamped) < 1e-4) return;
  m_pressFactor = clamped;
  update();
  notifyGroupSiblings();
}

void LiquidGlassSurface::setPointerPosition(QPointF localDp, bool active) {
  if (m_pointerActive == active && (!active || (localDp - m_pointerPos).manhattanLength() < 0.75)) {
    return;
  }
  m_pointerPos = localDp;
  m_pointerActive = active;
  if (m_config.interactiveLight) update();
}

void LiquidGlassSurface::setBackdropSource(QQuickItem* source) {
  if (m_backdropSource == source) return;
  disconnectBackdropSignals();
  m_backdropSource = source;
  if (source) {
    configureBackdropLayer(source);
    connectBackdropSignals();
  }
  update();
}

void LiquidGlassSurface::connectBackdropSignals() {
  if (!m_backdropSource) return;
  // NEVER call m_backdropSource->textureProvider() on the GUI thread!
  // Only connect geometry signals here; textureProvider() is queried exclusively
  // on the render thread inside updatePaintNode().
  if (!m_backdropWConn) {
    m_backdropWConn = connect(m_backdropSource.data(), &QQuickItem::widthChanged,
                              this, &QQuickItem::update);
  }
  if (!m_backdropHConn) {
    m_backdropHConn = connect(m_backdropSource.data(), &QQuickItem::heightChanged,
                              this, &QQuickItem::update);
  }
}

void LiquidGlassSurface::disconnectBackdropSignals() {
  {
    std::lock_guard<std::mutex> lk(backdropConnMutex());
    if (m_backdropTexConn) {
      disconnect(m_backdropTexConn);
      m_backdropTexConn = {};
    }
  }
  if (m_backdropWConn) {
    disconnect(m_backdropWConn);
    m_backdropWConn = {};
  }
  if (m_backdropHConn) {
    disconnect(m_backdropHConn);
    m_backdropHConn = {};
  }
}

QRectF LiquidGlassSurface::computeBackdropUvRect() const {
  if (!m_backdropSource) return QRectF(0.0, 0.0, 1.0, 1.0);
  const qreal bw = m_backdropSource->width();
  const qreal bh = m_backdropSource->height();
  if (bw <= 1.0 || bh <= 1.0) return QRectF(0.0, 0.0, 1.0, 1.0);
  const QPointF tl = mapToItem(m_backdropSource.data(), QPointF(0.0, 0.0));
  const QPointF br = mapToItem(m_backdropSource.data(), QPointF(width(), height()));
  return QRectF(tl.x() / bw, tl.y() / bh, (br.x() - tl.x()) / bw, (br.y() - tl.y()) / bh);
}

void LiquidGlassSurface::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (newGeo != oldGeo) {
    update();
    notifyGroupSiblings();
  }
}

void LiquidGlassSurface::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemParentHasChanged || change == ItemSceneChange) {
    refreshGroupMembership();
  }
  if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
      change == ItemVisibleHasChanged) {
    if (change == ItemSceneChange && m_backdropSource && window()) {
      configureBackdropLayer(m_backdropSource.data());
      connectBackdropSignals();
    }
    update();
    if (change == ItemVisibleHasChanged) notifyGroupSiblings();
  }
}

QSGNode* LiquidGlassSurface::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  const qreal w = width();
  const qreal h = height();
  if (!m_config.enabled || w <= 0.5 || h <= 0.5 || !window()) {
    delete oldNode;
    return nullptr;
  }

  auto* node = static_cast<QSGGeometryNode*>(oldNode);
  LiquidGlassMaterial* mat = nullptr;
  const bool isNewNode = (node == nullptr);
  if (isNewNode) {
    node = new QSGGeometryNode();
    auto* geom = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4);
    geom->setDrawingMode(QSGGeometry::DrawTriangleStrip);
    node->setGeometry(geom);
    node->setFlag(QSGNode::OwnsGeometry, true);
    mat = new LiquidGlassMaterial();
    node->setMaterial(mat);
    node->setFlag(QSGNode::OwnsMaterial, true);
  } else {
    mat = static_cast<LiquidGlassMaterial*>(node->material());
  }

  // Expand quad by 1.0 dp on all sides so outer smoothstep AA at sd == 0 is never
  // clipped by the triangle boundary on top/bottom/left/right tangents.
  const float wf = static_cast<float>(w);
  const float hf = static_cast<float>(h);
  if (isNewNode || mat->lastGeomW != wf || mat->lastGeomH != hf) {
    const float pad = 1.0f;
    const float uMin = -pad / wf;
    const float uMax = 1.0f + pad / wf;
    const float vMin = -pad / hf;
    const float vMax = 1.0f + pad / hf;
    auto* v = node->geometry()->vertexDataAsTexturedPoint2D();
    v[0].set(-pad, -pad, uMin, vMin);
    v[1].set(wf + pad, -pad, uMax, vMin);
    v[2].set(-pad, hf + pad, uMin, vMax);
    v[3].set(wf + pad, hf + pad, uMax, vMax);
    mat->lastGeomW = wf;
    mat->lastGeomH = hf;
    node->markDirty(QSGNode::DirtyGeometry);
  }

  QSGTexture* liveTex = nullptr;
  if (m_backdropSource && m_backdropSource->window() == window() && m_backdropSource->isTextureProvider()) {
    if (auto* provider = m_backdropSource->textureProvider()) {
      {
        std::lock_guard<std::mutex> lk(backdropConnMutex());
        if (!m_backdropTexConn) {
          m_backdropTexConn = connect(provider, &QSGTextureProvider::textureChanged,
                                      this, &QQuickItem::update, Qt::QueuedConnection);
        }
      }
      liveTex = provider->texture();
    }
  }
  const bool hasLiveBackdrop = (liveTex != nullptr);
  mat->texture = hasLiveBackdrop ? liveTex : dummyBackdropTexture(window());

  const bool dark = Theme::instance().isDark();
  const QColor effTint = effectiveTintColor();

  const qreal dpr = window()->effectiveDevicePixelRatio() > 0.0
      ? window()->effectiveDevicePixelRatio()
      : 1.0;

  const bool ptrActive = m_config.interactiveLight && m_pointerActive;
  const QPointF light = computeLightDirection(w, h, m_pointerPos, ptrActive, hasLiveBackdrop);

  auto& s = mat->state;
  s.dpr = static_cast<float>(dpr);
  s.hasBackdrop = hasLiveBackdrop ? 1.0f : 0.0f;
  s.dark = dark ? 1.0f : 0.0f;
  s.width = static_cast<float>(w);
  s.height = static_cast<float>(h);
  s.bezelWidth = static_cast<float>(std::max<qreal>(1.0, m_config.bezelWidth));
  s.thickness = static_cast<float>(std::max<qreal>(0.0, m_config.thickness));
  for (int i = 0; i < 4; ++i) s.radii[i] = static_cast<float>(m_radii[i]);
  s.strength = static_cast<float>(std::clamp<qreal>(m_config.strength, 0.0, 1.0));
  s.rim = static_cast<float>(std::clamp<qreal>(m_config.rim, 0.0, 2.0));
  s.splay = static_cast<float>(std::clamp<qreal>(m_config.splay, 0.0, 1.0));
  s.dispersion = static_cast<float>(std::clamp<qreal>(m_config.dispersion, 0.0, 0.5));
  s.tintR = static_cast<float>(effTint.redF());
  s.tintG = static_cast<float>(effTint.greenF());
  s.tintB = static_cast<float>(effTint.blueF());
  s.bodyAlpha = static_cast<float>(
      effTint.alphaF() < 0.999 ? effTint.alphaF() : std::clamp<qreal>(m_config.bodyOpacity, 0.0, 1.0));
  s.tintMix = static_cast<float>(std::clamp<qreal>(m_config.tint, 0.0, 1.0));
  s.saturation = static_cast<float>(std::clamp<qreal>(m_config.saturation, 0.0, 2.0));
  s.grain = static_cast<float>(std::clamp<qreal>(m_config.grain, 0.0, 0.1));
  s.continuousCurve = m_continuous ? 1.0f : 0.0f;
  s.lightX = static_cast<float>(light.x());
  s.lightY = static_cast<float>(light.y());
  s.ptrX = static_cast<float>(m_pointerPos.x());
  s.ptrY = static_cast<float>(m_pointerPos.y());
  s.ptrActive = ptrActive ? 1.0f : 0.0f;
  s.hoverFactor = static_cast<float>(m_hoverFactor);
  s.pressFactor = static_cast<float>(m_pressFactor);

  // Qt 6 QSGRhiLayer already renders with unified top-left UV orientation across OpenGL/Vulkan/Metal.
  s.backdropFlipY = 0.0f;

  if (hasLiveBackdrop) {
    const QRectF uv = computeBackdropUvRect();
    s.backdropUv[0] = static_cast<float>(uv.x());
    s.backdropUv[1] = static_cast<float>(uv.y());
    s.backdropUv[2] = static_cast<float>(uv.width());
    s.backdropUv[3] = static_cast<float>(uv.height());
  } else {
    s.backdropUv[0] = 0.0f;
    s.backdropUv[1] = 0.0f;
    s.backdropUv[2] = 1.0f;
    s.backdropUv[3] = 1.0f;
  }

  // Collect up to 6 closest optical neighbors inside the shared LiquidGlassGroup
  s.neighborCount = 0.0f;
  s.neighborBleedStrength = dark ? 1.15f : 0.85f;
  s.blurRadius = static_cast<float>(std::clamp<qreal>(m_config.blurRadius, 0.0, 80.0));
  switch (m_config.style) {
  case GlassStyle::Clear:   s.styleMode = 1.0f; break;
  case GlassStyle::Control: s.styleMode = 2.0f; break;
  case GlassStyle::Tinted:
  case GlassStyle::Subtle:  s.styleMode = 3.0f; break;
  case GlassStyle::Regular:
  case GlassStyle::None:
  default:                  s.styleMode = 0.0f; break;
  }
  std::memset(s.neighborGeom, 0, sizeof(s.neighborGeom));
  std::memset(s.neighborColor, 0, sizeof(s.neighborColor));

  if (m_groupContainer) {
    auto& reg = glassRegistry();
    std::lock_guard<std::mutex> lk(reg.mu);
    if (auto it = reg.members.find(m_groupContainer.data()); it != reg.members.end()) {
      struct Candidate {
        qreal score = 1e9;
        float cx = 0.0f, cy = 0.0f, hw = 0.0f, hh = 0.0f;
        float r = 0.0f, g = 0.0f, b = 0.0f, emitW = 0.0f;
      };
      std::vector<Candidate> cands;
      cands.reserve(it->second.size());

      for (LiquidGlassSurface* other : it->second) {
        if (!other || other == this || !other->m_config.enabled) continue;
        if (!other->isVisible() || other->window() != window()) continue;
        const qreal ow = other->width();
        const qreal oh = other->height();
        if (ow <= 0.5 || oh <= 0.5) continue;

        const QPointF oc = mapFromItem(other, QPointF(ow * 0.5, oh * 0.5));
        const qreal dx = std::max<qreal>(0.0, std::abs(oc.x() - w * 0.5) - (w + ow) * 0.5);
        const qreal dy = std::max<qreal>(0.0, std::abs(oc.y() - h * 0.5) - (h + oh) * 0.5);
        const qreal gap = std::hypot(dx, dy);
        if (gap > 38.0) continue;

        const QColor oCol = other->effectiveTintColor();
        const float lift = static_cast<float>(other->m_hoverFactor * 0.08 + other->m_pressFactor * 0.14);
        const float cr = std::min(1.0f, static_cast<float>(oCol.redF()) + lift);
        const float cg = std::min(1.0f, static_cast<float>(oCol.greenF()) + lift);
        const float cb = std::min(1.0f, static_cast<float>(oCol.blueF()) + lift);
        const float chroma = std::max({cr, cg, cb}) - std::min({cr, cg, cb});
        const float alpha = oCol.alphaF() < 0.999
            ? static_cast<float>(oCol.alphaF())
            : static_cast<float>(std::clamp<qreal>(other->m_config.bodyOpacity, 0.0, 1.0));
        const float emitW = static_cast<float>(std::clamp<qreal>(other->m_config.strength, 0.0, 1.0)) * alpha;

        // Prioritize closest neighbors, giving chromatic/accent neighbors a slight priority boost.
        const qreal score = gap - static_cast<qreal>(chroma) * 6.0;
        cands.push_back(Candidate{
            score,
            static_cast<float>(oc.x()), static_cast<float>(oc.y()),
            static_cast<float>(ow * 0.5), static_cast<float>(oh * 0.5),
            cr, cg, cb, emitW,
        });
      }

      if (cands.size() > static_cast<std::size_t>(kMaxGlassNeighbors)) {
        std::nth_element(cands.begin(), cands.begin() + kMaxGlassNeighbors, cands.end(),
                         [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
        cands.resize(kMaxGlassNeighbors);
      }

      const int count = static_cast<int>(cands.size());
      s.neighborCount = static_cast<float>(count);
      for (int i = 0; i < count; ++i) {
        const auto& c = cands[static_cast<std::size_t>(i)];
        s.neighborGeom[i][0] = c.cx;
        s.neighborGeom[i][1] = c.cy;
        s.neighborGeom[i][2] = c.hw;
        s.neighborGeom[i][3] = c.hh;
        s.neighborColor[i][0] = c.r;
        s.neighborColor[i][1] = c.g;
        s.neighborColor[i][2] = c.b;
        s.neighborColor[i][3] = c.emitW;
      }
    }
  }

  node->markDirty(QSGNode::DirtyMaterial);
  return node;
}

} // namespace lerp::kit
