// LerpKit Window Overlays: OverlayLayer, PopupMenu, Toast Notifications & Shortcuts Sheet.
#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Components.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include <QTimer>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace lerp::kit {

using detail::asRect;

namespace {

struct WindowMotionState {
  QPointer<detail::DropShadowItem> overlayShadow;
  QQuickItem::TransformOrigin overlayOrigin = QQuickItem::Center;
  QPointer<QQuickItem> closingOverlay;
  QPointer<detail::DropShadowItem> closingOverlayShadow;

  QPointer<detail::DropShadowItem> popupShadow;
  QQuickItem::TransformOrigin popupOrigin = QQuickItem::TopLeft;
  QPointer<QQuickItem> closingPopup;
  QPointer<detail::DropShadowItem> closingPopupShadow;

  QPointer<detail::DropShadowItem> toastShadow;
  QPointer<QQuickItem> closingToast;
  QPointer<detail::DropShadowItem> closingToastShadow;
};

std::unordered_map<const Window*, WindowMotionState>& windowMotionMap() {
  static std::unordered_map<const Window*, WindowMotionState> s_map;
  return s_map;
}

WindowMotionState& motionStateFor(Window* win) {
  auto& map = windowMotionMap();
  auto it = map.find(win);
  if (it == map.end()) {
    auto [ins, _] = map.emplace(win, WindowMotionState{});
    QObject::connect(win, &QObject::destroyed, win, [win]() { windowMotionMap().erase(win); });
    return ins->second;
  }
  return it->second;
}

void destroyQuickItemNow(QPointer<QQuickItem>& item) {
  if (!item) return;
  QQuickItem* dead = item;
  item = nullptr;
  dead->setVisible(false);
  dead->setParentItem(nullptr);
  dead->deleteLater();
}

void destroyShadowNow(QPointer<detail::DropShadowItem>& sh) {
  if (!sh) return;
  detail::DropShadowItem* dead = sh;
  sh = nullptr;
  dead->setVisible(false);
  dead->setParentItem(nullptr);
  dead->deleteLater();
}

QPointF placeMenuAtCursor(QPointF requested, qreal cw, qreal ch, qreal winW, qreal winH,
                          QQuickItem::TransformOrigin* originOut) {
  bool flipX = false;
  qreal x = requested.x();
  if (x + cw > winW - 6.0) {
    if (requested.x() - cw >= 6.0) {
      x = requested.x() - cw;
      flipX = true;
    } else {
      x = std::clamp<qreal>(x, 6.0, std::max<qreal>(6.0, winW - cw - 6.0));
      flipX = (x + cw * 0.5 < requested.x());
    }
  } else {
    x = std::max<qreal>(6.0, x);
  }

  bool flipY = false;
  qreal y = requested.y();
  if (y + ch > winH - 6.0) {
    if (requested.y() - ch >= 6.0) {
      y = requested.y() - ch;
      flipY = true;
    } else {
      y = std::clamp<qreal>(y, 6.0, std::max<qreal>(6.0, winH - ch - 6.0));
      flipY = (y + ch * 0.5 < requested.y());
    }
  } else {
    y = std::max<qreal>(6.0, y);
  }

  if (originOut) {
    if (flipY) *originOut = flipX ? QQuickItem::BottomRight : QQuickItem::BottomLeft;
    else *originOut = flipX ? QQuickItem::TopRight : QQuickItem::TopLeft;
  }
  return QPointF(std::round(x), std::round(y));
}

} // namespace

namespace detail {

void syncWindowOverlayShadow(Window* win, QQuickItem* overlayContent) {
  if (!win || !overlayContent) return;
  auto& st = motionStateFor(win);
  if (st.overlayShadow) st.overlayShadow->syncToTarget(overlayContent, st.overlayOrigin);
}

void syncWindowPopupShadow(Window* win, QQuickItem* popupContent) {
  if (!win || !popupContent) return;
  auto& st = motionStateFor(win);
  if (st.popupShadow) st.popupShadow->syncToTarget(popupContent, st.popupOrigin);
}

} // namespace detail

