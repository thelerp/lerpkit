#pragma once

#include "lerp/kit/Layout.hpp"

#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QString>

namespace lerp::kit {

class FlexItem;

// Semantic palette for translucent Liquid Glass overlays and shell popovers.
struct OverlayPalette {
  bool dark = true;
  QColor fg;
  QColor fg2;
  QColor fg3;
  QColor tile;
  QColor tileBorder;
  QColor btnOff;
  QColor btnHover;
  QColor hover;
  QColor sep;
  QColor track;
  QColor fallbackBg;
  QColor accent;
  QColor danger;
  QColor success;
};

[[nodiscard]] OverlayPalette overlayPalette(bool dark, const QColor& accent = {});

// Registers an item's scene bounds, corner radius, and opacity with the
// window's lerp-blur-v1 Wayland compositor blur controller.
class BackdropBlur final : public QQuickItem {
  Q_OBJECT
public:
  explicit BackdropBlur(QQuickItem* parent = nullptr);
  ~BackdropBlur() override;

  [[nodiscard]] static bool protocolAvailable();
  [[nodiscard]] static bool protocolBlendSupported();
  [[nodiscard]] bool isAvailable() const noexcept { return m_available; }
  [[nodiscard]] bool isBlendSupported() const noexcept { return m_blendSupported; }

  [[nodiscard]] bool active() const noexcept { return m_active; }
  void setActive(bool on);

  [[nodiscard]] qreal radius() const noexcept { return m_radius; }
  void setRadius(qreal r);

  [[nodiscard]] QString variant() const { return m_variant; }
  void setVariant(const QString& name);
  [[nodiscard]] quint32 variantCode() const noexcept { return m_variantCode; }

  [[nodiscard]] qreal strength() const noexcept { return m_strength; }
  void setStrength(qreal value);

  [[nodiscard]] qreal blendPrimaryK() const noexcept { return m_blendPrimaryK; }
  void setBlendPrimaryK(qreal value);

  [[nodiscard]] qreal blendGroupK() const noexcept { return m_blendGroupK; }
  void setBlendGroupK(qreal value);

  [[nodiscard]] int order() const noexcept { return m_order; }
  void setOrder(int value);

signals:
  void activeChanged();
  void radiusChanged();
  void variantChanged();
  void strengthChanged();
  void blendPrimaryKChanged();
  void blendGroupKChanged();
  void orderChanged();

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
  void syncRegistration();
  void notifyHostDirty();

  bool m_available = false;
  bool m_blendSupported = false;
  bool m_active = true;
  qreal m_radius = 0.0;
  QString m_variant = QStringLiteral("default");
  quint32 m_variantCode = 0;
  qreal m_strength = 1.0;
  qreal m_blendPrimaryK = 0.0;
  qreal m_blendGroupK = 0.0;
  int m_order = 0;
  QPointer<QQuickWindow> m_registeredWindow;
};

// Configures a BackdropBlur + fallback FlexItem pair cleanly:
// zero extra border/fill when analytical BackdropBlur is active.
void syncGlassSurface(BackdropBlur* backdrop,
                      FlexItem* fallbackBg,
                      const QRectF& rect,
                      qreal radius,
                      const QString& variant,
                      bool glassEnabled,
                      bool reduceTransparency,
                      const OverlayPalette& pal);

// Stateful BackdropBlur + fallback FlexItem controller.
// Caches last committed (rect, radius, variant, analytical) state so
// BackdropBlur::setActive() is never toggled redundantly on hover or content syncs.
class GlassSurface final {
public:
  GlassSurface() = default;

  void attach(QQuickItem* parent,
              const QRectF& localRect,
              qreal radius,
              const QString& variant,
              bool withSolidLayer = false,
              bool withHoverLayer = false);

  void setGeometry(const QRectF& localRect, qreal radius = -1.0);
  void setVariant(const QString& variant);
  void setHovered(bool hovered);

  void sync(bool glassEnabled,
            bool reduceTransparency,
            const OverlayPalette& pal,
            bool solidActive = false,
            const QColor& solidColor = {},
            const QColor& solidHoverColor = {});

  void deactivate();

  [[nodiscard]] BackdropBlur* backdrop() const noexcept { return m_backdrop; }
  [[nodiscard]] FlexItem* fallbackBg() const noexcept { return m_fallbackBg; }
  [[nodiscard]] QRectF rect() const noexcept { return m_rect; }
  [[nodiscard]] qreal radius() const noexcept { return m_radius; }
  [[nodiscard]] bool isHovered() const noexcept { return m_hovered; }

private:
  BackdropBlur* m_backdrop = nullptr;
  FlexItem* m_fallbackBg = nullptr;
  FlexItem* m_solidBg = nullptr;
  FlexItem* m_hoverBg = nullptr;

  QRectF m_rect;
  qreal m_radius = 16.0;
  QString m_variant = QStringLiteral("liquid");
  bool m_hovered = false;

  // Cached analytical submission state to avoid redundant Wayland blur protocol commits.
  bool m_backdropActive = false;
  QRectF m_lastBackdropRect;
  qreal m_lastBackdropRadius = -1.0;
  QString m_lastBackdropVariant;
};

// Self-sizing ZStackItem with an integrated GlassSurface background that automatically
// tracks container geometry changes and keeps children layered above the glass surface.
class GlassContainer final : public ZStackItem {
  Q_OBJECT
public:
  explicit GlassContainer(QQuickItem* parent = nullptr,
                          qreal radius = 16.0,
                          const QString& variant = QStringLiteral("liquid"),
                          bool withSolidLayer = false,
                          bool withHoverLayer = false);

  void setRadius(qreal radius);
  void setVariant(const QString& variant);
  void setHovered(bool hovered);
  void syncGlass(bool glassEnabled,
                 bool reduceTransparency,
                 const OverlayPalette& pal,
                 bool solidActive = false,
                 const QColor& solidColor = {},
                 const QColor& solidHoverColor = {});
  void deactivate();

  [[nodiscard]] GlassSurface& surface() noexcept { return m_surface; }
  [[nodiscard]] const GlassSurface& surface() const noexcept { return m_surface; }

protected:
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
  GlassSurface m_surface;
  qreal m_radius = 16.0;
};

} // namespace lerp::kit
