// LerpKit Core Controls: Button, Segmented, TextField, UsageBar, Sparkline.
#include "lerp/kit/LerpKit.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include <QFont>
#include <QImage>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QSGImageNode>
#include <QSGTexture>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

using detail::applyFontFamily;
using detail::asCRect;
using detail::asMouse;
using detail::asRect;
using detail::asText;
using detail::asTextInput;
using detail::shiftLum;

// Button (Text + Crisp Lucide Icon + Enabled/Active/Danger)
Button::Button(QQuickItem* parent)
    : QQuickItem(parent) {
  setActiveFocusOnTab(true);
  auto* bg = new detail::ContinuousRect(this);
  bg->setColor(Qt::transparent);
  bg->setRadius(Tokens::Radius::Lg);
  m_bgRect = bg;

  auto* txt = new detail::TextItem(this);
  txt->setFont(Theme::instance().uiFont(Tokens::Type::Body, QFont::Medium));
  txt->setHAlign(Qt::AlignHCenter);
  txt->setVAlign(Qt::AlignVCenter);
  m_textItem = txt;

  auto* ma = new detail::PointerArea(this);
  ma->setHoverEnabled(true);
  ma->setCursorShape(Qt::PointingHandCursor);
  m_mouseArea = ma;

  setTransformOrigin(QQuickItem::Center);
  connect(ma, &detail::PointerArea::hoveredChanged, this, [this]() {
    m_hovered = asMouse(m_mouseArea)->hovered();
    if (!m_hovered && m_glassBg) {
      m_glassBg->setPointerPosition(QPointF(), false);
    }
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::positionChanged, this, [this](QPointF pos, Qt::MouseButtons, Qt::KeyboardModifiers) {
    if (m_glassBg && m_glassStyle != GlassStyle::None) {
      m_glassBg->setPointerPosition(pos, m_hovered);
    }
  });
  connect(ma, &detail::PointerArea::pressedChanged, this, [this]() {
    m_pressed = asMouse(m_mouseArea)->isPressed();
    if (m_enabled && isVisible() && window()) {
      const qreal target = m_pressed ? 0.96 : 1.0;
      QPointer<Button> self(this);
      detail::animateScalar(this, "btn_press", scale(), target, 90, QEasingCurve::OutCubic,
                            [self](qreal s) { if (self) self->setScale(s); });
    } else {
      setScale(1.0);
    }
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::clicked, this, [this](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) {
    if (m_enabled && m_onClick) m_onClick();
  });
  connect(this, &QQuickItem::activeFocusChanged, this, [this](bool focused) {
    m_focused = focused;
    syncVisuals();
  });
  connect(&Theme::instance(), &Theme::changed, this, &Button::syncVisuals);
  detail::watchWindowActive(this, [this](bool) {
    if (m_variant == ButtonVariant::Primary) syncVisuals();
  });

  setImplicitHeight(Tokens::ControlSize::Lg);
  setImplicitWidth(64.0);
  syncVisuals();
}

void Button::setText(const QString& text) {
  if (m_text == text) return;
  m_text = text;
  auto* t = asText(m_textItem);
  t->setText(text);
  if (m_fixedWidth <= 0.0) {
    const qreal iconPad = (m_icon != IconId::None) ? (m_iconSize + 6.0) : 0.0;
    setImplicitWidth(std::max<qreal>(32.0, t->implicitWidth() + iconPad + 24.0));
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  }
  layoutContent();
}

void Button::setIcon(IconId id) {
  if (m_icon == id) return;
  m_icon = id;
  if (id != IconId::None && !m_iconItem) {
    m_iconItem = new Icon(this);
    m_iconItem->setSize(m_iconSize);
  }
  if (m_iconItem) {
    m_iconItem->setIcon(id);
    m_iconItem->setVisible(id != IconId::None);
  }
  if (m_fixedWidth <= 0.0) {
    auto* t = asText(m_textItem);
    const qreal iconPad = (m_icon != IconId::None) ? (m_iconSize + (m_text.isEmpty() ? 0.0 : 6.0)) : 0.0;
    const qreal textW = m_text.isEmpty() ? 0.0 : t->implicitWidth();
    setImplicitWidth(std::max<qreal>(32.0, textW + iconPad + 24.0));
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  }
  syncVisuals();
  layoutContent();
}

void Button::setIconSize(qreal px) {
  m_iconSize = px;
  if (m_iconItem) m_iconItem->setSize(px);
  if (m_fixedWidth <= 0.0 && m_icon != IconId::None) {
    auto* t = asText(m_textItem);
    const qreal iconPad = m_iconSize + (m_text.isEmpty() ? 0.0 : 6.0);
    const qreal textW = m_text.isEmpty() ? 0.0 : t->implicitWidth();
    setImplicitWidth(std::max<qreal>(32.0, textW + iconPad + 24.0));
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  }
  layoutContent();
}

void Button::setFontSize(int px) {
  auto* t = asText(m_textItem);
  QFont f = t->font();
  f.setPixelSize(px);
  t->setFont(f);
  if (m_fixedWidth <= 0.0 && !m_text.isEmpty()) {
    const qreal iconPad = (m_icon != IconId::None) ? (m_iconSize + 6.0) : 0.0;
    setImplicitWidth(std::max<qreal>(32.0, t->implicitWidth() + iconPad + 24.0));
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  }
  layoutContent();
}

void Button::setFontWeight(QFont::Weight weight) {
  auto* t = asText(m_textItem);
  QFont f = t->font();
  if (f.weight() == weight) return;
  f.setWeight(weight);
  t->setFont(f);
  if (m_fixedWidth <= 0.0 && !m_text.isEmpty()) {
    const qreal iconPad = (m_icon != IconId::None) ? (m_iconSize + 6.0) : 0.0;
    setImplicitWidth(std::max<qreal>(32.0, t->implicitWidth() + iconPad + 24.0));
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  }
}

void Button::setTextAlign(TextAlign align) {
  if (m_textAlign == align) return;
  m_textAlign = align;
  layoutContent();
}

void Button::setVariant(ButtonVariant variant) {
  if (m_variant == variant) return;
  m_variant = variant;
  syncVisuals();
}

void Button::setRadius(qreal r) {
  m_circular = false;
  asCRect(m_bgRect)->setRadius(r);
  if (m_glassBg) m_glassBg->setCornerRadius(r);
}

void Button::setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft) {
  m_circular = false;
  asCRect(m_bgRect)->setCornerRadii(topLeft, topRight, bottomRight, bottomLeft);
  if (m_glassBg) m_glassBg->setCornerRadii(topLeft, topRight, bottomRight, bottomLeft);
}

void Button::setCornerCurve(CornerCurve curve) {
  asCRect(m_bgRect)->setCornerCurve(curve);
  if (m_glassBg) m_glassBg->setCornerCurve(curve);
}

void Button::setCircular(bool circular) {
  if (m_circular == circular) return;
  m_circular = circular;
  asCRect(m_bgRect)->setCornerCurve(circular ? CornerCurve::Circular : CornerCurve::Continuous);
  if (m_glassBg) m_glassBg->setCornerCurve(circular ? CornerCurve::Circular : CornerCurve::Continuous);
  layoutContent();
}

void Button::ensureGlassBg() {
  if (!m_glassBg) {
    auto* g = new LiquidGlassSurface(this);
    g->setZ(-1);
    auto* r = asCRect(m_bgRect);
    g->setCornerCurve(m_circular ? CornerCurve::Circular : r->cornerCurve());
    g->setCornerRadius(m_circular ? std::min(width(), height()) * 0.5 : r->radius());
    if (width() > 0 || height() > 0) {
      g->setSize(QSizeF(width(), height()));
    }
    g->setVisible(m_glassStyle != GlassStyle::None);
    m_glassBg = g;
  }
}

void Button::setGlass(GlassStyle style) {
  m_glassStyle = style;
  m_glassCustomConfig = false;
  if (style == GlassStyle::None) {
    if (m_glassBg) m_glassBg->setStyle(GlassStyle::None);
    m_bgRect->setVisible(true);
    syncVisuals();
    return;
  }
  ensureGlassBg();
  m_glassBg->setStyle(style);
  layoutContent();
  syncVisuals();
}

void Button::setGlassConfig(const LiquidGlassConfig& cfg) {
  m_glassStyle = cfg.enabled ? cfg.style : GlassStyle::None;
  m_glassCustomConfig = cfg.enabled;
  if (!cfg.enabled) {
    if (m_glassBg) m_glassBg->setStyle(GlassStyle::None);
    m_bgRect->setVisible(true);
    syncVisuals();
    return;
  }
  ensureGlassBg();
  m_glassBg->setConfig(cfg);
  layoutContent();
  syncVisuals();
}

void Button::setGlassBackdrop(QQuickItem* backdrop) {
  if (!backdrop && !m_glassBg) return;
  ensureGlassBg();
  m_glassBg->setBackdropSource(backdrop);
}

void Button::setBorderRole(ColorRole role, qreal width) {
  m_borderRole = role;
  m_borderWidth = width;
  syncVisuals();
}

void Button::setCustomColors(const QColor& bg, const QColor& fg) {
  m_customBg = bg;
  m_customFg = fg;
  syncVisuals();
}

void Button::setControlHeight(qreal h) {
  setImplicitHeight(h);
  setHeight(h);
}

void Button::setFixedWidth(qreal w) {
  m_fixedWidth = w;
  setImplicitWidth(w);
  setWidth(w);
}

void Button::setEnabled(bool enabled) {
  if (m_enabled == enabled) return;
  m_enabled = enabled;
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  setActiveFocusOnTab(enabled);
  auto* ma = asMouse(m_mouseArea);
  ma->setEnabled(enabled);
  ma->setCursorShape(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
  if (!enabled) {
    m_hovered = false;
    m_pressed = false;
  }
  syncVisuals();
}

void Button::setActive(bool active) {
  if (m_active == active) return;
  m_active = active;
  syncVisuals();
}

void Button::setVisibleInLayout(bool v) {
  detail::setExplicitVisibleHint(this, v);
  if (isVisible() == v) {
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
    return;
  }
  setVisible(v);
  if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
}

void Button::setOnClick(std::function<void()> cb) { m_onClick = std::move(cb); }

void Button::syncVisuals() {
  ColorRole bgRole = ColorRole::Surface;
  ColorRole fgRole = ColorRole::Text;
  switch (m_variant) {
  case ButtonVariant::Digit:
    bgRole = ColorRole::Surface;
    fgRole = ColorRole::Text;
    break;
  case ButtonVariant::Utility:
    bgRole = ColorRole::SurfaceHigh;
    fgRole = ColorRole::Text;
    break;
  case ButtonVariant::Operator:
    bgRole = ColorRole::SurfaceHighest;
    fgRole = ColorRole::Text;
    break;
  case ButtonVariant::Subtle:
    bgRole = m_active ? ColorRole::SurfaceHigh : ColorRole::SurfaceLow;
    fgRole = m_active ? ColorRole::Text : ColorRole::TextMuted;
    break;
  case ButtonVariant::Primary:
    if (!detail::isItemWindowActive(this)) {
      bgRole = ColorRole::SurfaceHigh;
      fgRole = ColorRole::TextSecondary;
    } else {
      bgRole = m_active ? ColorRole::Text : ColorRole::Accent;
      fgRole = m_active ? ColorRole::Accent : ColorRole::AccentText;
    }
    break;
  case ButtonVariant::Danger:
    bgRole = ColorRole::DangerSoft;
    fgRole = ColorRole::Danger;
    break;
  case ButtonVariant::Ghost:
    bgRole = m_active ? ColorRole::SurfaceHigh : ColorRole::Transparent;
    fgRole = m_active ? ColorRole::Text : ColorRole::TextMuted;
    break;
  case ButtonVariant::Outline:
    bgRole = m_active ? ColorRole::SurfaceHigh : ColorRole::Transparent;
    fgRole = ColorRole::Text;
    break;
  }

  QColor baseBg = m_customBg.isValid() ? m_customBg : resolveColor(bgRole);
  if (!m_customBg.isValid() && m_glassBg && m_glassStyle == GlassStyle::Tinted && Theme::instance().isDark()) {
    switch (m_variant) {
    case ButtonVariant::Digit:    baseBg = shiftLum(baseBg, 230); break;
    case ButtonVariant::Operator: baseBg = shiftLum(baseBg, 220); break;
    case ButtonVariant::Subtle:   if (!m_active) baseBg = shiftLum(baseBg, 180); break;
    default: break;
    }
  }
  QColor bg = baseBg;
  if (m_enabled) {
    if (m_pressed) bg = shiftLum(bg, 128);
    else if (m_hovered) bg = shiftLum(bg, 114);
  }
  const ColorRole effFg =
      (m_enabled && m_hovered && (m_variant == ButtonVariant::Ghost || m_variant == ButtonVariant::Subtle))
          ? ColorRole::Text
          : fgRole;
  const QColor fgColor = m_customFg.isValid() ? m_customFg : resolveColor(effFg);

  auto* r = asCRect(m_bgRect);
  if (m_glassBg && m_glassStyle != GlassStyle::None) {
    m_glassBg->setVisible(true);
    detail::stopTaggedAnim(this, "btn_bg");
    r->setColor(Qt::transparent);
    if (m_focused && m_enabled) {
      m_bgRect->setVisible(true);
      r->setBorderColor(resolveColor(ColorRole::FocusRing));
      r->setBorderWidth(Tokens::Border::Focus);
    } else {
      m_bgRect->setVisible(false);
      r->setBorderWidth(0.0);
    }
    if (m_customBg.isValid() || bgRole != ColorRole::Transparent) {
      m_glassBg->setTintColor(baseBg);
    } else if (!m_glassCustomConfig) {
      m_glassBg->setTintColor(QColor());
    }
    const qreal targetHover = (m_enabled && m_hovered) ? 1.0 : 0.0;
    const qreal targetPress = (m_enabled && m_pressed) ? 1.0 : 0.0;
    if (window() && isVisible() && width() > 0.0 && height() > 0.0) {
      QPointer<LiquidGlassSurface> gGuard(m_glassBg);
      detail::animateScalar(this, "btn_glass_hover", m_glassBg->hoverFactor(), targetHover, 95,
                            QEasingCurve::OutCubic, [gGuard](qreal v) {
                              if (gGuard) gGuard->setHoverFactor(v);
                            });
      detail::animateScalar(this, "btn_glass_press", m_glassBg->pressFactor(), targetPress, 80,
                            QEasingCurve::OutCubic, [gGuard](qreal v) {
                              if (gGuard) gGuard->setPressFactor(v);
                            });
    } else {
      detail::stopTaggedAnim(this, "btn_glass_hover");
      detail::stopTaggedAnim(this, "btn_glass_press");
      m_glassBg->setHoverFactor(targetHover);
      m_glassBg->setPressFactor(targetPress);
    }
  } else {
    m_bgRect->setVisible(true);
    if (window() && isVisible() && width() > 0.0 && height() > 0.0 && r->color().isValid() && r->color() != bg) {
      QPointer<QQuickItem> rGuard(m_bgRect);
      detail::animateColor(this, "btn_bg", r->color(), bg, 100, [rGuard](const QColor& c) {
        if (rGuard) asCRect(rGuard.data())->setColor(c);
      });
    } else {
      detail::stopTaggedAnim(this, "btn_bg");
      r->setColor(bg);
    }
    if (m_focused && m_enabled) {
      r->setBorderColor(resolveColor(ColorRole::FocusRing));
      r->setBorderWidth(Tokens::Border::Focus);
    } else if (m_borderWidth > 0.0 && m_borderRole != ColorRole::Transparent) {
      r->setBorderColor(resolveColor(m_borderRole));
      r->setBorderWidth(m_borderWidth);
    } else if (m_variant == ButtonVariant::Outline) {
      r->setBorderColor(resolveColor(ColorRole::Border));
      r->setBorderWidth(Tokens::Border::Hairline);
    } else {
      r->setBorderWidth(0.0);
    }
  }
  auto* txt = asText(m_textItem);
  txt->setColor(fgColor);
  applyFontFamily(txt, Theme::instance().fontFamily());
  if (m_iconItem) {
    if (m_customFg.isValid()) m_iconItem->setCustomColor(fgColor);
    else m_iconItem->setColorRole(effFg);
  }
}

void Button::keyPressEvent(QKeyEvent* ev) {
  if (m_enabled && ev && (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter || ev->key() == Qt::Key_Space)) {
    if (m_onClick) m_onClick();
    ev->accept();
    return;
  }
  QQuickItem::keyPressEvent(ev);
}

void Button::layoutContent() {
  const qreal w = width();
  const qreal h = height();
  m_bgRect->setSize(QSizeF(w, h));
  if (m_circular) {
    asCRect(m_bgRect)->setCornerCurve(CornerCurve::Circular);
    asCRect(m_bgRect)->setRadius(std::min(w, h) * 0.5);
  }
  if (m_glassBg) {
    m_glassBg->setSize(QSizeF(w, h));
    if (m_circular) {
      m_glassBg->setCornerCurve(CornerCurve::Circular);
      m_glassBg->setCornerRadius(std::min(w, h) * 0.5);
    }
  }
  m_mouseArea->setSize(QSizeF(w, h));

  const bool hasIcon = (m_icon != IconId::None && m_iconItem != nullptr);
  const bool hasText = !m_text.isEmpty();

  if (hasIcon && hasText) {
    const qreal tw = asText(m_textItem)->implicitWidth();
    constexpr qreal gap = 8.0;
    constexpr qreal hPad = 10.0;
    const qreal total = m_iconSize + gap + tw;
    qreal x0 = std::max<qreal>(hPad, (w - total) * 0.5);
    if (m_textAlign == TextAlign::Start) x0 = hPad;
    else if (m_textAlign == TextAlign::End) x0 = std::max<qreal>(hPad, w - total - hPad);
    m_iconItem->setPosition(QPointF(std::round(x0), std::round((h - m_iconSize) * 0.5)));
    m_iconItem->setSize(m_iconSize);
    m_textItem->setPosition(QPointF(std::round(x0 + m_iconSize + gap), 0.0));
    m_textItem->setSize(QSizeF(std::max<qreal>(0.0, w - (x0 + m_iconSize + gap) - hPad), h));
    asText(m_textItem)->setHAlign(Qt::AlignLeft);
  } else if (hasIcon) {
    m_iconItem->setX(std::round((w - m_iconSize) * 0.5));
    m_iconItem->setY(std::round((h - m_iconSize) * 0.5));
    m_iconItem->setWidth(m_iconSize);
    m_iconItem->setHeight(m_iconSize);
    m_textItem->setVisible(false);
    return;
  } else {
    constexpr qreal hPad = 10.0;
    if (m_textAlign == TextAlign::Start) {
      m_textItem->setX(hPad);
      m_textItem->setWidth(std::max<qreal>(0.0, w - hPad * 2.0));
      asText(m_textItem)->setHAlign(Qt::AlignLeft);
    } else if (m_textAlign == TextAlign::End) {
      m_textItem->setX(hPad);
      m_textItem->setWidth(std::max<qreal>(0.0, w - hPad * 2.0));
      asText(m_textItem)->setHAlign(Qt::AlignRight);
    } else {
      m_textItem->setX(0);
      m_textItem->setWidth(w);
      asText(m_textItem)->setHAlign(Qt::AlignHCenter);
    }
    m_textItem->setY(0);
    m_textItem->setHeight(h);
  }
  m_textItem->setVisible(hasText);
}

void Button::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutContent();
}

// Segmented
Segmented::Segmented(QQuickItem* parent)
    : QQuickItem(parent) {
  auto* track = new detail::ContinuousRect(this);
  track->setRadius(Tokens::Radius::Lg);
  m_track = track;

  auto* pill = new detail::ContinuousRect(this);
  pill->setRadius(Tokens::Radius::concentric(Tokens::Radius::Lg, 3.0));
  m_pill = pill;

  setImplicitHeight(34.0);
  connect(&Theme::instance(), &Theme::changed, this, &Segmented::syncVisuals);
  syncVisuals();
}

void Segmented::setOptions(const std::vector<QString>& labels) {
  for (const SegBtn& s : m_segs) {
    s.label->setVisible(false);
    s.label->setParentItem(nullptr);
    s.label->deleteLater();
    s.mouse->setVisible(false);
    s.mouse->setParentItem(nullptr);
    s.mouse->deleteLater();
  }
  m_segs.clear();

  qreal maxSegW = 42.0;
  for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
    auto* txt = new detail::TextItem(this);
    txt->setText(labels[static_cast<std::size_t>(i)]);
    txt->setFont(Theme::instance().uiFont(Tokens::Type::Label, QFont::Medium));
    txt->setHAlign(Qt::AlignHCenter);
    txt->setVAlign(Qt::AlignVCenter);
    txt->setZ(2);
    maxSegW = std::max<qreal>(maxSegW, txt->implicitWidth() + 22.0);

    auto* ma = new detail::PointerArea(this);
    ma->setCursorShape(Qt::PointingHandCursor);
    ma->setZ(3);
    connect(ma, &detail::PointerArea::clicked, this, [this, i](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) {
      if (m_selected == i) return;
      setSelectedIndex(i);
      if (m_onChanged) m_onChanged(i);
    });
    m_segs.push_back(SegBtn{txt, ma});
  }
  const qreal totalW = std::max<qreal>(80.0, maxSegW * static_cast<qreal>(labels.size()) + 6.0);
  setImplicitWidth(totalW);
  if (width() <= 0.0) setWidth(totalW);
  if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  m_selected = std::clamp(m_selected, 0, std::max(0, static_cast<int>(m_segs.size()) - 1));
  layoutSegments();
  syncVisuals();
}