void Window::showOverlay(QQuickItem* content, QPointF pos, bool modalBackdrop, std::function<void()> onDismiss) {
  auto& st = motionStateFor(this);
  detail::stopTaggedAnim(this, "overlay_open");
  detail::stopTaggedAnim(this, "overlay_close");
  detail::stopTaggedAnim(this, "scrim_open");
  detail::stopTaggedAnim(this, "scrim_close");
  destroyQuickItemNow(st.closingOverlay);
  destroyShadowNow(st.closingOverlayShadow);

  // If replacing an active overlay, tear it down immediately without exit delay.
  if (m_overlayContent) {
    hidePopupMenu();
    QQuickItem* prev = m_overlayContent;
    m_overlayContent = nullptr;
    destroyShadowNow(st.overlayShadow);
    prev->setVisible(false);
    prev->setParentItem(nullptr);
    prev->deleteLater();
    if (auto cb = std::exchange(m_onOverlayDismiss, {})) cb();
  }
  if (!content) {
    m_overlayScrim->setVisible(false);
    m_overlayClickCatcher->setVisible(false);
    return;
  }
  m_onOverlayDismiss = std::move(onDismiss);

  asRect(m_overlayScrim)->setColor(modalBackdrop ? resolveColor(ColorRole::Scrim) : QColor(0, 0, 0, 0));
  m_overlayScrim->setSize(QSizeF(width(), height()));
  m_overlayScrim->setOpacity(modalBackdrop ? 0.0 : 1.0);
  m_overlayScrim->setVisible(true);

  m_overlayClickCatcher->setSize(QSizeF(width(), height()));
  m_overlayClickCatcher->setVisible(true);

  content->setParent(contentItem());
  content->setParentItem(contentItem());
  content->setZ(910);
  if (auto* fl = qobject_cast<FlexItem*>(content)) fl->relayout(true);

  const qreal cw = content->width() > 0 ? content->width() : content->implicitWidth();
  const qreal ch = content->height() > 0 ? content->height() : content->implicitHeight();
  if (cw > 0.0 && ch > 0.0 &&
      (!qFuzzyCompare(content->width(), cw) || !qFuzzyCompare(content->height(), ch))) {
    content->setSize(QSizeF(cw, ch));
    if (auto* fl = qobject_cast<FlexItem*>(content)) fl->relayout(false);
  }
  const qreal clampedX = std::round(std::clamp<qreal>(pos.x(), 6.0, std::max<qreal>(6.0, width() - cw - 6.0)));
  const qreal clampedY = std::round(std::clamp<qreal>(pos.y(), 6.0, std::max<qreal>(6.0, height() - ch - 6.0)));
  content->setOpacity(0.0);
  content->setPosition(QPointF(clampedX, clampedY));
  content->setVisible(true);
  m_overlayContent = content;

  const detail::ShadowLevel shadowLevel = modalBackdrop ? detail::ShadowLevel::Dialog : detail::ShadowLevel::Popover;
  const qreal radius = detail::detectItemCornerRadius(content, modalBackdrop ? Tokens::Radius::Window : 12.0);
  auto* shadow = new detail::DropShadowItem(shadowLevel, radius, contentItem());
  shadow->setParent(contentItem());
  shadow->setZ(909.5);
  shadow->setOpacity(0.0);
  st.overlayShadow = shadow;

  if (modalBackdrop) {
    st.overlayOrigin = QQuickItem::Center;
    content->setTransformOrigin(QQuickItem::Center);
    detail::animateScalar(this, "scrim_open", 0.0, 1.0, 180, QEasingCurve::OutCubic,
                          [scrim = QPointer<QQuickItem>(m_overlayScrim)](qreal v) {
                            if (scrim) scrim->setOpacity(v);
                          });
    QPointer<QQuickItem> safeContent(content);
    QPointer<detail::DropShadowItem> safeShadow(shadow);
    detail::animateSpring(this, "overlay_open", 220, 0.84, 500.0,
                          [safeContent, safeShadow](qreal p) {
                            if (!safeContent) return;
                            safeContent->setScale(0.95 + 0.05 * p);
                            safeContent->setOpacity(std::clamp<qreal>(p, 0.0, 1.0));
                            if (safeShadow) safeShadow->syncToTarget(safeContent, QQuickItem::Center);
                          });
  } else {
    QQuickItem::TransformOrigin origin = QQuickItem::TopLeft;
    const QPointF placed = placeMenuAtCursor(pos, cw, ch, width(), height(), &origin);
    content->setPosition(placed);
    st.overlayOrigin = origin;
    content->setTransformOrigin(origin);
    QPointer<QQuickItem> safeContent(content);
    QPointer<detail::DropShadowItem> safeShadow(shadow);
    detail::animateScalar(this, "overlay_open", 0.0, 1.0, 140, QEasingCurve::OutCubic,
                          [safeContent, safeShadow, origin](qreal p) {
                            if (!safeContent) return;
                            safeContent->setScale(0.975 + 0.025 * p);
                            safeContent->setOpacity(p);
                            if (safeShadow) safeShadow->syncToTarget(safeContent, origin);
                          });
  }
}

