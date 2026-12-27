// Core Lerp Desktop Controls: ScrollView, Switch, CheckBox, Slider, ContextMenu, ComboBox.
#include "lerp/kit/LerpKit.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

using detail::applyFontFamily;
using detail::asCRect;
using detail::asFlick;
using detail::asMouse;
using detail::asRect;
using detail::asText;
using detail::shiftLum;

// ScrollView (Heterogeneous Vertical Scrolling for Settings / Forms / Sidebars)
ScrollView::ScrollView(QQuickItem* parent)
    : QQuickItem(parent) {
  auto* f = new detail::SmoothScrollArea(this);
  m_flick = f;

  m_content = new FlexItem(FlexDirection::Column, f->contentItem());
  m_content->setParent(f->contentItem());
  m_content->setSpacing(10.0);
  m_content->setPadding(12.0, 14.0);

  m_scrollThumb = detail::createOverlayScrollbar(this);

  connect(f, &detail::SmoothScrollArea::contentYChanged, this, &ScrollView::syncScrollbar);
  connect(m_content, &QQuickItem::implicitHeightChanged, this, &ScrollView::syncContentGeometry);
  connect(&Theme::instance(), &Theme::changed, this, &ScrollView::syncScrollbar);

  setImplicitWidth(260.0);
  setImplicitHeight(200.0);
}

void ScrollView::setContentPadding(qreal vertical, qreal horizontal) {
  m_content->setPadding(vertical, horizontal);
  syncContentGeometry();
}

void ScrollView::setContentSpacing(qreal gap) {
  m_content->setSpacing(gap);
  syncContentGeometry();
}

void ScrollView::scrollToTop() { asFlick(m_flick)->setContentY(0.0); }

qreal ScrollView::contentY() const {
  return m_flick ? asFlick(m_flick)->contentY() : 0.0;
}

void ScrollView::setContentY(qreal y) {
  if (!m_flick) return;
  auto* f = asFlick(m_flick);
  const qreal maxScroll = std::max<qreal>(0.0, f->contentHeight() - height());
  f->setContentY(std::clamp(y, 0.0, maxScroll));
}

void ScrollView::ensureRangeVisible(qreal top, qreal bottom, qreal margin) {
  if (!m_flick) return;
  auto* f = asFlick(m_flick);
  const qreal vh = height();
  if (vh <= 0.0) return;
  const qreal curY = f->contentY();
  const qreal wantTop = top - margin;
  const qreal wantBottom = bottom + margin;
  const qreal maxScroll = std::max<qreal>(0.0, f->contentHeight() - vh);
  if (wantTop < curY) {
    f->setContentY(std::clamp(wantTop, 0.0, maxScroll));
  } else if (wantBottom > curY + vh) {
    f->setContentY(std::clamp(wantBottom - vh, 0.0, maxScroll));
  }
}

void ScrollView::syncContentGeometry() {
  if (m_syncing) return;
  m_syncing = true;
  auto* f = asFlick(m_flick);
  const qreal vw = width();
  const qreal vh = height();
  if (vw <= 0.0) {
    m_syncing = false;
    return;
  }

  if (!qFuzzyCompare(m_content->width(), vw)) {
    m_content->setWidth(vw);
  } else {
    m_content->relayout(false);
  }
  const qreal ch = std::max<qreal>(vh, m_content->implicitHeight());
  if (!qFuzzyCompare(m_content->height(), ch)) {
    m_content->setSize(QSizeF(vw, ch));
  }
  f->setContentWidth(vw);
  f->setContentHeight(ch);
  const qreal maxScroll = std::max<qreal>(0.0, ch - vh);
  if (f->contentY() > maxScroll) f->setContentY(maxScroll);
  syncScrollbar();
  m_syncing = false;
}

void ScrollView::syncScrollbar() {
  detail::syncOverlayScrollbar(m_flick, m_scrollThumb, width(), height());
}

void ScrollView::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  auto* f = asFlick(m_flick);
  f->setSize(newGeo.size());
  syncContentGeometry();
}