void Segmented::setSelectedIndex(int index) {
  if (m_segs.empty()) return;
  const int clamped = std::clamp(index, 0, static_cast<int>(m_segs.size()) - 1);
  if (m_selected == clamped) return;
  m_selected = clamped;
  if (isVisible() && width() > 6.0) {
    constexpr qreal pad = 3.0;
    const qreal segW = (width() - pad * 2.0) / static_cast<qreal>(m_segs.size());
    const qreal targetX = pad + segW * m_selected;
    QPointer<QQuickItem> pillGuard(m_pill);
    detail::animateScalar(this, "seg_pill", m_pill->x(), targetX, 175, QEasingCurve::OutCubic,
                          [pillGuard](qreal x) { if (pillGuard) pillGuard->setX(x); });
  } else {
    detail::stopTaggedAnim(this, "seg_pill");
    layoutSegments();
  }
  syncVisuals();
}

void Segmented::setControlHeight(qreal h) {
  setImplicitHeight(h);
  setHeight(h);
}

void Segmented::setOnChanged(std::function<void(int)> cb) { m_onChanged = std::move(cb); }

void Segmented::syncVisuals() {
  const bool dark = Theme::instance().isDark();
  asCRect(m_track)->setColor(resolveColor(ColorRole::SurfaceLow));
  asCRect(m_pill)->setColor(resolveColor(dark ? ColorRole::SurfaceHigh : ColorRole::PopoverBg));
  const QString& fam = Theme::instance().fontFamily();
  for (int i = 0; i < static_cast<int>(m_segs.size()); ++i) {
    auto* lbl = asText(m_segs[static_cast<std::size_t>(i)].label);
    lbl->setColor(resolveColor(i == m_selected ? ColorRole::Text : ColorRole::TextMuted));
    applyFontFamily(lbl, fam);
  }
}