void Window::hideOverlay() {
  hidePopupMenu();
  if (!m_overlayContent) return;
  auto& st = motionStateFor(this);
  detail::stopTaggedAnim(this, "overlay_open");
  detail::stopTaggedAnim(this, "overlay_close");
  detail::stopTaggedAnim(this, "scrim_open");
  detail::stopTaggedAnim(this, "scrim_close");
  destroyQuickItemNow(st.closingOverlay);
  destroyShadowNow(st.closingOverlayShadow);

  QQuickItem* dead = m_overlayContent;
  detail::DropShadowItem* deadShadow = st.overlayShadow;
  const QQuickItem::TransformOrigin origin = st.overlayOrigin;
  m_overlayContent = nullptr;
  st.overlayShadow = nullptr;
  st.closingOverlay = dead;
  st.closingOverlayShadow = deadShadow;

  m_overlayClickCatcher->setVisible(false);
  dead->setEnabled(false);

  const qreal startOp = dead->opacity();
  const qreal startScale = dead->scale();
  const qreal startScrimOp = m_overlayScrim->opacity();
  const bool wasModal = (origin == QQuickItem::Center && startScrimOp > 0.01);

  QPointer<QQuickItem> safeDead(dead);
  QPointer<detail::DropShadowItem> safeShadow(deadShadow);
  QPointer<QQuickItem> safeScrim(m_overlayScrim);
  QPointer<Window> self(this);

  detail::animateScalar(
      this, "overlay_close", 0.0, 1.0, wasModal ? 120 : 95, QEasingCurve::OutCubic,
      [safeDead, safeShadow, safeScrim, origin, startOp, startScale, startScrimOp, wasModal](qreal t) {
        if (safeScrim) safeScrim->setOpacity(startScrimOp * (1.0 - t));
        if (safeDead) {
          safeDead->setOpacity(startOp * (1.0 - t));
          if (wasModal) safeDead->setScale(startScale + (0.97 - startScale) * t);
          if (safeShadow) safeShadow->syncToTarget(safeDead, origin);
        }
      },
      [self, safeDead, safeShadow, safeScrim]() {
        if (self) {
          auto& s = motionStateFor(self);
          if (s.closingOverlay == safeDead) s.closingOverlay = nullptr;
          if (s.closingOverlayShadow == safeShadow) s.closingOverlayShadow = nullptr;
          if (!self->m_overlayContent && safeScrim) {
            safeScrim->setVisible(false);
            safeScrim->setOpacity(1.0);
          }
        }
        if (safeDead) {
          safeDead->setVisible(false);
          safeDead->setParentItem(nullptr);
          safeDead->deleteLater();
        }
        if (safeShadow) {
          safeShadow->setVisible(false);
          safeShadow->setParentItem(nullptr);
          safeShadow->deleteLater();
        }
      });

  if (auto cb = std::exchange(m_onOverlayDismiss, {})) cb();
}