// Switch (elongated pill toggle)
Switch::Switch(QQuickItem* parent)
    : QQuickItem(parent) {
  setActiveFocusOnTab(true);
  auto* track = new detail::ContinuousRect(this);
  track->setCornerCurve(CornerCurve::Circular);
  track->setRadius(11.5);
  m_track = track;

  auto* knob = new detail::ContinuousRect(this);
  knob->setCornerCurve(CornerCurve::Circular);
  knob->setRadius(9.5);
  knob->setSize(QSizeF(26.0, 19.0));
  knob->setTransformOrigin(QQuickItem::Center);
  knob->setZ(2);
  m_knob = knob;

  auto* ma = new detail::PointerArea(this);
  ma->setHoverEnabled(true);
  ma->setCursorShape(Qt::PointingHandCursor);
  ma->setZ(3);
  connect(ma, &detail::PointerArea::hoveredChanged, this, [this]() {
    m_hovered = asMouse(m_mouseArea)->hovered();
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::pressedChanged, this, [this]() {
    if (!m_enabled || !m_knob) return;
    const bool down = asMouse(m_mouseArea)->isPressed();
    if (isVisible() && window()) {
      QPointer<QQuickItem> kn(m_knob);
      detail::animateScalar(this, "sw_press", m_knob->scale(), down ? 0.93 : 1.0, 95,
                            QEasingCurve::OutCubic, [kn](qreal s) { if (kn) kn->setScale(s); });
    } else {
      m_knob->setScale(1.0);
    }
  });
  connect(ma, &detail::PointerArea::clicked, this, [this](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) {
    if (!m_enabled) return;
    setChecked(!m_checked);
    if (m_onToggled) m_onToggled(m_checked);
  });
  connect(this, &QQuickItem::activeFocusChanged, this, [this](bool focused) {
    m_focused = focused;
    syncVisuals();
  });
  m_mouseArea = ma;

  setImplicitWidth(46.0);
  setImplicitHeight(23.0);
  setSize(QSizeF(46.0, 23.0));
  connect(&Theme::instance(), &Theme::changed, this, &Switch::syncVisuals);
  detail::watchWindowActive(this, [this](bool) { syncVisuals(); });
  syncVisuals();
}

void Switch::setChecked(bool checked) {
  if (m_checked == checked) return;
  m_checked = checked;
  syncVisuals();
}

void Switch::setEnabled(bool enabled) {
  if (m_enabled == enabled) return;
  m_enabled = enabled;
  if (!enabled) m_hovered = false;
  setActiveFocusOnTab(enabled);
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  asMouse(m_mouseArea)->setEnabled(enabled);
  syncVisuals();
}

void Switch::setOnToggled(std::function<void(bool)> cb) { m_onToggled = std::move(cb); }

void Switch::syncVisuals() {
  const qreal w = width() > 0 ? width() : 46.0;
  const qreal h = height() > 0 ? height() : 23.0;
  auto* tr = asRect(m_track);
  tr->setSize(QSizeF(w, h));
  tr->setRadius(h * 0.5);
  const bool winActive = detail::isItemWindowActive(this);
  const bool dark = Theme::instance().isDark();
  const ColorRole onRole = winActive ? ColorRole::Accent : (dark ? ColorRole::SurfaceHighest : ColorRole::BorderStrong);
  QColor bg = m_checked ? resolveColor(onRole) : resolveColor(ColorRole::ControlTrack);
  if (m_hovered && m_enabled) bg = shiftLum(bg, 110);
  const bool canAnim = window() && isVisible() && width() > 0.0 && height() > 0.0;
  if (canAnim && tr->color().isValid() && tr->color() != bg) {
    QPointer<QQuickItem> trGuard(m_track);
    detail::animateColor(this, "sw_track", tr->color(), bg, 145, [trGuard](const QColor& c) {
      if (trGuard) asRect(trGuard.data())->setColor(c);
    });
  } else {
    detail::stopTaggedAnim(this, "sw_track");
    tr->setColor(bg);
  }
  if (m_focused && m_enabled) {
    tr->setBorderColor(resolveColor(ColorRole::FocusRing));
    tr->setBorderWidth(Tokens::Border::Focus);
  } else {
    tr->setBorderWidth(0.0);
  }

  const qreal pad = 2.0;
  const qreal kh = std::max<qreal>(10.0, h - pad * 2.0);
  const qreal kw = std::max<qreal>(kh, std::round(w * 0.565));

  auto* kn = asRect(m_knob);
  kn->setSize(QSizeF(kw, kh));
  kn->setRadius(kh * 0.5);
  const qreal targetX = m_checked ? (w - kw - pad) : pad;
  kn->setY(pad);
  if (canAnim && kn->x() > 0.0 && std::abs(kn->x() - targetX) > 0.5) {
    const qreal startX = kn->x();
    QPointer<detail::ContinuousRect> safeKn(kn);
    detail::animateSpring(this, "sw_knob", 220, 0.78, 520.0,
                          [safeKn, startX, targetX](qreal t) {
                            if (safeKn) safeKn->setX(startX + (targetX - startX) * t);
                          });
  } else {
    detail::stopTaggedAnim(this, "sw_knob");
    kn->setX(targetX);
  }
  kn->setColor(resolveColor(ColorRole::ControlThumb));

  m_mouseArea->setSize(QSizeF(w, h));
}

void Switch::keyPressEvent(QKeyEvent* ev) {
  if (m_enabled && ev && (ev->key() == Qt::Key_Space || ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)) {
    setChecked(!m_checked);
    if (m_onToggled) m_onToggled(m_checked);
    ev->accept();
    return;
  }
  QQuickItem::keyPressEvent(ev);
}

void Switch::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  syncVisuals();
}