void Segmented::layoutSegments() {
  m_track->setWidth(width());
  m_track->setHeight(height());
  if (m_segs.empty() || width() <= 6.0) return;

  constexpr qreal pad = 3.0;
  const qreal segW = (width() - pad * 2.0) / static_cast<qreal>(m_segs.size());
  const qreal segH = std::max<qreal>(0.0, height() - pad * 2.0);
  m_pill->setX(pad + segW * m_selected);
  m_pill->setY(pad);
  m_pill->setWidth(segW);
  m_pill->setHeight(segH);
  m_pill->setZ(1);

  for (int i = 0; i < static_cast<int>(m_segs.size()); ++i) {
    auto& s = m_segs[static_cast<std::size_t>(i)];
    s.label->setX(pad + segW * i);
    s.label->setY(pad);
    s.label->setWidth(segW);
    s.label->setHeight(segH);
    s.mouse->setX(pad + segW * i);
    s.mouse->setY(pad);
    s.mouse->setWidth(segW);
    s.mouse->setHeight(segH);
  }
}

void Segmented::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  detail::stopTaggedAnim(this, "seg_pill");
  layoutSegments();
}

// TextField
TextField::TextField(QQuickItem* parent)
    : QQuickItem(parent) {
  auto* bg = new detail::ContinuousRect(this);
  bg->setRadius(Tokens::Radius::Lg);
  m_bgRect = bg;

  m_leadingIcon = new Icon(this);
  m_leadingIcon->setSize(14.0);
  m_leadingIcon->setColorRole(ColorRole::TextMuted);
  m_leadingIcon->setVisible(false);

  auto* ph = new detail::TextItem(this);
  const QFont f = Theme::instance().uiFont(Tokens::Type::BodySm);
  ph->setFont(f);
  ph->setVAlign(Qt::AlignVCenter);
  ph->setElideMode(Qt::ElideRight);
  m_placeholder = ph;

  auto* clickFocus = new detail::PointerArea(this);
  clickFocus->setZ(-1);
  clickFocus->setCursorShape(Qt::IBeamCursor);
  connect(clickFocus, &detail::PointerArea::pressed, this, [this](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) { focusInput(); });
  m_clickFocus = clickFocus;

  auto* inp = new detail::TextInputItem(this);
  inp->setFont(f);
  inp->setVAlign(Qt::AlignVCenter);
  inp->setClip(true);
  inp->setSelectByMouse(true);
  inp->setFocusOnPress(true);
  inp->setActiveFocusOnTab(true);
  inp->setAutoScroll(true);
  m_input = inp;

  m_clearBtn = new Button(this);
  m_clearBtn->setIcon(IconId::X);
  m_clearBtn->setIconSize(12.0);
  m_clearBtn->setVariant(ButtonVariant::Ghost);
  m_clearBtn->setCircular(true);
  m_clearBtn->setControlHeight(22.0);
  m_clearBtn->setFixedWidth(22.0);
  m_clearBtn->setVisible(false);
  m_clearBtn->setOnClick([this]() { clear(); });

  auto syncPlaceholderAndClear = [this]() {
    auto* input = asTextInput(m_input);
    const QString t = input->text();
    m_placeholder->setVisible(t.isEmpty() && !input->hasPreedit());
    m_clearBtn->setVisible(!t.isEmpty());
  };
  connect(inp, &detail::TextInputItem::textChanged, this, [this, syncPlaceholderAndClear]() {
    syncPlaceholderAndClear();
    if (m_onTextChanged) m_onTextChanged(asTextInput(m_input)->text());
  });
  connect(inp, &detail::TextInputItem::preeditChanged, this, syncPlaceholderAndClear);
  connect(inp, &detail::TextInputItem::accepted, this, [this]() {
    if (m_onAccepted) m_onAccepted();
  });
  connect(inp, &QQuickItem::activeFocusChanged, this, [this](bool focused) {
    m_focused = focused;
    syncVisuals();
  });
  connect(&Theme::instance(), &Theme::changed, this, &TextField::syncVisuals);
  detail::watchWindowActive(this, [this](bool) { syncVisuals(); });

  setImplicitHeight(34.0);
  setImplicitWidth(200.0);
  syncVisuals();
}

