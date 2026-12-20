#pragma once

#include <QColor>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>

namespace lerp::kit {

enum class CornerCurve;

// Apple / hyprlerp Liquid Glass Presets & Parameters
enum class GlassStyle {
  None,    // Standard flat ContinuousRect (Liquid Glass disabled)
  Regular, // Balanced Apple Liquid Glass (toolbar pills, cards, floating HUDs)
  Clear,   // High-translucency crisp specular glass (Control Center tiles, media overlays)
  Tinted,  // Richly tinted glass with diagonal Fresnel specular rim (Calculator keys, primary pills)
  Subtle,  // Subtle rim & lens sheen (dark toolbar capsules, subtle chrome buttons)
};

struct LiquidGlassConfig {
  bool enabled = false;
  GlassStyle style = GlassStyle::Regular;
  qreal strength = 1.0;        // [0..1] refraction & rim scale factor (0 = flat frost)
  qreal rim = 0.45;            // [0..2] specular edge & meniscus highlight intensity
  qreal splay = 0.40;          // [0..1] angular spread & inward bevel softness
  qreal bezelWidth = 22.0;     // curved refracting bezel width in logical dp
  qreal thickness = 30.0;      // backdrop refraction displacement in logical dp
  qreal dispersion = 0.06;     // RGB chromatic aberration split across refracted edges
  qreal tint = 0.35;           // backdrop tint mix factor [0..1]
  qreal saturation = 1.25;     // backdrop/vivid color saturation multiplier
  qreal grain = 0.0;           // subtle per-pixel triangular film grain [0..0.1]
  qreal bodyOpacity = 0.72;    // self-lit body opacity when no backdrop texture is bound
  bool interactiveLight = true; // pointer proximity rim glow & directional light steer
  QColor tintColor;            // invalid => derived from theme / parent widget role
};

// Returns tuned Liquid Glass config matching Apple macOS 26 & hyprlerp defaults.
[[nodiscard]] LiquidGlassConfig glassPreset(GlassStyle style, bool dark, const QColor& tintOverride = {});
[[nodiscard]] LiquidGlassConfig glassPreset(GlassStyle style, const QColor& tintOverride = {});

// Marks any QQuickItem subtree (e.g. a keypad, toolbar, or Control Center grid) as a
// coupled Liquid Glass optical group (analogous to SwiftUI's GlassEffectContainer).
// Every LiquidGlassSurface inside the subtree automatically shares real-time rim light
// bleed and edge coupling with nearby glass neighbors.
void setLiquidGlassGroup(QQuickItem* container, bool enabled = true);
[[nodiscard]] bool isLiquidGlassGroup(const QQuickItem* container) noexcept;

// GPU-Accelerated Qt6 RHI Liquid Glass Primitive (QSGMaterial + QSB)
// Renders directly on the Qt Quick SceneGraph (Vulkan / OpenGL / Metal) using
// hyprlerp's Snell's-law curved bezel refraction, chromatic dispersion,
// Apple continuous squircle / capsule SDF, and dual-lobe directional Fresnel rim.
//
// Can be used standalone, or enabled on any Button / FlexItem via setGlass(...).
class LiquidGlassSurface final : public QQuickItem {
  Q_OBJECT
public:
  explicit LiquidGlassSurface(QQuickItem* parent = nullptr);
  ~LiquidGlassSurface() override;

  void setStyle(GlassStyle style);
  void setConfig(const LiquidGlassConfig& cfg);
  [[nodiscard]] const LiquidGlassConfig& config() const noexcept { return m_config; }

  void setCornerRadius(qreal radius);
  void setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft);
  void setCornerCurve(CornerCurve curve);

  void setTintColor(const QColor& color);
  [[nodiscard]] QColor effectiveTintColor() const;
  void setHoverFactor(qreal factor01);
  [[nodiscard]] qreal hoverFactor() const noexcept { return m_hoverFactor; }
  void setPressFactor(qreal factor01);
  [[nodiscard]] qreal pressFactor() const noexcept { return m_pressFactor; }
  void setPointerPosition(QPointF localDp, bool active);

  // Optional live backdrop refraction: binds any QQuickItem behind this glass
  // surface (auto-enables Qt layer texture capture if needed) and refracts its
  // pixels through the curved bezel with chromatic dispersion.
  void setBackdropSource(QQuickItem* source);
  [[nodiscard]] QQuickItem* backdropSource() const noexcept { return m_backdropSource; }

  void refreshGroupMembership();

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  void connectBackdropSignals();
  void disconnectBackdropSignals();
  void attachToGroup(QQuickItem* group);
  void detachFromGroup();
  void notifyGroupSiblings();
  QRectF computeBackdropUvRect() const;

  LiquidGlassConfig m_config;
  qreal m_radii[4] = {12.0, 12.0, 12.0, 12.0}; // TL, TR, BR, BL
  bool m_continuous = true;
  bool m_customConfig = false;
  QColor m_tintOverride;
  qreal m_hoverFactor = 0.0;
  qreal m_pressFactor = 0.0;
  QPointF m_pointerPos;
  bool m_pointerActive = false;
  QPointer<QQuickItem> m_backdropSource;
  QPointer<QQuickItem> m_groupContainer;
  QMetaObject::Connection m_backdropTexConn;
  QMetaObject::Connection m_backdropWConn;
  QMetaObject::Connection m_backdropHConn;
};

} // namespace lerp::kit