// CheckBox
CheckBox::CheckBox(QQuickItem* parent)
    : QQuickItem(parent) {
  setActiveFocusOnTab(true);
  auto* box = new detail::ContinuousRect(this);
  box->setRadius(Tokens::Radius::Sm);
  box->setSize(QSizeF(18.0, 18.0));
  m_box = box;

  m_checkIcon = new Icon(this);
  m_checkIcon->setIcon(IconId::Check);
  m_checkIcon->setSize(12.0);
  m_checkIcon->setStrokeWidth(2.4);
  m_checkIcon->setColorRole(ColorRole::AccentText);
  m_checkIcon->setTransformOrigin(QQuickItem::Center);
  m_checkIcon->setZ(2);
  m_checkIcon->setVisible(false);

  auto* lbl = new detail::TextItem(this);
  lbl->setFont(Theme::instance().uiFont(Tokens::Type::BodySm));
  lbl->setVAlign(Qt::AlignVCenter);
  m_label = lbl;

  auto* ma = new detail::PointerArea(this);
  ma->setHoverEnabled(true);
  ma->setCursorShape(Qt::PointingHandCursor);
  ma->setZ(3);
  connect(ma, &detail::PointerArea::hoveredChanged, this, [this]() {
    m_hovered = asMouse(m_mouseArea)->hovered();
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::clicked, this, [this](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) {
    if (!m_enabled) return;
    setChecked(!m_checked);
    if (m_onToggled) m_onToggled(m_checked);
  });
  connect(this, &QQuickItem::activeFocusChanged, this, [this](bool focused) {
    m_focused = focused;
    syncVisuals();
  });
  m_mouseArea = ma;

  setImplicitHeight(24.0);
  setImplicitWidth(24.0);
  connect(&Theme::instance(), &Theme::changed, this, &CheckBox::syncVisuals);
  detail::watchWindowActive(this, [this](bool) { syncVisuals(); });
  syncVisuals();
  layoutParts();
}

void CheckBox::setText(const QString& text) {
  if (m_text == text) return;
  m_text = text;
  asText(m_label)->setText(text);
  const qreal tw = text.isEmpty() ? 0.0 : (asText(m_label)->implicitWidth() + 10.0);
  setImplicitWidth(20.0 + tw);
  if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  layoutParts();
}

void CheckBox::setChecked(bool checked) {
  if (m_checked == checked) return;
  m_checked = checked;
  syncVisuals();
}

void CheckBox::setEnabled(bool enabled) {
  if (m_enabled == enabled) return;
  m_enabled = enabled;
  setActiveFocusOnTab(enabled);
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  asMouse(m_mouseArea)->setEnabled(enabled);
  syncVisuals();
}

void CheckBox::setOnToggled(std::function<void(bool)> cb) { m_onToggled = std::move(cb); }

void CheckBox::syncVisuals() {
  auto* b = asCRect(m_box);
  const bool winActive = detail::isItemWindowActive(this);
  const bool dark = Theme::instance().isDark();
  const ColorRole onRole = winActive ? ColorRole::Accent : (dark ? ColorRole::SurfaceHighest : ColorRole::BorderStrong);
  QColor bg = resolveColor(m_checked ? onRole : ColorRole::SurfaceLow);
  if (m_hovered && m_enabled) bg = shiftLum(bg, 114);
  const bool canAnim = isVisible() && window() != nullptr && width() > 0.0;
  if (canAnim && b->color().isValid()) {
    QPointer<QQuickItem> safeBox(m_box);
    detail::animateColor(this, "cb_bg", b->color(), bg, 125,
                         [safeBox](const QColor& c) { if (safeBox) asCRect(safeBox.data())->setColor(c); });
  } else {
    detail::stopTaggedAnim(this, "cb_bg");
    b->setColor(bg);
  }
  b->setBorderColor(resolveColor((m_focused && m_enabled) ? ColorRole::FocusRing
                                 : (m_checked ? onRole : ColorRole::Border)));
  b->setBorderWidth((m_focused && m_enabled) ? Tokens::Border::Focus : Tokens::Border::Hairline);

  if (canAnim) {
    QPointer<Icon> ic(m_checkIcon);
    if (m_checked) {
      if (!m_checkIcon->isVisible() || m_checkIcon->opacity() < 0.99) {
        m_checkIcon->setVisible(true);
        detail::animateSpring(this, "cb_check", 180, 0.72, 540.0, [ic](qreal t) {
          if (!ic) return;
          ic->setScale(0.45 + 0.55 * t);
          ic->setOpacity(std::clamp(t * 1.4, 0.0, 1.0));
        });
      }
    } else if (m_checkIcon->isVisible()) {
      detail::animateScalar(this, "cb_check", m_checkIcon->opacity(), 0.0, 90, QEasingCurve::OutCubic,
                            [ic](qreal v) {
                              if (!ic) return;
                              ic->setOpacity(v);
                              ic->setScale(0.55 + 0.45 * v);
                            },
                            [ic]() { if (ic) ic->setVisible(false); });
    }
  } else {
    detail::stopTaggedAnim(this, "cb_check");
    m_checkIcon->setVisible(m_checked);
    m_checkIcon->setOpacity(m_checked ? 1.0 : 0.0);
    m_checkIcon->setScale(1.0);
  }
  auto* lbl = asText(m_label);
  lbl->setColor(resolveColor(ColorRole::Text));
  applyFontFamily(lbl, Theme::instance().fontFamily());
}

void CheckBox::keyPressEvent(QKeyEvent* ev) {
  if (m_enabled && ev && (ev->key() == Qt::Key_Space || ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)) {
    setChecked(!m_checked);
    if (m_onToggled) m_onToggled(m_checked);
    ev->accept();
    return;
  }
  QQuickItem::keyPressEvent(ev);
}

void CheckBox::layoutParts() {
  const qreal h = height() > 0 ? height() : 24.0;
  const qreal by = (h - 18.0) * 0.5;
  m_box->setPosition(QPointF(0.0, by));
  m_checkIcon->setPosition(QPointF(3.0, by + 3.0));
  m_checkIcon->setSize(12.0);
  m_label->setPosition(QPointF(26.0, 0.0));
  m_label->setSize(QSizeF(std::max<qreal>(0.0, width() - 26.0), h));
  m_mouseArea->setSize(QSizeF(width(), h));
}

void CheckBox::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutParts();
}