void Window::showPopupMenu(QQuickItem* content, QPointF pos, std::function<void()> onDismiss) {
  auto& st = motionStateFor(this);
  detail::stopTaggedAnim(this, "popup_open");
  detail::stopTaggedAnim(this, "popup_close");
  destroyQuickItemNow(st.closingPopup);
  destroyShadowNow(st.closingPopupShadow);

  if (m_popupContent) {
    QQuickItem* prev = m_popupContent;
    m_popupContent = nullptr;
    destroyShadowNow(st.popupShadow);
    prev->setVisible(false);
    prev->setParentItem(nullptr);
    prev->deleteLater();
    if (auto cb = std::exchange(m_onPopupDismiss, {})) cb();
  }
  if (!content) {
    m_popupClickCatcher->setVisible(false);
    return;
  }
  m_onPopupDismiss = std::move(onDismiss);

  m_popupClickCatcher->setSize(QSizeF(width(), height()));
  m_popupClickCatcher->setVisible(true);

  content->setParent(contentItem());
  content->setParentItem(contentItem());
  content->setZ(960);
  if (auto* fl = qobject_cast<FlexItem*>(content)) fl->relayout(true);

  const qreal cw = content->width() > 0 ? content->width() : content->implicitWidth();
  const qreal ch = content->height() > 0 ? content->height() : content->implicitHeight();
  if (cw > 0.0 && ch > 0.0 &&
      (!qFuzzyCompare(content->width(), cw) || !qFuzzyCompare(content->height(), ch))) {
    content->setSize(QSizeF(cw, ch));
    if (auto* fl = qobject_cast<FlexItem*>(content)) fl->relayout(false);
  }
  QQuickItem::TransformOrigin origin = QQuickItem::TopLeft;
  const QPointF placed = placeMenuAtCursor(pos, cw, ch, width(), height(), &origin);
  content->setOpacity(0.0);
  content->setPosition(placed);
  content->setTransformOrigin(origin);
  content->setVisible(true);
  m_popupContent = content;
  st.popupOrigin = origin;

  const qreal radius = detail::detectItemCornerRadius(content, 12.0);
  auto* shadow = new detail::DropShadowItem(detail::ShadowLevel::Popover, radius, contentItem());
  shadow->setParent(contentItem());
  shadow->setZ(959.5);
  shadow->setOpacity(0.0);
  st.popupShadow = shadow;

  QPointer<QQuickItem> safeContent(content);
  QPointer<detail::DropShadowItem> safeShadow(shadow);
  detail::animateScalar(this, "popup_open", 0.0, 1.0, 140, QEasingCurve::OutCubic,
                        [safeContent, safeShadow, origin](qreal p) {
                          if (!safeContent) return;
                          safeContent->setScale(0.975 + 0.025 * p);
                          safeContent->setOpacity(p);
                          if (safeShadow) safeShadow->syncToTarget(safeContent, origin);
                        });
}

void Window::hidePopupMenu() {
  if (!m_popupContent) return;
  auto& st = motionStateFor(this);
  detail::stopTaggedAnim(this, "popup_open");
  detail::stopTaggedAnim(this, "popup_close");
  destroyQuickItemNow(st.closingPopup);
  destroyShadowNow(st.closingPopupShadow);

  QQuickItem* dead = m_popupContent;
  detail::DropShadowItem* deadShadow = st.popupShadow;
  const QQuickItem::TransformOrigin origin = st.popupOrigin;
  m_popupContent = nullptr;
  st.popupShadow = nullptr;
  st.closingPopup = dead;
  st.closingPopupShadow = deadShadow;

  m_popupClickCatcher->setVisible(false);
  dead->setEnabled(false);

  const qreal startOp = dead->opacity();

  QPointer<QQuickItem> safeDead(dead);
  QPointer<detail::DropShadowItem> safeShadow(deadShadow);
  QPointer<Window> self(this);

  detail::animateScalar(
      this, "popup_close", 0.0, 1.0, 95, QEasingCurve::OutCubic,
      [safeDead, safeShadow, origin, startOp](qreal t) {
        if (safeDead) {
          safeDead->setOpacity(startOp * (1.0 - t));
          if (safeShadow) safeShadow->syncToTarget(safeDead, origin);
        }
      },
      [self, safeDead, safeShadow]() {
        if (self) {
          auto& s = motionStateFor(self);
          if (s.closingPopup == safeDead) s.closingPopup = nullptr;
          if (s.closingPopupShadow == safeShadow) s.closingPopupShadow = nullptr;
        }
        if (safeDead) {
          safeDead->setVisible(false);
          safeDead->setParentItem(nullptr);
          safeDead->deleteLater();
        }
        if (safeShadow) {
          safeShadow->setVisible(false);
          safeShadow->setParentItem(nullptr);
          safeShadow->deleteLater();
        }
      });

  if (auto cb = std::exchange(m_onPopupDismiss, {})) cb();
}

