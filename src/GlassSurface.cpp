#include "lerp/kit/Glass.hpp"
#include "lerp/kit/LerpKit.hpp"

#include <algorithm>
#include <cmath>

namespace lerp::kit {

namespace {

CornerCurve curveForRadius(const QRectF& r, qreal radius) noexcept {
  const qreal minDim = std::min(r.width(), r.height());
  return (minDim > 0.0 && radius >= minDim * 0.48)
      ? CornerCurve::Circular
      : CornerCurve::Continuous;
}

} // namespace

OverlayPalette overlayPalette(bool dark, const QColor& accent) {
  const QColor resolvedAccent = accent.isValid() ? accent : Theme::instance().palette().accent;
  const Palette base = Theme::paletteFor(dark, resolvedAccent);

  OverlayPalette p;
  p.dark = dark;
  p.accent = resolvedAccent;
  p.danger = base.danger;
  p.success = base.success;
  p.fallbackBg = base.surface;
  p.fallbackBg.setAlpha(
      (!BackdropBlur::protocolAvailable() || Theme::instance().reduceTransparency())
          ? 255
          : (dark ? 232 : 238));

  if (dark) {
    p.fg = QColor(255, 255, 255);
    p.fg2 = QColor(255, 255, 255, 168);
    p.fg3 = QColor(255, 255, 255, 102);
    p.tile = QColor(255, 255, 255, 28);
    p.tileBorder = QColor(255, 255, 255, 40);
    p.btnOff = QColor(255, 255, 255, 48);
    p.btnHover = QColor(255, 255, 255, 72);
    p.hover = QColor(255, 255, 255, 34);
    p.sep = QColor(255, 255, 255, 34);
    p.track = QColor(255, 255, 255, 52);
  } else {
    p.fg = base.text;
    p.fg2 = QColor(0, 0, 0, 145);
    p.fg3 = QColor(0, 0, 0, 88);
    p.tile = QColor(255, 255, 255, 128);
    p.tileBorder = QColor(255, 255, 255, 180);
    p.btnOff = QColor(0, 0, 0, 26);
    p.btnHover = QColor(0, 0, 0, 42);
    p.hover = QColor(0, 0, 0, 22);
    p.sep = QColor(0, 0, 0, 30);
    p.track = QColor(0, 0, 0, 32);
  }
  return p;
}

void syncGlassSurface(BackdropBlur* backdrop,
                      FlexItem* fallbackBg,
                      const QRectF& rect,
                      qreal radius,
                      const QString& variant,
                      bool glassEnabled,
                      bool reduceTransparency,
                      const OverlayPalette& pal) {
  const bool analytical = glassEnabled && !reduceTransparency && BackdropBlur::protocolAvailable();
  if (backdrop) {
    const bool needsUpdate = backdrop->variant() != variant
        || std::abs(backdrop->radius() - radius) > 0.01
        || backdrop->position() != rect.topLeft()
        || backdrop->size() != rect.size()
        || backdrop->isVisible() != analytical
        || backdrop->active() != analytical;
    if (needsUpdate) {
      backdrop->setVariant(variant);
      backdrop->setRadius(radius);
      backdrop->setPosition(rect.topLeft());
      backdrop->setSize(rect.size());
      backdrop->setVisible(analytical);
      backdrop->setActive(analytical);
    }
  }
  if (fallbackBg) {
    fallbackBg->setVisible(!analytical);
    if (!analytical) {
      fallbackBg->setPosition(rect.topLeft());
      fallbackBg->setSize(rect.size());
      fallbackBg->setCornerCurve(curveForRadius(rect, radius));
      fallbackBg->setCustomBackground(pal.fallbackBg, radius);
      fallbackBg->setCustomBorder(pal.tileBorder, Tokens::Border::Hairline);
    }
  }
}

void GlassSurface::attach(QQuickItem* parent,
                          const QRectF& localRect,
                          qreal radius,
                          const QString& variant,
                          bool withSolidLayer,
                          bool withHoverLayer) {
  m_rect = localRect;
  m_radius = radius;
  m_variant = variant;
  m_backdropActive = false;
  m_lastBackdropRect = {};
  m_lastBackdropRadius = -1.0;
  m_lastBackdropVariant.clear();

  const auto curve = curveForRadius(localRect, radius);

  m_backdrop = new BackdropBlur(parent);
  m_backdrop->setZ(0.0);
  m_backdrop->setPosition(localRect.topLeft());
  m_backdrop->setSize(localRect.size());
  m_backdrop->setRadius(radius);
  m_backdrop->setVariant(variant);

  auto makeLayer = [&](qreal z) {
    auto* layer = new FlexItem(FlexDirection::Column, parent);
    layer->setCornerCurve(curve);
    layer->setZ(z);
    layer->setPosition(localRect.topLeft());
    layer->setSize(localRect.size());
    layer->setVisible(false);
    return layer;
  };

  m_fallbackBg = makeLayer(0.1);
  if (withSolidLayer) m_solidBg = makeLayer(0.5);
  if (withHoverLayer) m_hoverBg = makeLayer(1.0);
}

void GlassSurface::setGeometry(const QRectF& localRect, qreal radius) {
  m_rect = localRect;
  if (radius >= 0.0)
    m_radius = radius;
  const auto curve = curveForRadius(m_rect, m_radius);

  if (m_backdrop) {
    m_backdrop->setPosition(m_rect.topLeft());
    m_backdrop->setSize(m_rect.size());
    m_backdrop->setRadius(m_radius);
    m_lastBackdropRect = m_rect;
    m_lastBackdropRadius = m_radius;
  }
  for (FlexItem* layer : {m_fallbackBg, m_solidBg, m_hoverBg}) {
    if (!layer) continue;
    layer->setPosition(m_rect.topLeft());
    layer->setSize(m_rect.size());
    layer->setCornerCurve(curve);
    layer->setRadius(m_radius);
  }
}

void GlassSurface::setVariant(const QString& variant) {
  if (m_variant == variant)
    return;
  m_variant = variant;
  if (m_backdrop)
    m_backdrop->setVariant(m_variant);
  m_lastBackdropVariant.clear();
}

void GlassSurface::setHovered(bool hovered) {
  m_hovered = hovered;
}

void GlassSurface::sync(bool glassEnabled,
                        bool reduceTransparency,
                        const OverlayPalette& pal,
                        bool solidActive,
                        const QColor& solidColor,
                        const QColor& solidHoverColor) {
  if (solidActive && m_solidBg) {
    deactivate();
    if (m_fallbackBg)
      m_fallbackBg->setVisible(false);
    m_solidBg->setVisible(true);
    m_solidBg->setCustomBackground(
        m_hovered && solidHoverColor.isValid() ? solidHoverColor : solidColor, m_radius);
    if (m_hoverBg)
      m_hoverBg->setVisible(false);
    return;
  }

  if (m_solidBg)
    m_solidBg->setVisible(false);

  const bool analytical = glassEnabled && !reduceTransparency && BackdropBlur::protocolAvailable();
  if (m_backdrop) {
    if (analytical) {
      const bool geomChanged = !m_backdropActive
          || m_lastBackdropRect != m_rect
          || std::abs(m_lastBackdropRadius - m_radius) > 0.01
          || m_lastBackdropVariant != m_variant;
      if (geomChanged) {
        m_backdrop->setPosition(m_rect.topLeft());
        m_backdrop->setSize(m_rect.size());
        m_backdrop->setRadius(m_radius);
        m_backdrop->setVariant(m_variant);
        m_backdrop->setVisible(true);
        m_backdrop->setActive(true);
        m_backdropActive = true;
        m_lastBackdropRect = m_rect;
        m_lastBackdropRadius = m_radius;
        m_lastBackdropVariant = m_variant;
      }
    } else {
      deactivate();
    }
  }

  if (m_fallbackBg) {
    m_fallbackBg->setPosition(m_rect.topLeft());
    m_fallbackBg->setSize(m_rect.size());
    if (analytical) {
      m_fallbackBg->setVisible(false);
    } else {
      m_fallbackBg->setVisible(true);
      m_fallbackBg->setCornerCurve(curveForRadius(m_rect, m_radius));
      m_fallbackBg->setCustomBackground(pal.fallbackBg, m_radius);
      m_fallbackBg->setCustomBorder(pal.tileBorder, Tokens::Border::Hairline);
    }
  }

  if (m_hoverBg) {
    m_hoverBg->setVisible(m_hovered);
    if (m_hovered) {
      m_hoverBg->setCustomBackground(pal.hover, m_radius);
    }
  }
}

void GlassSurface::deactivate() {
  if (m_backdrop && (m_backdropActive || m_backdrop->isVisible())) {
    m_backdrop->setActive(false);
    m_backdrop->setVisible(false);
  }
  m_backdropActive = false;
}

GlassContainer::GlassContainer(QQuickItem* parent,
                               qreal radius,
                               const QString& variant,
                               bool withSolidLayer,
                               bool withHoverLayer)
    : ZStackItem(parent)
    , m_radius(radius) {
  m_surface.attach(this, QRectF(0.0, 0.0, 0.0, 0.0), radius, variant, withSolidLayer, withHoverLayer);
}

void GlassContainer::setRadius(qreal radius) {
  m_radius = radius;
  m_surface.setGeometry(QRectF(0.0, 0.0, width(), height()), m_radius);
}

void GlassContainer::setVariant(const QString& variant) {
  m_surface.setVariant(variant);
}

void GlassContainer::setHovered(bool hovered) {
  m_surface.setHovered(hovered);
}

void GlassContainer::syncGlass(bool glassEnabled,
                               bool reduceTransparency,
                               const OverlayPalette& pal,
                               bool solidActive,
                               const QColor& solidColor,
                               const QColor& solidHoverColor) {
  m_surface.sync(glassEnabled, reduceTransparency, pal, solidActive, solidColor, solidHoverColor);
}

void GlassContainer::deactivate() {
  m_surface.deactivate();
}

void GlassContainer::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
  ZStackItem::geometryChange(newGeometry, oldGeometry);
  if (newGeometry.size() != oldGeometry.size()) {
    m_surface.setGeometry(QRectF(0.0, 0.0, newGeometry.width(), newGeometry.height()), m_radius);
  }
}

} // namespace lerp::kit