// Slider
Slider::Slider(QQuickItem* parent)
    : QQuickItem(parent) {
  setActiveFocusOnTab(true);
  auto* tr = new detail::ContinuousRect(this);
  tr->setCornerCurve(CornerCurve::Circular);
  tr->setRadius(3.0);
  m_track = tr;

  auto* fill = new detail::ContinuousRect(this);
  fill->setCornerCurve(CornerCurve::Circular);
  fill->setRadius(3.0);
  fill->setZ(1);
  m_fill = fill;

  auto* knob = new detail::ContinuousRect(this);
  knob->setCornerCurve(CornerCurve::Circular);
  knob->setRadius(8.0);
  knob->setSize(QSizeF(16.0, 16.0));
  knob->setTransformOrigin(QQuickItem::Center);
  knob->setZ(2);
  m_knob = knob;

  auto* ma = new detail::PointerArea(this);
  ma->setHoverEnabled(true);
  ma->setPreventStealing(true);
  ma->setCursorShape(Qt::PointingHandCursor);
  ma->setZ(3);
  connect(ma, &detail::PointerArea::hoveredChanged, this, [this]() {
    m_hovered = asMouse(m_mouseArea)->hovered();
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::pressed, this, [this](QPointF pos, Qt::MouseButton, Qt::KeyboardModifiers) {
    if (!m_enabled) return;
    m_dragging = true;
    const double prev = m_value;
    updateFromX(pos.x());
    if (qFuzzyCompare(prev, m_value)) syncVisuals();
  });
  connect(ma, &detail::PointerArea::positionChanged, this, [this](QPointF pos, Qt::MouseButtons, Qt::KeyboardModifiers) {
    if (!m_enabled || !m_dragging) return;
    updateFromX(pos.x());
  });
  connect(ma, &detail::PointerArea::released, this, [this](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) {
    m_dragging = false;
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::canceled, this, [this]() {
    if (!m_dragging) return;
    m_dragging = false;
    syncVisuals();
  });
  connect(this, &QQuickItem::activeFocusChanged, this, [this](bool focused) {
    m_focused = focused;
    syncVisuals();
  });
  m_mouseArea = ma;

  setImplicitWidth(160.0);
  setImplicitHeight(24.0);
  connect(&Theme::instance(), &Theme::changed, this, &Slider::syncVisuals);
  detail::watchWindowActive(this, [this](bool) { syncVisuals(); });
  syncVisuals();
}

void Slider::setRange(double minVal, double maxVal) {
  m_min = minVal;
  m_max = std::max(minVal + 1e-6, maxVal);
  m_value = std::clamp(m_value, m_min, m_max);
  syncVisuals();
}

void Slider::setValue(double val) {
  const double clamped = std::clamp(val, m_min, m_max);
  if (qFuzzyCompare(m_value, clamped)) return;
  m_value = clamped;
  syncVisuals();
}

void Slider::setStep(double step) { m_step = std::max(0.0, step); }

void Slider::setEnabled(bool enabled) {
  if (m_enabled == enabled) return;
  m_enabled = enabled;
  setActiveFocusOnTab(enabled);
  if (!enabled) {
    m_hovered = false;
    m_dragging = false;
  }
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  asMouse(m_mouseArea)->setEnabled(enabled);
  syncVisuals();
}

void Slider::setOnValueChanged(std::function<void(double)> cb) { m_onValueChanged = std::move(cb); }

void Slider::updateFromX(qreal x) {
  const qreal pad = (m_dragging ? 21.0 : 19.0) * 0.5;
  const qreal span = std::max<qreal>(1.0, width() - pad * 2.0);
  const double frac = std::clamp<double>((x - pad) / span, 0.0, 1.0);
  double val = m_min + frac * (m_max - m_min);
  if (m_step > 0.0) {
    val = m_min + std::round((val - m_min) / m_step) * m_step;
  }
  val = std::clamp(val, m_min, m_max);
  if (qFuzzyCompare(m_value, val)) return;
  m_value = val;
  syncVisuals();
  if (m_onValueChanged) m_onValueChanged(m_value);
}

void Slider::syncVisuals() {
  const qreal w = width();
  const qreal h = height() > 0 ? height() : 22.0;
  const bool dark = Theme::instance().isDark();
  const qreal kw = m_dragging ? 21.0 : 19.0;
  constexpr qreal kh = 14.0;
  const qreal halfKw = kw * 0.5;
  constexpr qreal th = 4.0;
  const qreal ty = (h - th) * 0.5;
  const qreal span = std::max<qreal>(0.0, w - kw);
  const double frac = std::clamp<double>((m_value - m_min) / std::max(1e-6, m_max - m_min), 0.0, 1.0);

  auto* tr = asRect(m_track);
  tr->setPosition(QPointF(0.0, ty));
  tr->setSize(QSizeF(w, th));
  tr->setRadius(2.0);
  tr->setColor(resolveColor(ColorRole::ControlTrack));

  auto* fl = asRect(m_fill);
  fl->setPosition(QPointF(0.0, ty));
  fl->setSize(QSizeF(std::max<qreal>(th, halfKw + span * frac), th));
  fl->setRadius(2.0);
  const bool winActive = detail::isItemWindowActive(this);
  const ColorRole fillRole = !m_enabled ? ColorRole::TextMuted
                           : (winActive ? ColorRole::Accent : (dark ? ColorRole::SurfaceHighest : ColorRole::BorderStrong));
  fl->setColor(resolveColor(fillRole));

  auto* kn = asRect(m_knob);
  kn->setSize(QSizeF(kw, kh));
  kn->setRadius(kh * 0.5);
  kn->setPosition(QPointF(span * frac, (h - kh) * 0.5));
  kn->setColor(resolveColor(ColorRole::ControlThumb));
  const qreal targetScale = (m_enabled && m_dragging) ? 1.10 : ((m_enabled && m_hovered) ? 1.14 : 1.0);
  if (isVisible() && window() && std::abs(kn->scale() - targetScale) > 0.005) {
    QPointer<detail::ContinuousRect> safeKn(kn);
    detail::animateScalar(this, "sld_knob", kn->scale(), targetScale, 120, QEasingCurve::OutCubic,
                          [safeKn](qreal s) { if (safeKn) safeKn->setScale(s); });
  } else if (!window() || !isVisible()) {
    detail::stopTaggedAnim(this, "sld_knob");
    kn->setScale(targetScale);
  }
  if (m_focused && m_enabled) {
    kn->setBorderColor(resolveColor(ColorRole::FocusRing));
    kn->setBorderWidth(Tokens::Border::Focus);
  } else {
    kn->setBorderColor(dark ? QColor(Qt::transparent) : resolveColor(ColorRole::BorderStrong));
    kn->setBorderWidth(dark ? 0.0 : Tokens::Border::Hairline);
  }

  m_mouseArea->setSize(QSizeF(w, h));
}

void Slider::keyPressEvent(QKeyEvent* ev) {
  if (!m_enabled || !ev) {
    QQuickItem::keyPressEvent(ev);
    return;
  }
  const double delta = m_step > 0.0 ? m_step : (m_max - m_min) * 0.05;
  double next = m_value;
  if (ev->key() == Qt::Key_Left || ev->key() == Qt::Key_Down) next = m_value - delta;
  else if (ev->key() == Qt::Key_Right || ev->key() == Qt::Key_Up) next = m_value + delta;
  else if (ev->key() == Qt::Key_Home) next = m_min;
  else if (ev->key() == Qt::Key_End) next = m_max;
  else {
    QQuickItem::keyPressEvent(ev);
    return;
  }
  next = std::clamp(next, m_min, m_max);
  if (!qFuzzyCompare(m_value, next)) {
    m_value = next;
    syncVisuals();
    if (m_onValueChanged) m_onValueChanged(m_value);
  }
  ev->accept();
}

void Slider::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  syncVisuals();
}

// ContextMenu / PopoverMenu (Hosted in Window::OverlayLayer)
void showContextMenu(Window* win, QPointF windowPos, const std::vector<MenuItem>& items, qreal minWidth) {
  if (!win || items.empty()) return;

  auto* menu = new FlexItem(FlexDirection::Column);
  menu->setPadding(6.0, 6.0);
  menu->setSpacing(2.0);

  QPointer<Window> safeWin(win);
  for (const MenuItem& item : items) {
    if (item.separator) {
      auto* sepWrap = new FlexItem(FlexDirection::Column);
      sepWrap->setPadding(4.0, 4.0);
      sepWrap->addChild(new Divider(false), 0.0);
      menu->addChild(sepWrap, 0.0);
      continue;
    }

    auto* row = new FlexItem(FlexDirection::Row);
    row->setPadding(0.0, 8.0);
    row->setSpacing(8.0);
    row->setAlign(FlexAlign::Center);
    row->setRadius(Tokens::Radius::concentric(Tokens::Radius::Xl, 6.0));
    row->setFixedHeight(30.0);
    row->setBackgroundRole(ColorRole::Transparent);
    if (item.enabled) {
      row->setHoverRole(item.danger ? ColorRole::DangerSoft : ColorRole::SurfaceHigh);
    } else {
      row->setOpacity(Tokens::Opacity::Disabled);
    }

    if (item.checked || item.icon != IconId::None) {
      auto* ic = new Icon();
      ic->setIcon(item.checked ? IconId::Check : item.icon);
      ic->setSize(14.0);
      ic->setColorRole(item.danger ? ColorRole::Danger : (item.checked ? ColorRole::Accent : ColorRole::TextMuted));
      row->addChild(ic, 0.0);
    }

    auto* lbl = new Label();
    lbl->setText(item.label);
    lbl->setFontSize(13);
    lbl->setColorRole(item.danger ? ColorRole::Danger : ColorRole::Text);
    row->addChild(lbl, 1.0);

    if (!item.shortcut.isEmpty()) {
      auto* sc = new Label();
      sc->setText(item.shortcut);
      sc->setFontSize(11);
      sc->setColorRole(ColorRole::TextMuted);
      row->addChild(sc, 0.0);
    }

    if (item.enabled) {
      auto cb = item.onTriggered;
      row->setOnClick([safeWin, cb = std::move(cb)]() {
        auto fn = cb;
        if (safeWin) safeWin->hidePopupMenu();
        if (fn) fn();
      });
    }
    menu->addChild(row, 0.0);
  }

  menu->relayout(true);
  const qreal maxW = std::max<qreal>(minWidth, std::min<qreal>(420.0, win->width() - 24.0));
  const qreal finalW = std::clamp(menu->implicitWidth(), minWidth, maxW);
  const qreal maxH = std::max<qreal>(120.0, win->height() - 16.0);
  const qreal naturalH = menu->implicitHeight();

  if (naturalH > maxH) {
    auto* frame = new FlexItem(FlexDirection::Column);
    frame->setBackground(ColorRole::PopoverBg, Tokens::Radius::Xl);
    frame->setClip(true);
    frame->setFixedWidth(finalW);
    frame->setFixedHeight(maxH);

    auto* sv = new ScrollView();
    sv->setContentPadding(0.0, 0.0);
    sv->setContentSpacing(0.0);
    menu->setFixedWidth(finalW);
    sv->content()->addChild(menu, 0.0);
    frame->addChild(sv, 1.0);
    frame->setSize(QSizeF(finalW, maxH));
    frame->relayout(true);
    sv->syncContentGeometry();
    win->showPopupMenu(frame, windowPos);
    return;
  }

  menu->setBackground(ColorRole::PopoverBg, Tokens::Radius::Xl);
  menu->setFixedWidth(finalW);
  menu->setSize(QSizeF(finalW, naturalH));
  menu->relayout(true);
  win->showPopupMenu(menu, windowPos);
}

namespace {
constexpr qreal kComboChevronSize = 13.0;
} // namespace

// ComboBox (Dropdown anchored to Window::OverlayLayer)
ComboBox::ComboBox(QQuickItem* parent)
    : QQuickItem(parent) {
  setActiveFocusOnTab(true);
  auto* bg = new detail::ContinuousRect(this);
  bg->setRadius(Tokens::Radius::Md);
  m_bgRect = bg;

  auto* lbl = new detail::TextItem(this);
  lbl->setFont(Theme::instance().uiFont(Tokens::Type::BodySm));
  lbl->setVAlign(Qt::AlignVCenter);
  lbl->setHAlign(m_flat ? Qt::AlignRight : Qt::AlignLeft);
  lbl->setElideMode(Qt::ElideRight);
  m_label = lbl;

  m_chevron = new Icon(this);
  m_chevron->setIcon(m_flat ? IconId::ChevD : IconId::ChevUD);
  m_chevron->setSize(kComboChevronSize);
  m_chevron->setColorRole(ColorRole::TextSecondary);

  auto* ma = new detail::PointerArea(this);
  ma->setHoverEnabled(true);
  ma->setCursorShape(Qt::PointingHandCursor);
  ma->setZ(3);
  connect(ma, &detail::PointerArea::hoveredChanged, this, [this]() {
    m_hovered = asMouse(m_mouseArea)->hovered();
    syncVisuals();
  });
  connect(ma, &detail::PointerArea::clicked, this, [this](QPointF, Qt::MouseButton, Qt::KeyboardModifiers) { openPopup(); });
  connect(this, &QQuickItem::activeFocusChanged, this, [this](bool focused) {
    m_focused = focused;
    syncVisuals();
  });
  m_mouseArea = ma;

  setImplicitWidth(160.0);
  setImplicitHeight(34.0);
  connect(lbl, &QQuickItem::implicitWidthChanged, this, [this]() {
    QMetaObject::invokeMethod(this, [safe = QPointer<ComboBox>(this)]() {
      if (safe) safe->layoutParts();
    }, Qt::QueuedConnection);
  });
  connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow*) {
    QMetaObject::invokeMethod(this, [safe = QPointer<ComboBox>(this)]() {
      if (safe) safe->layoutParts();
    }, Qt::QueuedConnection);
  });
  connect(&Theme::instance(), &Theme::changed, this, &ComboBox::syncVisuals);
  syncVisuals();
  layoutParts();
}