void TextField::setText(const QString& text) {
  auto* inp = asTextInput(m_input);
  if (inp->text() == text) return;
  inp->setText(text);
}

QString TextField::text() const { return asTextInput(m_input)->text(); }

void TextField::setPlaceholder(const QString& placeholder) {
  asText(m_placeholder)->setText(placeholder);
}

void TextField::setPasswordMode(bool password) {
  asTextInput(m_input)->setEchoMode(password ? detail::TextInputItem::Password : detail::TextInputItem::Normal);
}

void TextField::setLeadingIcon(IconId id) {
  m_leadingIcon->setIcon(id);
  m_leadingIcon->setVisible(id != IconId::None);
  layoutParts();
}

void TextField::setRadius(qreal r) {
  asCRect(m_bgRect)->setRadius(r);
}

void TextField::setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft) {
  asCRect(m_bgRect)->setCornerRadii(topLeft, topRight, bottomRight, bottomLeft);
}

void TextField::setCornerCurve(CornerCurve curve) {
  asCRect(m_bgRect)->setCornerCurve(curve);
}

void TextField::setControlHeight(qreal h) {
  setImplicitHeight(h);
  setHeight(h);
}

void TextField::setFixedWidth(qreal w) {
  setImplicitWidth(w);
  setWidth(w);
}