void Window::showToast(const QString& text, ToastTone tone, int durationMs,
                       const QString& actionLabel, std::function<void()> onAction) {
  hideToast();
  if (text.isEmpty()) return;

  auto* toast = new FlexItem(FlexDirection::Row, contentItem());
  toast->setParent(contentItem());
  toast->setZ(980);
  toast->setAlign(FlexAlign::Center);
  toast->setSpacing(Tokens::Space::Sm);
  toast->setPadding(Tokens::Space::Sm, Tokens::Space::Md);
  toast->setBackground(ColorRole::PopoverBg, Tokens::Radius::Lg);
  const ColorRole iconRole =
      (tone == ToastTone::Danger) ? ColorRole::Danger :
      (tone == ToastTone::Success) ? ColorRole::Success :
      (tone == ToastTone::Warning) ? ColorRole::Warning : ColorRole::TextMuted;

  if (tone != ToastTone::Neutral) {
    auto* ic = new Icon();
    ic->setIcon(tone == ToastTone::Success ? IconId::CircleCheck : IconId::Info);
    ic->setSize(14.0);
    ic->setColorRole(iconRole);
    toast->addChild(ic, 0.0);
  }

  auto* lbl = new Label();
  lbl->setText(text);
  lbl->setFontSize(Tokens::Type::BodySm);
  lbl->setColorRole(ColorRole::Text);
  toast->addChild(lbl, 0.0);

  if (!actionLabel.isEmpty() && onAction) {
    auto* btn = new Button();
    btn->setText(actionLabel);
    btn->setVariant(ButtonVariant::Primary);
    btn->setFontSize(Tokens::Type::Label);
    btn->setControlHeight(Tokens::ControlSize::Xs);
    btn->setRadius(Tokens::Radius::Sm);
    QPointer<Window> self(this);
    btn->setOnClick([self, fn = std::move(onAction)]() {
      if (self) self->hideToast();
      fn();
    });
    toast->addChild(btn, 0.0);
  }

  toast->relayout(true);
  const qreal tw = std::min<qreal>(width() - 32.0, std::max<qreal>(120.0, toast->implicitWidth()));
  const qreal th = std::max<qreal>(36.0, toast->implicitHeight());
  toast->setSize(QSizeF(tw, th));
  toast->relayout(true);
  toast->setTransformOrigin(QQuickItem::Center);

  auto& st = motionStateFor(this);
  detail::stopTaggedAnim(this, "toast_open");
  detail::stopTaggedAnim(this, "toast_close");
  destroyQuickItemNow(st.closingToast);
  destroyShadowNow(st.closingToastShadow);
  destroyShadowNow(st.toastShadow);

  auto* shadow = new detail::DropShadowItem(detail::ShadowLevel::Toast, Tokens::Radius::Lg, contentItem());
  shadow->setParent(contentItem());
  shadow->setZ(979.5);
  st.toastShadow = shadow;

  m_toastItem = toast;
  positionToast();
  const qreal targetX = toast->x();
  const qreal targetY = toast->y();

  QPointer<FlexItem> safeToast(toast);
  QPointer<detail::DropShadowItem> safeShadow(shadow);
  detail::animateScalar(this, "toast_open", 0.0, 1.0, 230, QEasingCurve::OutCubic,
                        [safeToast, safeShadow, targetX, targetY](qreal p) {
                          if (!safeToast) return;
                          safeToast->setPosition(QPointF(targetX, targetY + (1.0 - p) * 14.0));
                          safeToast->setScale(0.95 + 0.05 * p);
                          safeToast->setOpacity(std::clamp<qreal>(p * 1.4, 0.0, 1.0));
                          if (safeShadow) safeShadow->syncToTarget(safeToast, QQuickItem::Center);
                        });

  if (!m_toastTimer) {
    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, this, &Window::hideToast);
  }
  m_toastTimer->start(std::max(1000, durationMs));
}

void Window::hideToast() {
  if (m_toastTimer) m_toastTimer->stop();
  if (!m_toastItem) return;
  auto& st = motionStateFor(this);
  detail::stopTaggedAnim(this, "toast_open");
  detail::stopTaggedAnim(this, "toast_close");
  destroyQuickItemNow(st.closingToast);
  destroyShadowNow(st.closingToastShadow);

  FlexItem* dead = m_toastItem;
  detail::DropShadowItem* deadShadow = st.toastShadow;
  m_toastItem = nullptr;
  st.toastShadow = nullptr;
  st.closingToast = dead;
  st.closingToastShadow = deadShadow;

  const qreal startOp = dead->opacity();
  const qreal startScale = dead->scale();
  QPointer<FlexItem> safeDead(dead);
  QPointer<detail::DropShadowItem> safeShadow(deadShadow);
  QPointer<Window> self(this);

  detail::animateScalar(
      this, "toast_close", 0.0, 1.0, 160, QEasingCurve::InCubic,
      [safeDead, safeShadow, startOp, startScale](qreal t) {
        if (safeDead) {
          safeDead->setOpacity(startOp * (1.0 - t));
          safeDead->setScale(startScale + (0.94 - startScale) * t);
          if (safeShadow) safeShadow->syncToTarget(safeDead, QQuickItem::Center);
        }
      },
      [self, safeDead, safeShadow]() {
        if (self) {
          auto& s = motionStateFor(self);
          if (s.closingToast == safeDead) s.closingToast = nullptr;
          if (s.closingToastShadow == safeShadow) s.closingToastShadow = nullptr;
        }
        if (safeDead) {
          safeDead->setVisible(false);
          safeDead->setParentItem(nullptr);
          safeDead->deleteLater();
        }
        if (safeShadow) {
          safeShadow->setVisible(false);
          safeShadow->setParentItem(nullptr);
          safeShadow->deleteLater();
        }
      });
}