void ComboBox::setOptions(const std::vector<QString>& options) {
  m_options = options;
  m_selected = std::clamp(m_selected, 0, std::max(0, static_cast<int>(m_options.size()) - 1));
  if (m_fixedWidth <= 0.0) {
    const qreal dpr = detail::effectiveTextDpr(this);
    const QFontMetricsF fm(detail::makePhysicalFont(asText(m_label)->font(), dpr));
    qreal maxW = 0.0;
    for (const QString& opt : m_options) {
      maxW = std::max(maxW, std::ceil(fm.horizontalAdvance(opt) / dpr));
    }
    const qreal targetW = std::clamp<qreal>(maxW + 44.0, 104.0, 260.0);
    setImplicitWidth(targetW);
    if (width() <= 0.0) setWidth(targetW);
    if (auto* p = qobject_cast<FlexItem*>(parentItem())) p->markLayoutDirty();
  }
  syncVisuals();
}

void ComboBox::setSelectedIndex(int index) {
  if (m_options.empty()) return;
  const int c = std::clamp(index, 0, static_cast<int>(m_options.size()) - 1);
  if (m_selected == c) return;
  m_selected = c;
  syncVisuals();
}

QString ComboBox::currentText() const {
  if (m_selected >= 0 && m_selected < static_cast<int>(m_options.size())) {
    return m_options[static_cast<std::size_t>(m_selected)];
  }
  return {};
}