void TextField::setBorderless(bool borderless) {
  if (m_borderless == borderless) return;
  m_borderless = borderless;
  syncVisuals();
  layoutParts();
}

void TextField::setFontSize(int px) {
  const int clamped = std::max(8, px);
  auto* inp = asTextInput(m_input);
  QFont f = inp->font();
  f.setPixelSize(clamped);
  inp->setFont(f);
  auto* ph = asText(m_placeholder);
  QFont pf = ph->font();
  pf.setPixelSize(clamped);
  ph->setFont(pf);
}

void TextField::setCustomTextColor(const QColor& color) {
  m_customTextColor = color;
  syncVisuals();
}

void TextField::setCustomPlaceholderColor(const QColor& color) {
  m_customPlaceholderColor = color;
  syncVisuals();
}

void TextField::focusInput() { asTextInput(m_input)->forceActiveFocus(); }
void TextField::clearFocus() { asTextInput(m_input)->setFocus(false); }
void TextField::selectRange(int start, int end) {
  auto* inp = asTextInput(m_input);
  const int len = static_cast<int>(inp->text().size());
  inp->select(std::clamp(start, 0, len), std::clamp(end, 0, len));
}
void TextField::selectAll() { asTextInput(m_input)->selectAll(); }
void TextField::setCursorPosition(int pos) {
  auto* inp = asTextInput(m_input);
  inp->setCursorPosition(std::clamp(pos, 0, static_cast<int>(inp->text().size())));
}
void TextField::clear() { asTextInput(m_input)->clear(); }
void TextField::setOnTextChanged(std::function<void(const QString&)> cb) { m_onTextChanged = std::move(cb); }
void TextField::setOnAccepted(std::function<void()> cb) { m_onAccepted = std::move(cb); }
void TextField::setOnKeyPressed(std::function<bool(int, Qt::KeyboardModifiers)> cb) { m_onKeyPressed = std::move(cb); }
bool TextField::dispatchKeyPress(int key, Qt::KeyboardModifiers mods) {
  return m_onKeyPressed ? m_onKeyPressed(key, mods) : false;
}