void Window::positionToast() {
  if (!m_toastItem) return;
  const qreal x = std::max<qreal>(16.0, (width() - m_toastItem->width()) * 0.5);
  const qreal y = std::max<qreal>(16.0, height() - m_toastItem->height() - 22.0);
  m_toastItem->setPosition(QPointF(x, y));
  auto& st = motionStateFor(this);
  if (st.toastShadow) st.toastShadow->syncToTarget(m_toastItem, QQuickItem::Center);
}

void Window::showShortcutsSheet(const QString& appTitle, const std::vector<ShortcutGroup>& groups) {
  if (groups.empty()) return;
  const qreal cardW = std::min<qreal>(560.0, std::max<qreal>(340.0, width() - 48.0));
  const qreal cardH = std::min<qreal>(520.0, std::max<qreal>(260.0, height() - 64.0));

  auto* card = new FlexItem(FlexDirection::Column);
  card->setBackground(ColorRole::SidebarBg, Tokens::Radius::Window);
  card->setFixedWidth(cardW);
  card->setFixedHeight(cardH);
  card->setClip(true);

  auto* hdr = new FlexItem(FlexDirection::Row);
  hdr->setAlign(FlexAlign::Center);
  hdr->setFixedHeight(44.0);
  hdr->setPadding(0.0, 10.0);
  auto* hdrPadL = new Spacer();
  hdrPadL->setImplicitWidth(6.0);
  hdr->addChild(hdrPadL, 0.0);
  auto* title = new Label();
  title->setText(appTitle + QStringLiteral(" — Keyboard Shortcuts"));
  title->setFontSize(Tokens::Type::TitleSm);
  title->setFontWeight(QFont::DemiBold);
  hdr->addChild(title, 1.0);
  QPointer<Window> self(this);
  hdr->addChild(makeWindowControlButton(IconId::X, [self]() { if (self) self->hideOverlay(); }), 0.0);
  card->addChild(hdr, 0.0);
  card->addChild(new Divider(false), 0.0);

  auto* sv = new ScrollView();
  sv->setContentPadding(Tokens::Space::Md, Tokens::Space::Lg);
  sv->setContentSpacing(Tokens::Space::Md);

  for (const ShortcutGroup& g : groups) {
    auto* sec = new FlexItem(FlexDirection::Column);
    sec->setSpacing(Tokens::Space::Xs);

    auto* gLbl = new Label();
    gLbl->setText(g.title);
    gLbl->setFontSize(Tokens::Type::Caption);
    gLbl->setFontWeight(QFont::DemiBold);
    gLbl->setColorRole(ColorRole::TextMuted);
    sec->addChild(gLbl, 0.0);

    auto* box = new FlexItem(FlexDirection::Column);
    box->setBackground(ColorRole::Surface, Tokens::Radius::Lg);
    box->setPadding(Tokens::Space::Xs, Tokens::Space::Md);
    box->setSpacing(2.0);
    for (const ShortcutHint& h : g.items) {
      auto* row = new FlexItem(FlexDirection::Row);
      row->setAlign(FlexAlign::Center);
      row->setMinHeight(28.0);
      auto* desc = new Label();
      desc->setText(h.description);
      desc->setFontSize(Tokens::Type::BodySm);
      desc->setColorRole(ColorRole::Text);
      row->addChild(desc, 1.0);
      auto* sc = new ShortcutLabel();
      sc->setShortcut(h.keys);
      row->addChild(sc, 0.0);
      box->addChild(row, 0.0);
    }
    sec->addChild(box, 0.0);
    sv->content()->addChild(sec, 0.0);
  }
  card->addChild(sv, 1.0);
  card->setSize(QSizeF(cardW, cardH));
  card->relayout(true);
  sv->syncContentGeometry();

  const QPointF pos((width() - cardW) * 0.5, (height() - cardH) * 0.5);
  showOverlay(card, pos, true);
}

} // namespace lerp::kit