void ComboBox::setControlHeight(qreal h) {
  setImplicitHeight(h);
  setHeight(h);
}

void ComboBox::setFixedWidth(qreal w) {
  m_fixedWidth = w;
  if (w > 0.0) {
    setImplicitWidth(w);
    setWidth(w);
  }
}

void ComboBox::setFlat(bool flat) {
  if (m_flat == flat) return;
  m_flat = flat;
  asText(m_label)->setHAlign(m_flat ? Qt::AlignRight : Qt::AlignLeft);
  m_chevron->setIcon(m_flat ? IconId::ChevD : IconId::ChevUD);
  syncVisuals();
}

void ComboBox::setEnabled(bool enabled) {
  if (m_enabled == enabled) return;
  m_enabled = enabled;
  setActiveFocusOnTab(enabled);
  if (!enabled) m_hovered = false;
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  asMouse(m_mouseArea)->setEnabled(enabled);
  syncVisuals();
}

void ComboBox::setOnChanged(std::function<void(int)> cb) { m_onChanged = std::move(cb); }

void ComboBox::openPopup() {
  if (!m_enabled) return;
  auto* win = qobject_cast<Window*>(window());
  if (!win || m_options.empty()) return;
  std::vector<MenuItem> items;
  items.reserve(m_options.size());
  QPointer<ComboBox> self(this);
  for (int i = 0; i < static_cast<int>(m_options.size()); ++i) {
    MenuItem mi;
    mi.label = m_options[static_cast<std::size_t>(i)];
    mi.checked = (i == m_selected);
    mi.onTriggered = [self, i]() {
      auto* s = self.data();
      if (!s || s->m_selected == i) return;
      s->setSelectedIndex(i);
      if (auto* s2 = self.data(); s2 && s2->m_onChanged) s2->m_onChanged(i);
    };
    items.push_back(std::move(mi));
  }
  const qreal menuW = std::max<qreal>(m_flat ? m_bgRect->width() : width(), 160.0);
  const QPointF anchor = m_flat
      ? mapToScene(QPointF(width() - menuW, height() + Tokens::Space::Xs))
      : mapToScene(QPointF(0.0, height() + Tokens::Space::Xs));
  showContextMenu(win, anchor, items, menuW);
}