void TextField::syncVisuals() {
  auto* bg = asCRect(m_bgRect);
  const bool winActive = detail::isItemWindowActive(this);
  if (m_borderless) {
    bg->setColor(Qt::transparent);
    bg->setBorderWidth(0.0);
  } else {
    bg->setColor(resolveColor(ColorRole::SurfaceHigh));
    bg->setBorderColor(resolveColor(ColorRole::FocusRing));
    bg->setBorderWidth((m_focused && winActive) ? Tokens::Border::Focus : 0.0);
  }

  const QString& fam = Theme::instance().fontFamily();
  auto* inp = asTextInput(m_input);
  inp->setColor(m_customTextColor.isValid() ? m_customTextColor : resolveColor(ColorRole::Text));
  inp->setSelectionColor(resolveColor(ColorRole::Accent));
  inp->setSelectedTextColor(resolveColor(ColorRole::AccentText));
  applyFontFamily(inp, fam);
  auto* ph = asText(m_placeholder);
  ph->setColor(m_customPlaceholderColor.isValid() ? m_customPlaceholderColor : resolveColor(ColorRole::TextMuted));
  applyFontFamily(ph, fam);
}

void TextField::layoutParts() {
  const qreal w = width();
  const qreal h = height();
  m_bgRect->setSize(QSizeF(w, h));
  if (m_clickFocus) m_clickFocus->setSize(QSizeF(w, h));

  qreal left = m_borderless ? 0.0 : 10.0;
  if (m_leadingIcon->isVisible()) {
    m_leadingIcon->setX(m_borderless ? 2.0 : 10.0);
    m_leadingIcon->setY((h - 14.0) * 0.5);
    m_leadingIcon->setWidth(14.0);
    m_leadingIcon->setHeight(14.0);
    left = m_borderless ? 22.0 : 30.0;
  }
  const qreal rightPad = m_borderless ? (m_clearBtn->isVisible() ? 24.0 : 0.0) : 28.0;
  const qreal textW = std::max<qreal>(0.0, w - left - rightPad);
  m_input->setX(left);
  m_input->setY(0);
  m_input->setWidth(textW);
  m_input->setHeight(h);
  m_placeholder->setX(left);
  m_placeholder->setY(0);
  m_placeholder->setWidth(textW);
  m_placeholder->setHeight(h);

  m_clearBtn->setX(std::max<qreal>(left, w - 26.0));
  m_clearBtn->setY((h - 22.0) * 0.5);
}