void ComboBox::syncVisuals() {
  auto* lbl = asText(m_label);
  lbl->setText(currentText());
  lbl->setColor(resolveColor(ColorRole::Text));
  applyFontFamily(lbl, Theme::instance().fontFamily());
  layoutParts();

  auto* bg = asCRect(m_bgRect);
  QColor targetBg;
  if (m_flat) {
    targetBg = (m_hovered && m_enabled) ? resolveColor(ColorRole::HoverOverlay) : QColor(Qt::transparent);
  } else {
    targetBg = resolveColor(ColorRole::SurfaceHigh);
    if (m_hovered && m_enabled) targetBg = shiftLum(targetBg, 112);
  }
  if (isVisible() && window() != nullptr && width() > 0.0 && bg->color().isValid() && bg->color() != targetBg) {
    QPointer<QQuickItem> bgGuard(m_bgRect);
    detail::animateColor(this, "combo_bg", bg->color(), targetBg, 95, [bgGuard](const QColor& c) {
      if (bgGuard) asCRect(bgGuard.data())->setColor(c);
    });
  } else {
    detail::stopTaggedAnim(this, "combo_bg");
    bg->setColor(targetBg);
  }
  if (m_focused && m_enabled) {
    bg->setBorderColor(resolveColor(ColorRole::FocusRing));
    bg->setBorderWidth(Tokens::Border::Focus);
  } else {
    bg->setBorderWidth(0.0);
  }
}

void ComboBox::keyPressEvent(QKeyEvent* ev) {
  if (m_enabled && ev && (ev->key() == Qt::Key_Space || ev->key() == Qt::Key_Return ||
                          ev->key() == Qt::Key_Enter || ev->key() == Qt::Key_Down)) {
    openPopup();
    ev->accept();
    return;
  }
  QQuickItem::keyPressEvent(ev);
}

void ComboBox::layoutParts() {
  const qreal w = width();
  const qreal h = height();
  constexpr qreal padL = Tokens::Space::Md;
  constexpr qreal gap = Tokens::Space::Xs;
  constexpr qreal padR = Tokens::Space::Sm;
  if (m_flat) {
    auto* lbl = asText(m_label);
    const qreal dpr = detail::effectiveTextDpr(this);
    const QFontMetricsF fm(detail::makePhysicalFont(lbl->font(), dpr));
    const qreal measuredW = std::ceil(fm.horizontalAdvance(currentText()) / dpr) + 2.0;
    const qreal maxTextW = std::max<qreal>(0.0, w - (padL + gap + kComboChevronSize + padR));
    const qreal textW = std::min(maxTextW, measuredW);
    const qreal pillW = std::min(w, textW + padL + gap + kComboChevronSize + padR);
    const qreal pillX = std::max<qreal>(0.0, w - pillW);
    m_bgRect->setPosition(QPointF(pillX, 0.0));
    m_bgRect->setSize(QSizeF(pillW, h));
    lbl->setPosition(QPointF(pillX + padL, 0.0));
    lbl->setSize(QSizeF(textW, h));
    m_chevron->setPosition(QPointF(pillX + pillW - padR - kComboChevronSize, (h - kComboChevronSize) * 0.5));
    m_mouseArea->setPosition(QPointF(pillX, 0.0));
    m_mouseArea->setSize(QSizeF(pillW, h));
  } else {
    m_bgRect->setPosition(QPointF(0.0, 0.0));
    m_bgRect->setSize(QSizeF(w, h));
    m_label->setPosition(QPointF(padL, 0.0));
    m_label->setSize(QSizeF(std::max<qreal>(0.0, w - (padL + gap + kComboChevronSize + padR)), h));
    m_chevron->setPosition(QPointF(std::max<qreal>(0.0, w - padR - kComboChevronSize),
                                   (h - kComboChevronSize) * 0.5));
    m_mouseArea->setPosition(QPointF(0.0, 0.0));
    m_mouseArea->setSize(QSizeF(w, h));
  }
}

void ComboBox::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutParts();
}

} // namespace lerp::kit