void TextField::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutParts();
}

// UsageBar
UsageBar::UsageBar(QQuickItem* parent)
    : QQuickItem(parent) {
  auto* track = new detail::ContinuousRect(this);
  track->setCornerCurve(CornerCurve::Circular);
  track->setRadius(3.0);
  m_track = track;

  auto* fill = new detail::ContinuousRect(this);
  fill->setCornerCurve(CornerCurve::Circular);
  fill->setRadius(3.0);
  m_fill = fill;

  setImplicitHeight(6.0);
  setImplicitWidth(80.0);
  connect(&Theme::instance(), &Theme::changed, this, &UsageBar::syncVisuals);
  detail::watchWindowActive(this, [this](bool) { syncVisuals(); });
  syncVisuals();
}

void UsageBar::setValue(double ratio01) {
  const double clamped = std::isfinite(ratio01) ? std::clamp(ratio01, 0.0, 1.0) : 0.0;
  if (std::abs(m_value - clamped) < 1e-4) return;
  m_value = clamped;
  m_fill->setWidth(width() * m_value);
}

void UsageBar::setColorRole(ColorRole role) {
  if (m_colorRole == role) return;
  m_colorRole = role;
  syncVisuals();
}

void UsageBar::setTrackRole(ColorRole role) {
  if (m_trackRole == role) return;
  m_trackRole = role;
  syncVisuals();
}

void UsageBar::setBarHeight(qreal h) {
  setImplicitHeight(h);
  setHeight(h);
  asRect(m_track)->setRadius(h * 0.5);
  asRect(m_fill)->setRadius(h * 0.5);
}

void UsageBar::setFixedWidth(qreal w) {
  setImplicitWidth(w);
  setWidth(w);
}

void UsageBar::syncVisuals() {
  asRect(m_track)->setColor(resolveColor(m_trackRole));
  const bool winActive = detail::isItemWindowActive(this);
  const bool dark = Theme::instance().isDark();
  const ColorRole effFill = (!winActive && m_colorRole == ColorRole::Accent)
      ? (dark ? ColorRole::SurfaceHighest : ColorRole::BorderStrong)
      : m_colorRole;
  asRect(m_fill)->setColor(resolveColor(effFill));
  m_track->setWidth(width());
  m_track->setHeight(height());
  m_fill->setWidth(width() * m_value);
  m_fill->setHeight(height());
}

void UsageBar::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  syncVisuals();
}

// Sparkline (Crisp HiDPI GPU-Rendered Telemetry Graph, Zero Canvas JS!)
Sparkline::Sparkline(QQuickItem* parent)
    : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
  setImplicitHeight(44.0);
  setImplicitWidth(160.0);
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    m_dirty = true;
    update();
  });
}

void Sparkline::setSamples(const std::vector<double>& samples) {
  if (m_samples == samples) return;
  m_samples = samples;
  m_dirty = true;
  update();
}

void Sparkline::setMaxValue(double maxVal) {
  m_maxValue = std::max(1e-6, maxVal);
  m_dirty = true;
  update();
}

void Sparkline::setColorRole(ColorRole role) {
  if (m_colorRole == role) return;
  m_colorRole = role;
  m_dirty = true;
  update();
}

void Sparkline::setControlHeight(qreal h) {
  setImplicitHeight(h);
  setHeight(h);
}

void Sparkline::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
    m_dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    m_dirty = true;
    update();
  }
}

void Sparkline::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (newGeo.size() != oldGeo.size()) {
    m_dirty = true;
    update();
  }
}

QSGNode* Sparkline::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  if (!window() || width() < 4.0 || height() < 4.0 || m_samples.size() < 2) {
    delete oldNode;
    return nullptr;
  }
  auto* node = static_cast<QSGImageNode*>(oldNode);
  if (!node) {
    node = window()->createImageNode();
    node->setOwnsTexture(true);
    node->setFiltering(QSGTexture::Linear);
    m_dirty = true;
  }
  const qreal dpr = window()->effectiveDevicePixelRatio();
  if (!qFuzzyCompare(m_dpr, dpr)) {
    m_dpr = dpr;
    m_dirty = true;
  }
  if (m_dirty) {
    m_dirty = false;
    const int pw = std::max(4, static_cast<int>(std::ceil(width() * m_dpr)));
    const int ph = std::max(4, static_cast<int>(std::ceil(height() * m_dpr)));
    QImage img(pw, ph, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    if (m_samples.size() >= 2) {
      QPainter p(&img);
      p.setRenderHint(QPainter::Antialiasing, true);
      p.scale(m_dpr, m_dpr);
      const qreal w = width();
      const qreal h = height();
      const qreal pad = 2.0;
      const qreal stepX = w / static_cast<qreal>(m_samples.size() - 1);

      QPainterPath linePath;
      for (std::size_t i = 0; i < m_samples.size(); ++i) {
        const qreal x = stepX * static_cast<qreal>(i);
        const qreal norm = std::clamp(m_samples[i] / m_maxValue, 0.0, 1.0);
        const qreal y = h - pad - norm * (h - pad * 2.0);
        if (i == 0) linePath.moveTo(x, y);
        else linePath.lineTo(x, y);
      }

      QPainterPath fillPath = linePath;
      fillPath.lineTo(w, h);
      fillPath.lineTo(0, h);
      fillPath.closeSubpath();

      QColor stroke = resolveColor(m_colorRole);
      QColor fillTop = stroke;
      fillTop.setAlpha(58);
      QColor fillBot = stroke;
      fillBot.setAlpha(4);
      QLinearGradient grad(0, 0, 0, h);
      grad.setColorAt(0.0, fillTop);
      grad.setColorAt(1.0, fillBot);
      p.fillPath(fillPath, grad);
      p.setPen(QPen(stroke, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPath(linePath);
    }

    QQuickWindow::CreateTextureOptions opts = QQuickWindow::TextureHasAlphaChannel;
    if (pw <= 256 && ph <= 256) opts |= QQuickWindow::TextureCanUseAtlas;
    QSGTexture* tex = window()->createTextureFromImage(img, opts);
    if (!tex) {
      delete node;
      return nullptr;
    }
    node->setTexture(tex);
  }
  node->setRect(QRectF(0, 0, width(), height()));
  return node;
}


} // namespace lerp::kit
