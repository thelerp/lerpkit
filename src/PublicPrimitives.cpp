#include "PublicPrimitives.hpp"
#include "ContinuousRect.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"
#include "TextAtlas.hpp"
#include "lerp/kit/LerpKit.hpp"

#include <QClipboard>
#include <QCursor>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QInputDevice>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLineF>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPointer>
#include <QPointingDevice>
#include <QStyleHints>
#include <QTextLayout>
#include <QTextOption>
#include <QTouchEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace lerp::kit::detail {

PointerArea::PointerArea(QQuickItem* parent)
    : QQuickItem(parent) {
  setAcceptedMouseButtons(Qt::LeftButton);
}

void PointerArea::setHoverEnabled(bool enabled) {
  setAcceptHoverEvents(enabled);
  if (!enabled) setHoveredState(false);
}

void PointerArea::setAcceptedButtons(Qt::MouseButtons buttons) {
  setAcceptedMouseButtons(buttons);
}

void PointerArea::setCursorShape(Qt::CursorShape shape) {
  setCursor(QCursor(shape));
}

void PointerArea::unsetCursorShape() {
  unsetCursor();
}

void PointerArea::setPreventStealing(bool prevent) {
  m_preventStealing = prevent;
  if (prevent && m_pressed) {
    setKeepMouseGrab(true);
    setKeepTouchGrab(true);
  } else if (!prevent) {
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
  }
}

void PointerArea::setHoveredState(bool h) {
  if (m_hovered == h) return;
  m_hovered = h;
  emit hoveredChanged();
}

void PointerArea::setPressedState(bool p) {
  if (m_pressed == p) return;
  m_pressed = p;
  emit pressedChanged();
}

void PointerArea::cancelInteraction() {
  setKeepMouseGrab(false);
  setKeepTouchGrab(false);
  const bool wasPressed = m_pressed;
  m_pressedButtons = Qt::NoButton;
  m_suppressedClickButtons = Qt::NoButton;
  QPointer<PointerArea> self(this);
  setHoveredState(false);
  if (!self) return;
  if (wasPressed) {
    setPressedState(false);
    if (!self) return;
    emit canceled();
  }
}

void PointerArea::hoverEnterEvent(QHoverEvent* ev) {
  if (!isEnabled()) return;
  QPointer<PointerArea> self(this);
  setHoveredState(true);
  if (!self || !ev) return;
  emit positionChanged(ev->position(), Qt::NoButton, ev->modifiers());
}

void PointerArea::hoverMoveEvent(QHoverEvent* ev) {
  if (!isEnabled()) return;
  QPointer<PointerArea> self(this);
  setHoveredState(true);
  if (!self || !ev) return;
  emit positionChanged(ev->position(), Qt::NoButton, ev->modifiers());
}

void PointerArea::hoverLeaveEvent(QHoverEvent*) {
  setHoveredState(false);
}

void PointerArea::mousePressEvent(QMouseEvent* ev) {
  if (!ev || !isEnabled() || !(ev->button() & acceptedMouseButtons())) {
    if (ev) ev->ignore();
    return;
  }
  ev->accept();
  const Qt::MouseButton btn = ev->button();
  const QPointF pos = ev->position();
  const Qt::KeyboardModifiers mods = ev->modifiers();
  m_suppressedClickButtons &= ~btn;
  m_pressedButtons |= btn;
  if (m_preventStealing) {
    setKeepMouseGrab(true);
    setKeepTouchGrab(true);
  }
  QPointer<PointerArea> self(this);
  if (acceptHoverEvents()) {
    setHoveredState(contains(pos));
    if (!self) return;
  }
  setPressedState(m_pressedButtons != Qt::NoButton);
  if (!self) return;
  emit pressed(pos, btn, mods);
}

void PointerArea::mouseMoveEvent(QMouseEvent* ev) {
  if (!ev || !isEnabled()) return;
  if (m_pressed) {
    ev->accept();
    const QPointF pos = ev->position();
    const Qt::MouseButtons btns = ev->buttons();
    const Qt::KeyboardModifiers mods = ev->modifiers();
    QPointer<PointerArea> self(this);
    if (acceptHoverEvents()) {
      setHoveredState(contains(pos));
      if (!self) return;
    }
    emit positionChanged(pos, btns, mods);
  }
}

void PointerArea::mouseReleaseEvent(QMouseEvent* ev) {
  if (!ev) return;
  const Qt::MouseButton btn = ev->button();
  if (btn != Qt::NoButton && !(btn & acceptedMouseButtons())) {
    ev->ignore();
    return;
  }
  const QPointF pos = ev->position();
  const Qt::KeyboardModifiers mods = ev->modifiers();
  const bool wasButtonPressed = (btn != Qt::NoButton)
                                    ? ((m_pressedButtons & btn) != 0)
                                    : (m_pressedButtons != Qt::NoButton);
  const bool suppressClick = (btn != Qt::NoButton)
                                 ? ((m_suppressedClickButtons & btn) != 0)
                                 : (m_suppressedClickButtons != Qt::NoButton);
  if (btn != Qt::NoButton) {
    m_pressedButtons &= ~btn;
    m_suppressedClickButtons &= ~btn;
  } else {
    m_pressedButtons = Qt::NoButton;
    m_suppressedClickButtons = Qt::NoButton;
  }
  if ((ev->buttons() & acceptedMouseButtons()) == Qt::NoButton) {
    m_pressedButtons = Qt::NoButton;
    m_suppressedClickButtons = Qt::NoButton;
  }
  const bool stillPressed = (m_pressedButtons != Qt::NoButton);
  if (!stillPressed) {
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
  }
  ev->accept();
  QPointer<PointerArea> self(this);
  setPressedState(stillPressed);
  if (!self) return;
  if (!stillPressed && acceptHoverEvents()) {
    setHoveredState(contains(pos));
    if (!self) return;
  }
  if (!wasButtonPressed) return;
  emit released(pos, btn, mods);
  if (!self) return;
  if (!suppressClick && isEnabled() && contains(pos)) {
    emit clicked(pos, btn, mods);
  }
}

void PointerArea::mouseDoubleClickEvent(QMouseEvent* ev) {
  if (!ev || !isEnabled() || !(ev->button() & acceptedMouseButtons())) {
    if (ev) ev->ignore();
    return;
  }
  ev->accept();
  const Qt::MouseButton btn = ev->button();
  const QPointF pos = ev->position();
  const Qt::KeyboardModifiers mods = ev->modifiers();
  const bool hasDbl = isSignalConnected(QMetaMethod::fromSignal(&PointerArea::doubleClicked));
  m_pressedButtons |= btn;
  if (m_preventStealing) {
    setKeepMouseGrab(true);
    setKeepTouchGrab(true);
  }
  QPointer<PointerArea> self(this);
  setPressedState(true);
  if (!self) return;
  if (hasDbl) {
    m_suppressedClickButtons |= btn;
    emit doubleClicked(pos, btn, mods);
  }
}

void PointerArea::mouseUngrabEvent() {
  cancelInteraction();
}

void PointerArea::touchUngrabEvent() {
  cancelInteraction();
}

void PointerArea::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  const bool lostState =
      ((change == ItemVisibleHasChanged || change == ItemEnabledHasChanged) && !value.boolValue) ||
      (change == ItemSceneChange && !value.window);
  if (lostState) {
    cancelInteraction();
  }
}

namespace {

[[nodiscard]] bool isTouchSynthesizedMouse(const QMouseEvent* me) noexcept {
  if (!me) return false;
  if (me->source() != Qt::MouseEventNotSynthesized) return true;
  const auto* dev = me->pointingDevice();
  return dev && dev->type() == QInputDevice::DeviceType::TouchScreen;
}

[[nodiscard]] qreal dragThresholdPx() {
  const QStyleHints* hints = QGuiApplication::styleHints();
  return static_cast<qreal>(hints ? hints->startDragDistance() : 10);
}

} // namespace

SmoothScrollArea::SmoothScrollArea(QQuickItem* parent)
    : QQuickItem(parent) {
  setClip(true);
  setAcceptTouchEvents(true);
  setFiltersChildMouseEvents(true);
  m_content = new QQuickItem(this);
}

void SmoothScrollArea::setContentY(qreal y) {
  cancelWheelAnim();
  applyContentY(y);
}

void SmoothScrollArea::applyContentY(qreal y) {
  const qreal maxY = std::max<qreal>(0.0, m_contentH - height());
  const qreal clamped = std::clamp<qreal>(y, 0.0, maxY);
  if (std::abs(m_contentY - clamped) < 1e-4) return;
  m_contentY = clamped;
  syncContentPosition();
  emit contentYChanged();
}

void SmoothScrollArea::setContentWidth(qreal w) {
  const qreal clamped = std::max<qreal>(0.0, w);
  if (qFuzzyCompare(m_contentW, clamped)) return;
  m_contentW = clamped;
  if (m_content) m_content->setWidth(clamped);
}

void SmoothScrollArea::setContentHeight(qreal h) {
  const qreal clamped = std::max<qreal>(0.0, h);
  if (qFuzzyCompare(m_contentH, clamped)) return;
  m_contentH = clamped;
  if (m_content) m_content->setHeight(clamped);
  const qreal maxY = std::max<qreal>(0.0, m_contentH - height());
  if (m_animActive && m_targetY > maxY) {
    cancelWheelAnim();
  }
  if (m_contentY > maxY) {
    applyContentY(maxY);
  }
}

void SmoothScrollArea::cancelWheelAnim() {
  stopTaggedAnim(this, "flick_wheel");
  m_animActive = false;
  m_targetY = m_contentY;
}

void SmoothScrollArea::resetTouchState() {
  setKeepTouchGrab(false);
  setKeepMouseGrab(false);
  m_touchActive = false;
  m_touchDragging = false;
  m_mouseTouchActive = false;
  m_touchPointId = -1;
  m_touchVelocityY = 0.0;
}

bool SmoothScrollArea::exceedsVerticalDragThreshold(QPointF curPos) const {
  const qreal dy = curPos.y() - m_touchPressPos.y();
  const qreal dx = curPos.x() - m_touchPressPos.x();
  return std::abs(dy) > dragThresholdPx() && std::abs(dy) >= std::abs(dx);
}

void SmoothScrollArea::advanceTouchDrag(qreal curY) {
  const qreal deltaY = m_touchLastY - curY;
  const qint64 dtMs = std::max<qint64>(1, m_touchTimer.restart());
  m_touchLastY = curY;
  const qreal instVel = (deltaY * 1000.0) / static_cast<qreal>(dtMs);
  m_touchVelocityY = m_touchVelocityY * 0.4 + instVel * 0.6;
  applyContentY(m_contentY + deltaY);
}

void SmoothScrollArea::startTouchInertia(qreal maxY) {
  if (std::abs(m_touchVelocityY) <= 60.0) return;
  constexpr qreal kDecel = 1800.0; // dp/s^2
  const qreal v = std::clamp<qreal>(m_touchVelocityY, -4500.0, 4500.0);
  const qreal vAbs = std::abs(v);
  const qreal dist = (v * vAbs) / (2.0 * kDecel);
  const qreal target = std::clamp<qreal>(m_contentY + dist, 0.0, maxY);
  const qreal clampedDist = std::abs(target - m_contentY);
  if (clampedDist <= 1.0) return;

  const qreal disc = std::max<qreal>(0.0, vAbs * vAbs - 2.0 * kDecel * clampedDist);
  const qreal tSec = (vAbs - std::sqrt(disc)) / kDecel;
  const int durMs = std::clamp(static_cast<int>(std::round(tSec * 1000.0)), 32, 680);

  m_targetY = target;
  m_animActive = true;
  QPointer<SmoothScrollArea> self(this);
  animateScalar(
      this, "flick_wheel", m_contentY, target, durMs, QEasingCurve::OutQuad,
      [self](qreal y) {
        if (auto* s = self.data()) s->applyContentY(y);
      },
      [self]() {
        if (auto* s = self.data()) s->m_animActive = false;
      });
}

void SmoothScrollArea::wheelEvent(QWheelEvent* ev) {
  if (!ev) return;
  if (ev->modifiers() & Qt::ControlModifier) {
    ev->ignore();
    return;
  }
  const qreal maxY = std::max<qreal>(0.0, m_contentH - height());
  if (maxY <= 0.5) {
    m_gestureScrolled = false;
    m_wheelPixelRemainder = 0.0;
    ev->ignore();
    return;
  }

  const bool isTouchpad =
      (ev->deviceType() == QInputDevice::DeviceType::TouchPad) ||
      (ev->phase() != Qt::NoScrollPhase);
  if (isTouchpad) {
    const Qt::ScrollPhase phase = ev->phase();
    if (phase == Qt::ScrollBegin) {
      cancelWheelAnim();
      m_wheelPixelRemainder = 0.0;
      m_gestureScrolled = false;
    } else if (phase == Qt::ScrollEnd) {
      m_wheelPixelRemainder = 0.0;
      const bool wasMine = m_gestureScrolled;
      m_gestureScrolled = false;
      if (wasMine) ev->accept();
      else ev->ignore();
      return;
    }

    qreal rawDelta = static_cast<qreal>(ev->pixelDelta().y());
    if (ev->pixelDelta().isNull() && ev->angleDelta().y() != 0) {
      rawDelta = (static_cast<qreal>(ev->angleDelta().y()) / 120.0) * 60.0;
    }
    if (rawDelta == 0.0) {
      if ((phase == Qt::ScrollMomentum || phase == Qt::ScrollUpdate) && m_gestureScrolled) {
        ev->accept();
      } else {
        ev->ignore();
      }
      return;
    }

    cancelWheelAnim();
    const qreal dpr = itemDpr(this);
    const qreal totalDelta = rawDelta + m_wheelPixelRemainder;
    const qreal step = std::trunc(totalDelta * dpr) / dpr;
    m_wheelPixelRemainder = totalDelta - step;

    if (step == 0.0) {
      if (m_gestureScrolled) ev->accept();
      else ev->ignore();
      return;
    }

    const qreal nextY = std::clamp<qreal>(m_contentY - step, 0.0, maxY);
    if (std::abs(nextY - m_contentY) < 1e-4) {
      m_wheelPixelRemainder = 0.0;
      if (phase == Qt::ScrollMomentum && m_gestureScrolled) {
        ev->accept();
        return;
      }
      ev->ignore();
      return;
    }

    m_gestureScrolled = true;
    m_targetY = nextY;
    applyContentY(nextY);
    ev->accept();
    return;
  }

  qreal dy = static_cast<qreal>(ev->angleDelta().y());
  if (dy == 0.0 && !ev->pixelDelta().isNull()) {
    dy = static_cast<qreal>(ev->pixelDelta().y()) * 8.0;
  }
  if (!std::isfinite(dy) || dy == 0.0) {
    ev->ignore();
    return;
  }

  const int dir = (dy > 0.0) ? 1 : -1;
  const bool continuing =
      m_wheelTimer.isValid() && m_wheelTimer.elapsed() < 155 && dir == m_lastWheelDir;
  if (!continuing) {
    m_wheelStreak = 0;
    m_wheelAngleAccum = 0.0;
  } else {
    m_wheelAngleAccum += std::abs(dy);
    if (m_wheelAngleAccum >= 120.0) {
      const int ticks = static_cast<int>(m_wheelAngleAccum / 120.0);
      m_wheelAngleAccum -= static_cast<qreal>(ticks) * 120.0;
      m_wheelStreak = std::min(m_wheelStreak + ticks, 6);
    }
  }
  m_lastWheelDir = dir;
  m_wheelTimer.restart();

  const qreal accel = 1.0 + static_cast<qreal>(m_wheelStreak) * 0.22;
  const qreal step = -(dy / 120.0) * 115.0 * accel;
  const qreal baseY = m_animActive ? m_targetY : m_contentY;
  const qreal nextTarget = std::clamp<qreal>(baseY + step, 0.0, maxY);
  if (std::abs(nextTarget - m_contentY) < 0.5) {
    // Allow parent ScrollView to handle scroll when already at top/bottom boundary.
    ev->ignore();
    return;
  }
  m_targetY = nextTarget;
  m_animActive = true;
  QPointer<SmoothScrollArea> self(this);
  animateScalar(
      this, "flick_wheel", m_contentY, nextTarget, 78, QEasingCurve::OutCubic,
      [self](qreal y) {
        if (auto* s = self.data()) s->applyContentY(y);
      },
      [self]() {
        if (auto* s = self.data()) s->m_animActive = false;
      });
  ev->accept();
}

bool SmoothScrollArea::childMouseEventFilter(QQuickItem* item, QEvent* ev) {
  if (!item || !ev || item == this || !isEnabled() || !isVisible()) return false;
  const qreal maxY = std::max<qreal>(0.0, m_contentH - height());

  switch (ev->type()) {
  case QEvent::TouchBegin: {
    if (maxY <= 0.5) return false;
    auto* te = static_cast<QTouchEvent*>(ev);
    if (!m_touchDragging && !te->points().isEmpty()) {
      const auto& pt = te->points().first();
      m_touchActive = true;
      m_touchDragging = false;
      m_mouseTouchActive = false;
      m_touchPointId = pt.id();
      m_touchPressPos = mapFromScene(pt.scenePosition());
      m_touchLastY = m_touchPressPos.y();
      m_touchVelocityY = 0.0;
      m_touchTimer.restart();
    }
    return false;
  }
  case QEvent::TouchUpdate: {
    auto* te = static_cast<QTouchEvent*>(ev);
    if (!m_touchActive || m_touchPointId < 0) return false;
    const QEventPoint* found = nullptr;
    for (const auto& p : te->points()) {
      if (p.id() == m_touchPointId) {
        found = &p;
        break;
      }
    }
    if (!found) return false;

    if (found->state() == QEventPoint::Released) {
      const bool wasDragging = m_touchDragging;
      if (wasDragging && maxY > 0.5) {
        startTouchInertia(maxY);
      }
      resetTouchState();
      if (wasDragging) {
        te->accept();
        return true;
      }
      return false;
    }

    if (maxY <= 0.5) return false;

    const QPointF localPos = mapFromScene(found->scenePosition());
    if (!m_touchDragging) {
      if (item->keepMouseGrab() || item->keepTouchGrab()) return false;
      if (!exceedsVerticalDragThreshold(localPos)) {
        return false;
      }
      cancelWheelAnim();
      m_touchDragging = true;
      m_touchLastY = localPos.y();
      m_touchVelocityY = 0.0;
      m_touchTimer.restart();
      grabTouchPoints({m_touchPointId});
      setKeepTouchGrab(true);
      te->accept();
      return true;
    }

    advanceTouchDrag(localPos.y());
    te->accept();
    return true;
  }
  case QEvent::TouchEnd:
  case QEvent::TouchCancel: {
    auto* te = static_cast<QTouchEvent*>(ev);
    if (!m_touchActive) return false;
    const bool wasDragging = m_touchDragging;
    if (wasDragging && maxY > 0.5 && ev->type() == QEvent::TouchEnd) {
      startTouchInertia(maxY);
    }
    resetTouchState();
    if (wasDragging) {
      te->accept();
      return true;
    }
    return false;
  }
  case QEvent::MouseButtonPress: {
    if (maxY <= 0.5 || m_touchDragging) return false;
    auto* me = static_cast<QMouseEvent*>(ev);
    if (isTouchSynthesizedMouse(me) && me->button() == Qt::LeftButton) {
      m_mouseTouchActive = true;
      m_touchActive = false;
      m_touchDragging = false;
      m_touchPointId = -1;
      m_touchPressPos = mapFromScene(me->scenePosition());
      m_touchLastY = m_touchPressPos.y();
      m_touchVelocityY = 0.0;
      m_touchTimer.restart();
    }
    return false;
  }
  case QEvent::MouseMove: {
    if (maxY <= 0.5) return false;
    auto* me = static_cast<QMouseEvent*>(ev);
    if (!m_mouseTouchActive || !isTouchSynthesizedMouse(me)) return false;
    const QPointF localPos = mapFromScene(me->scenePosition());
    if (!m_touchDragging) {
      if (item->keepMouseGrab() || item->keepTouchGrab()) return false;
      if (!exceedsVerticalDragThreshold(localPos)) {
        return false;
      }
      cancelWheelAnim();
      m_touchDragging = true;
      m_touchLastY = localPos.y();
      m_touchVelocityY = 0.0;
      m_touchTimer.restart();
      grabMouse();
      setKeepMouseGrab(true);
      me->accept();
      return true;
    }
    advanceTouchDrag(localPos.y());
    me->accept();
    return true;
  }
  case QEvent::MouseButtonRelease: {
    auto* me = static_cast<QMouseEvent*>(ev);
    if (!m_mouseTouchActive || !isTouchSynthesizedMouse(me)) return false;
    const bool wasDragging = m_touchDragging;
    if (wasDragging && maxY > 0.5) {
      startTouchInertia(maxY);
    }
    resetTouchState();
    if (wasDragging) {
      me->accept();
      return true;
    }
    return false;
  }
  default:
    return false;
  }
}

void SmoothScrollArea::touchEvent(QTouchEvent* ev) {
  if (!ev) return;
  const qreal maxY = std::max<qreal>(0.0, m_contentH - height());

  if (ev->type() == QEvent::TouchEnd || ev->type() == QEvent::TouchCancel) {
    if (m_touchActive) {
      const bool wasDragging = m_touchDragging;
      if (wasDragging && maxY > 0.5 && ev->type() == QEvent::TouchEnd) {
        startTouchInertia(maxY);
      }
      resetTouchState();
      ev->accept();
      return;
    }
    ev->ignore();
    return;
  }

  if (ev->points().isEmpty()) {
    ev->ignore();
    return;
  }

  if (ev->type() == QEvent::TouchUpdate && m_touchActive) {
    const QEventPoint* found = nullptr;
    for (const auto& p : ev->points()) {
      if (p.id() == m_touchPointId) {
        found = &p;
        break;
      }
    }
    if (!found) {
      ev->ignore();
      return;
    }
    if (found->state() == QEventPoint::Released) {
      const bool wasDragging = m_touchDragging;
      if (wasDragging && maxY > 0.5) startTouchInertia(maxY);
      resetTouchState();
      ev->accept();
      return;
    }

    if (maxY <= 0.5) {
      ev->ignore();
      return;
    }

    const QPointF curPos = found->position();
    if (!m_touchDragging) {
      if (!exceedsVerticalDragThreshold(curPos)) {
        ev->accept();
        return;
      }
      m_touchDragging = true;
      setKeepTouchGrab(true);
      m_touchLastY = curPos.y();
      m_touchVelocityY = 0.0;
      m_touchTimer.restart();
    }

    advanceTouchDrag(curPos.y());
    ev->accept();
    return;
  }

  if (maxY <= 0.5) {
    ev->ignore();
    return;
  }

  if (ev->type() == QEvent::TouchBegin) {
    cancelWheelAnim();
    const auto& pt = ev->points().first();
    m_touchActive = true;
    m_touchDragging = false;
    m_mouseTouchActive = false;
    m_touchPointId = pt.id();
    m_touchPressPos = pt.position();
    m_touchLastY = pt.position().y();
    m_touchVelocityY = 0.0;
    m_touchTimer.restart();
    ev->accept();
    return;
  }

  ev->ignore();
}

void SmoothScrollArea::touchUngrabEvent() {
  resetTouchState();
}

void SmoothScrollArea::mouseMoveEvent(QMouseEvent* ev) {
  if (!ev || !m_mouseTouchActive || !m_touchDragging) {
    if (ev) ev->ignore();
    return;
  }
  advanceTouchDrag(ev->position().y());
  ev->accept();
}

void SmoothScrollArea::mouseReleaseEvent(QMouseEvent* ev) {
  if (!ev || !m_mouseTouchActive) {
    if (ev) ev->ignore();
    return;
  }
  const qreal maxY = std::max<qreal>(0.0, m_contentH - height());
  if (m_touchDragging && maxY > 0.5) {
    startTouchInertia(maxY);
  }
  resetTouchState();
  ev->accept();
}

void SmoothScrollArea::mouseUngrabEvent() {
  resetTouchState();
}

void SmoothScrollArea::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (!qFuzzyCompare(newGeo.height(), oldGeo.height())) {
    const qreal maxY = std::max<qreal>(0.0, m_contentH - newGeo.height());
    if (m_animActive && m_targetY > maxY) {
      cancelWheelAnim();
    }
    if (m_contentY > maxY) {
      applyContentY(maxY);
    }
  }
}

void SmoothScrollArea::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged) {
    syncContentPosition();
  } else if ((change == ItemSceneChange && !value.window) ||
             ((change == ItemVisibleHasChanged || change == ItemEnabledHasChanged) &&
              !value.boolValue)) {
    cancelWheelAnim();
    resetTouchState();
  }
}

void SmoothScrollArea::syncContentPosition() {
  if (!m_content) return;
  m_content->setY(-snapToDpr(this, m_contentY));
}

namespace {

constexpr std::size_t kMaxUndoEntries = 64;
constexpr qreal kSelectionCornerRadius = 3.0;

[[nodiscard]] int classifyCharAt(const QString& text, int idx) {
  if (idx < 0 || idx >= text.size()) return 0;
  char32_t cp = text[idx].unicode();
  if (text[idx].isHighSurrogate() && idx + 1 < text.size() && text[idx + 1].isLowSurrogate()) {
    cp = QChar::surrogateToUcs4(text[idx], text[idx + 1]);
  }
  if (QChar::isSpace(cp)) return 0;
  if (QChar::isLetterOrNumber(cp) || cp == U'_') return 1;
  return 2;
}

} // namespace

TextInputItem::TextInputItem(QQuickItem* parent)
    : QQuickItem(parent) {
  setClip(true);
  setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
  setCursor(Qt::IBeamCursor);
  setFlag(ItemAcceptsInputMethod, true);

  m_selRect = new ContinuousRect(this);
  m_selRect->setRadius(3.0);
  m_selRect->setVisible(false);
  m_selRect->setZ(0);

  m_textView = new TextItem(this);
  m_textView->setElideMode(Qt::ElideNone);
  m_textView->setMaximumLineCount(1);
  m_textView->setVAlign(Qt::AlignVCenter);
  m_textView->setZ(1);

  m_preeditLine = new ContinuousRect(this);
  m_preeditLine->setRadius(0.0);
  m_preeditLine->setVisible(false);
  m_preeditLine->setZ(2);

  m_caretRect = new ContinuousRect(this);
  m_caretRect->setRadius(0.75);
  m_caretRect->setVisible(false);
  m_caretRect->setZ(3);

  m_blinkTimer = new QTimer(this);
  m_blinkTimer->setInterval(530);
  connect(m_blinkTimer, &QTimer::timeout, this, [this]() {
    m_caretOn = !m_caretOn;
    if (m_caretRect) m_caretRect->setVisible(hasActiveFocus() && m_caretOn);
  });

  resetUndoHistory();
}

void TextInputItem::resetUndoHistory() {
  m_undoStack.clear();
  m_undoIndex = 0;
  m_lastEditKind = EditKind::None;
  if (m_echoMode != Password) {
    m_undoStack.push_back(UndoSnapshot{m_text, m_cursor, m_anchor});
  }
}

void TextInputItem::pushUndoState(EditKind kind) {
  if (m_echoMode == Password) {
    m_undoStack.clear();
    m_undoIndex = 0;
    return;
  }
  if (m_undoStack.empty()) {
    m_undoStack.push_back(UndoSnapshot{m_text, m_cursor, m_anchor});
    m_undoIndex = 0;
    m_lastEditKind = kind;
    m_lastEditTimer.restart();
    return;
  }

  // Drop redo tail after a new edit
  if (m_undoIndex + 1 < m_undoStack.size()) {
    m_undoStack.resize(m_undoIndex + 1);
  }

  const bool canCoalesce =
      (kind == EditKind::Insert || kind == EditKind::Delete) &&
      kind == m_lastEditKind &&
      m_lastEditTimer.isValid() &&
      m_lastEditTimer.elapsed() < 800 &&
      m_undoIndex > 0;

  if (canCoalesce) {
    m_undoStack[m_undoIndex] = UndoSnapshot{m_text, m_cursor, m_anchor};
  } else {
    m_undoStack.push_back(UndoSnapshot{m_text, m_cursor, m_anchor});
    if (m_undoStack.size() > kMaxUndoEntries) {
      m_undoStack.erase(m_undoStack.begin());
    }
    m_undoIndex = m_undoStack.size() - 1;
  }
  m_lastEditKind = kind;
  m_lastEditTimer.restart();
}

void TextInputItem::applyUndoSnapshot(const UndoSnapshot& s) {
  const bool changed = (m_text != s.text);
  m_text = s.text;
  m_preedit.clear();
  m_cursor = std::clamp(s.cursor, 0, static_cast<int>(m_text.size()));
  m_anchor = std::clamp(s.anchor, 0, static_cast<int>(m_text.size()));
  m_lastEditKind = EditKind::None;
  resetCaretBlink();
  syncVisuals();
  updatePrimarySelection();
  updateInputMethod();
  if (changed) emit textChanged();
  emit cursorPositionChanged();
}

void TextInputItem::undo() {
  if (!canUndo() || m_echoMode == Password) return;
  applyUndoSnapshot(m_undoStack[--m_undoIndex]);
}

void TextInputItem::redo() {
  if (!canRedo() || m_echoMode == Password) return;
  applyUndoSnapshot(m_undoStack[++m_undoIndex]);
}

void TextInputItem::copySelection() const {
  if (!hasSelection() || m_echoMode == Password) return;
  if (QClipboard* cb = QGuiApplication::clipboard()) {
    cb->setText(m_text.mid(selStart(), selEnd() - selStart()), QClipboard::Clipboard);
  }
}

void TextInputItem::cutSelection() {
  if (!hasSelection() || m_echoMode == Password) return;
  copySelection();
  replaceSelection(QString(), EditKind::Replace);
}

void TextInputItem::pasteFromClipboard(bool primarySelection) {
  QClipboard* cb = QGuiApplication::clipboard();
  if (!cb) return;
  const QClipboard::Mode mode = (primarySelection && cb->supportsSelection())
                                    ? QClipboard::Selection
                                    : QClipboard::Clipboard;
  QString pasted = cb->text(mode);
  pasted.replace(QLatin1Char('\r'), QLatin1Char(' '));
  pasted.replace(QLatin1Char('\n'), QLatin1Char(' '));
  if (!pasted.isEmpty()) {
    replaceSelection(pasted, EditKind::Replace);
  }
}

void TextInputItem::setText(const QString& text) {
  if (m_text == text) return;
  m_text = text;
  m_preedit.clear();
  m_cursor = static_cast<int>(m_text.size());
  m_anchor = m_cursor;
  resetUndoHistory();
  syncVisuals();
  updateInputMethod();
  emit textChanged();
  emit cursorPositionChanged();
}

void TextInputItem::setFont(const QFont& font) {
  if (m_font == font) return;
  m_font = font;
  if (m_textView) m_textView->setFont(font);
  syncVisuals();
}

void TextInputItem::setColor(const QColor& color) {
  if (m_color == color) return;
  m_color = color;
  if (m_textView) m_textView->setColor(color);
  if (m_caretRect) m_caretRect->setColor(color);
  if (m_preeditLine) m_preeditLine->setColor(color);
}

void TextInputItem::setSelectionColor(const QColor& color) {
  m_selColor = color;
  if (m_selRect) m_selRect->setColor(color);
}

void TextInputItem::setSelectedTextColor(const QColor& color) {
  if (m_selTextColor == color) return;
  m_selTextColor = color;
  syncVisuals();
}

void TextInputItem::setVAlign(Qt::Alignment align) {
  m_vAlign = align;
  if (m_textView) m_textView->setVAlign(align);
  syncVisuals();
}

void TextInputItem::setEchoMode(EchoMode mode) {
  if (m_echoMode == mode) return;
  m_echoMode = mode;
  if (mode == Password) {
    m_undoStack.clear();
    m_undoIndex = 0;
  } else {
    resetUndoHistory();
  }
  syncVisuals();
}

void TextInputItem::select(int start, int end) {
  const int len = static_cast<int>(m_text.size());
  m_anchor = std::clamp(start, 0, len);
  m_cursor = std::clamp(end, 0, len);
  syncVisuals();
  updatePrimarySelection();
  updateInputMethod();
  emit cursorPositionChanged();
}

void TextInputItem::selectAll() {
  select(0, static_cast<int>(m_text.size()));
}

void TextInputItem::deselect() {
  m_anchor = m_cursor;
  syncVisuals();
  updateInputMethod();
}

void TextInputItem::setCursorPosition(int pos) {
  const int clamped = std::clamp(pos, 0, static_cast<int>(m_text.size()));
  m_cursor = clamped;
  m_anchor = clamped;
  resetCaretBlink();
  syncVisuals();
  updateInputMethod();
  emit cursorPositionChanged();
}

void TextInputItem::clear() {
  if (m_text.isEmpty() && m_preedit.isEmpty()) return;
  m_text.clear();
  m_preedit.clear();
  m_cursor = 0;
  m_anchor = 0;
  m_scrollX = 0.0;
  pushUndoState(EditKind::Replace);
  syncVisuals();
  updateInputMethod();
  emit textChanged();
  emit cursorPositionChanged();
}

QString TextInputItem::displayString() const {
  QString s = m_text;
  if (!m_preedit.isEmpty()) {
    s.insert(std::clamp(m_cursor, 0, static_cast<int>(s.size())), m_preedit);
  }
  if (m_echoMode == Password) {
    return QString(s.size(), QChar(0x2022));
  }
  return s;
}

qreal TextInputItem::xForPos(int pos) const {
  const QString disp = displayString();
  const int clamped = std::clamp(pos, 0, static_cast<int>(disp.size()));
  if (clamped == 0) return 0.0;
  QTextLayout tl(disp, m_font);
  tl.beginLayout();
  QTextLine line = tl.createLine();
  tl.endLayout();
  return line.isValid() ? line.cursorToX(clamped) : QFontMetricsF(m_font).horizontalAdvance(disp.left(clamped));
}

int TextInputItem::posForX(qreal localX) const {
  const QString disp = displayString();
  if (disp.isEmpty()) return 0;
  QTextLayout tl(disp, m_font);
  tl.beginLayout();
  QTextLine line = tl.createLine();
  tl.endLayout();
  const qreal x = std::max<qreal>(0.0, localX + m_scrollX);
  return line.isValid() ? std::clamp(line.xToCursor(x), 0, static_cast<int>(m_text.size())) : 0;
}

int TextInputItem::prevCharPos(int pos) const {
  if (pos <= 0 || m_text.isEmpty()) return 0;
  QTextLayout tl(m_text, m_font);
  return std::clamp(tl.previousCursorPosition(pos, QTextLayout::SkipCharacters), 0, static_cast<int>(m_text.size()));
}

int TextInputItem::nextCharPos(int pos) const {
  const int len = static_cast<int>(m_text.size());
  if (pos >= len || m_text.isEmpty()) return len;
  QTextLayout tl(m_text, m_font);
  return std::clamp(tl.nextCursorPosition(pos, QTextLayout::SkipCharacters), 0, len);
}

int TextInputItem::wordLeft(int pos) const {
  if (pos <= 0 || m_text.isEmpty()) return 0;
  QTextLayout tl(m_text, m_font);
  return std::clamp(tl.previousCursorPosition(pos, QTextLayout::SkipWords), 0, static_cast<int>(m_text.size()));
}

int TextInputItem::wordRight(int pos) const {
  const int len = static_cast<int>(m_text.size());
  if (pos >= len || m_text.isEmpty()) return len;
  QTextLayout tl(m_text, m_font);
  return std::clamp(tl.nextCursorPosition(pos, QTextLayout::SkipWords), 0, len);
}

void TextInputItem::updatePrimarySelection() const {
  if (m_echoMode == Password || !hasSelection()) return;
  if (QClipboard* cb = QGuiApplication::clipboard(); cb && cb->supportsSelection()) {
    cb->setText(m_text.mid(selStart(), selEnd() - selStart()), QClipboard::Selection);
  }
}

void TextInputItem::updateInputMethod() const {
  if (!hasActiveFocus()) return;
  if (QInputMethod* im = QGuiApplication::inputMethod()) {
    im->update(Qt::ImCursorRectangle | Qt::ImSurroundingText | Qt::ImCursorPosition | Qt::ImAnchorPosition);
  }
}

void TextInputItem::finishCursorMove() {
  resetCaretBlink();
  syncVisuals();
  updatePrimarySelection();
  updateInputMethod();
  emit cursorPositionChanged();
}

void TextInputItem::replaceSelection(const QString& replacement, EditKind kind) {
  const int s = selStart();
  const int e = selEnd();
  m_text.replace(s, e - s, replacement);
  m_cursor = s + static_cast<int>(replacement.size());
  m_anchor = m_cursor;
  pushUndoState(kind);
  resetCaretBlink();
  syncVisuals();
  updateInputMethod();
  emit textChanged();
  emit cursorPositionChanged();
}

void TextInputItem::resetCaretBlink() {
  m_caretOn = true;
  if (hasActiveFocus()) {
    if (m_caretRect) m_caretRect->setVisible(true);
    if (m_blinkTimer) m_blinkTimer->start();
  }
}

void TextInputItem::syncVisuals() {
  const QString disp = displayString();
  if (m_textView) {
    m_textView->setText(disp);
    m_textView->setFont(m_font);
    m_textView->setColor(m_color);
    if (hasSelection() && m_preedit.isEmpty()) {
      m_textView->setHighlightRange(selStart(), selEnd(), m_selTextColor);
    } else {
      m_textView->clearHighlightRange();
    }
  }

  const qreal viewW = width();
  const qreal viewH = height() > 0.0 ? height() : std::ceil(QFontMetricsF(m_font).height());
  const qreal cursorX = xForPos(m_cursor + static_cast<int>(m_preedit.size()));
  const qreal totalW = m_textView ? m_textView->implicitWidth() : 0.0;

  if (m_autoScroll && viewW > 4.0) {
    const qreal margin = 2.0;
    if (cursorX - m_scrollX > viewW - margin) {
      m_scrollX = cursorX - (viewW - margin);
    } else if (cursorX - m_scrollX < 0.0) {
      m_scrollX = std::max<qreal>(0.0, cursorX);
    }
    const qreal maxScroll = std::max<qreal>(0.0, totalW + 2.0 - viewW);
    m_scrollX = std::clamp<qreal>(m_scrollX, 0.0, maxScroll);
  } else {
    m_scrollX = 0.0;
  }

  if (m_textView) {
    m_textView->setPosition(QPointF(-m_scrollX, 0.0));
    m_textView->setSize(QSizeF(std::max(viewW, totalW + 4.0), viewH));
  }

  const QFontMetricsF fm(m_font);
  const qreal textH = std::min(viewH, std::ceil(fm.height()) + 2.0);
  qreal barY = 0.0;
  if (m_vAlign == Qt::AlignVCenter) barY = (viewH - textH) * 0.5;
  else if (m_vAlign == Qt::AlignBottom) barY = viewH - textH;

  if (m_selRect) {
    if (hasSelection() && m_preedit.isEmpty()) {
      const qreal xA = xForPos(selStart()) - m_scrollX;
      const qreal xB = xForPos(selEnd()) - m_scrollX;
      const qreal sx0 = std::min(xA, xB);
      const qreal sx1 = std::max(xA, xB);
      m_selRect->setPosition(QPointF(sx0, barY));
      m_selRect->setSize(QSizeF(std::max<qreal>(1.0, sx1 - sx0), textH));
      m_selRect->setColor(m_selColor);
      m_selRect->setVisible(true);
    } else {
      m_selRect->setVisible(false);
    }
  }

  if (m_preeditLine) {
    if (!m_preedit.isEmpty()) {
      const qreal px0 = xForPos(m_cursor) - m_scrollX;
      const qreal px1 = xForPos(m_cursor + static_cast<int>(m_preedit.size())) - m_scrollX;
      m_preeditLine->setPosition(QPointF(std::min(px0, px1), barY + textH - 1.5));
      m_preeditLine->setSize(QSizeF(std::max<qreal>(1.0, std::abs(px1 - px0)), 1.0));
      m_preeditLine->setColor(m_color);
      m_preeditLine->setVisible(true);
    } else {
      m_preeditLine->setVisible(false);
    }
  }

  if (m_caretRect) {
    const qreal cx = std::round(cursorX - m_scrollX);
    m_caretRect->setPosition(QPointF(std::clamp<qreal>(cx, 0.0, std::max<qreal>(0.0, viewW - 1.5)), barY));
    m_caretRect->setSize(QSizeF(1.5, textH));
    m_caretRect->setColor(m_color);
    m_caretRect->setVisible(hasActiveFocus() && m_caretOn);
  }
}

QVariant TextInputItem::inputMethodQuery(Qt::InputMethodQuery query) const {
  switch (query) {
  case Qt::ImEnabled:
    return true;
  case Qt::ImHints:
    return m_echoMode == Password ? QVariant(static_cast<int>(Qt::ImhSensitiveData | Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText))
                                  : QVariant(static_cast<int>(Qt::ImhNone));
  case Qt::ImCursorRectangle: {
    const qreal cx = xForPos(m_cursor + static_cast<int>(m_preedit.size())) - m_scrollX;
    return QRectF(cx, 0.0, 2.0, std::max<qreal>(16.0, height()));
  }
  case Qt::ImFont:
    return m_font;
  case Qt::ImCursorPosition:
    return m_cursor;
  case Qt::ImAnchorPosition:
    return m_anchor;
  case Qt::ImSurroundingText:
    return m_echoMode == Password ? QString() : m_text;
  case Qt::ImCurrentSelection:
    return (m_echoMode == Password || !hasSelection()) ? QString() : m_text.mid(selStart(), selEnd() - selStart());
  default:
    return QQuickItem::inputMethodQuery(query);
  }
}

void TextInputItem::keyPressEvent(QKeyEvent* ev) {
  if (!ev) return;
  const Qt::KeyboardModifiers mods = ev->modifiers();
  const bool ctrl = (mods & Qt::ControlModifier) != 0;
  const bool shift = (mods & Qt::ShiftModifier) != 0;

  if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) {
    emit accepted();
    ev->accept();
    return;
  }

  if (ctrl && ev->key() == Qt::Key_A) {
    selectAll();
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_Z) {
    if (shift) redo();
    else undo();
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_Y) {
    redo();
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_C) {
    copySelection();
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_X) {
    cutSelection();
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_V) {
    pasteFromClipboard(false);
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_W) {
    if (hasSelection()) {
      replaceSelection(QString(), EditKind::Replace);
    } else if (m_cursor > 0) {
      m_anchor = wordLeft(m_cursor);
      replaceSelection(QString(), EditKind::Replace);
    }
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_U) {
    if (m_cursor > 0) {
      m_anchor = 0;
      replaceSelection(QString(), EditKind::Replace);
    }
    ev->accept();
    return;
  }
  if (ctrl && ev->key() == Qt::Key_K) {
    if (m_cursor < static_cast<int>(m_text.size())) {
      m_anchor = static_cast<int>(m_text.size());
      replaceSelection(QString(), EditKind::Replace);
    }
    ev->accept();
    return;
  }

  switch (ev->key()) {
  case Qt::Key_Left: {
    const int next = (!shift && hasSelection())
                         ? selStart()
                         : (ctrl ? wordLeft(m_cursor) : prevCharPos(m_cursor));
    m_cursor = next;
    if (!shift) m_anchor = m_cursor;
    finishCursorMove();
    ev->accept();
    return;
  }
  case Qt::Key_Right: {
    const int next = (!shift && hasSelection())
                         ? selEnd()
                         : (ctrl ? wordRight(m_cursor) : nextCharPos(m_cursor));
    m_cursor = next;
    if (!shift) m_anchor = m_cursor;
    finishCursorMove();
    ev->accept();
    return;
  }
  case Qt::Key_Home: {
    m_cursor = 0;
    if (!shift) m_anchor = 0;
    finishCursorMove();
    ev->accept();
    return;
  }
  case Qt::Key_End: {
    m_cursor = static_cast<int>(m_text.size());
    if (!shift) m_anchor = m_cursor;
    finishCursorMove();
    ev->accept();
    return;
  }
  case Qt::Key_Backspace: {
    if (hasSelection()) {
      replaceSelection(QString(), EditKind::Replace);
    } else if (m_cursor > 0) {
      m_anchor = ctrl ? wordLeft(m_cursor) : prevCharPos(m_cursor);
      replaceSelection(QString(), ctrl ? EditKind::Replace : EditKind::Delete);
    }
    ev->accept();
    return;
  }
  case Qt::Key_Delete: {
    if (hasSelection()) {
      replaceSelection(QString(), EditKind::Replace);
    } else if (m_cursor < static_cast<int>(m_text.size())) {
      m_anchor = ctrl ? wordRight(m_cursor) : nextCharPos(m_cursor);
      replaceSelection(QString(), ctrl ? EditKind::Replace : EditKind::Delete);
    }
    ev->accept();
    return;
  }
  default:
    break;
  }

  // Printable character insertion (UTF-32 aware: preserves emoji surrogates, ZWJ, variation selectors)
  const QString txt = ev->text();
  if (!ctrl && !(mods & Qt::AltModifier) && !(mods & Qt::MetaModifier) && !txt.isEmpty()) {
    QString clean;
    clean.reserve(txt.size());
    for (char32_t cp : txt.toUcs4()) {
      if (cp >= 0x20 && cp != 0x7F && QChar::category(cp) != QChar::Other_Control) {
        clean.append(QString::fromUcs4(&cp, 1));
      }
    }
    if (!clean.isEmpty()) {
      replaceSelection(clean, EditKind::Insert);
      ev->accept();
      return;
    }
  }
  ev->ignore();
}

void TextInputItem::inputMethodEvent(QInputMethodEvent* ev) {
  if (!ev) return;
  const QString commit = ev->commitString();
  m_preedit = ev->preeditString();
  if (!commit.isEmpty() || ev->replacementLength() > 0) {
    if (ev->replacementLength() > 0) {
      const int s = std::clamp(m_cursor + ev->replacementStart(), 0, static_cast<int>(m_text.size()));
      const int e = std::clamp(s + ev->replacementLength(), 0, static_cast<int>(m_text.size()));
      m_anchor = s;
      m_cursor = e;
    }
    replaceSelection(commit, EditKind::Insert);
  } else {
    syncVisuals();
    updateInputMethod();
  }
  ev->accept();
}

void TextInputItem::mousePressEvent(QMouseEvent* ev) {
  if (!ev) return;
  if (m_focusOnPress) forceActiveFocus();

  if (ev->button() == Qt::MiddleButton) {
    const int pos = posForX(ev->position().x());
    m_cursor = pos;
    m_anchor = pos;
    pasteFromClipboard(true);
    ev->accept();
    return;
  }

  if (ev->button() == Qt::RightButton) {
    if (auto* win = qobject_cast<Window*>(window())) {
      QPointer<TextInputItem> self(this);
      const bool canCutCopy = hasSelection() && m_echoMode != Password;
      const bool canPaste = QGuiApplication::clipboard() && !QGuiApplication::clipboard()->text().isEmpty();
      std::vector<MenuItem> items;
      items.push_back(MenuItem{.label = QStringLiteral("Cut"), .shortcut = QStringLiteral("Ctrl+X"),
                               .icon = IconId::None, .enabled = canCutCopy,
                               .onTriggered = [self]() { if (self) self->cutSelection(); }});
      items.push_back(MenuItem{.label = QStringLiteral("Copy"), .shortcut = QStringLiteral("Ctrl+C"),
                               .icon = IconId::Copy, .enabled = canCutCopy,
                               .onTriggered = [self]() { if (self) self->copySelection(); }});
      items.push_back(MenuItem{.label = QStringLiteral("Paste"), .shortcut = QStringLiteral("Ctrl+V"),
                               .icon = IconId::None, .enabled = canPaste,
                               .onTriggered = [self]() { if (self) self->pasteFromClipboard(false); }});
      items.push_back(MenuItem::makeSeparator());
      items.push_back(MenuItem{.label = QStringLiteral("Select All"), .shortcut = QStringLiteral("Ctrl+A"),
                               .icon = IconId::None, .enabled = !m_text.isEmpty(),
                               .onTriggered = [self]() { if (self) self->selectAll(); }});
      showContextMenu(win, mapToScene(ev->position()), items, 170.0);
    }
    ev->accept();
    return;
  }

  const int dblInterval = QGuiApplication::styleHints()
                              ? QGuiApplication::styleHints()->mouseDoubleClickInterval()
                              : 400;
  if (m_clickTimer.isValid() && m_clickTimer.elapsed() <= dblInterval &&
      QLineF(m_lastClickPos, ev->position()).length() <= 6.0) {
    ++m_clickCount;
  } else {
    m_clickCount = 1;
  }
  m_clickTimer.restart();
  m_lastClickPos = ev->position();

  if (m_clickCount >= 3) {
    m_clickCount = 0;
    selectAll();
    ev->accept();
    return;
  }

  const int pos = posForX(ev->position().x());
  m_cursor = pos;
  if (!(ev->modifiers() & Qt::ShiftModifier)) {
    m_anchor = pos;
  }
  finishCursorMove();
  ev->accept();
}

void TextInputItem::mouseMoveEvent(QMouseEvent* ev) {
  if (!ev || !m_selectByMouse || !(ev->buttons() & Qt::LeftButton)) return;
  const int pos = posForX(ev->position().x());
  if (pos != m_cursor) {
    m_cursor = pos;
    syncVisuals();
    updatePrimarySelection();
    updateInputMethod();
    emit cursorPositionChanged();
  }
  ev->accept();
}

void TextInputItem::mouseDoubleClickEvent(QMouseEvent* ev) {
  if (!ev || ev->button() != Qt::LeftButton) return;
  m_clickCount = 2;
  m_clickTimer.restart();
  m_lastClickPos = ev->position();
  const int pos = posForX(ev->position().x());
  const int len = static_cast<int>(m_text.size());
  if (len <= 0) {
    ev->accept();
    return;
  }
  QTextLayout tl(m_text, m_font);
  int s = pos;
  int e = pos;
  if (pos < len && !m_text[pos].isSpace()) {
    s = (pos > 0 && !m_text[pos - 1].isSpace())
            ? tl.previousCursorPosition(pos, QTextLayout::SkipWords)
            : pos;
    e = tl.nextCursorPosition(pos, QTextLayout::SkipWords);
    while (e > s && m_text[e - 1].isSpace()) --e;
  } else {
    while (s > 0 && m_text[s - 1].isSpace()) --s;
    while (e < len && m_text[e].isSpace()) ++e;
  }
  select(s, e);
  ev->accept();
}

void TextInputItem::focusInEvent(QFocusEvent* ev) {
  QQuickItem::focusInEvent(ev);
  resetCaretBlink();
  syncVisuals();
  updateInputMethod();
}

void TextInputItem::focusOutEvent(QFocusEvent* ev) {
  QQuickItem::focusOutEvent(ev);
  if (m_blinkTimer) m_blinkTimer->stop();
  m_caretOn = false;
  if (m_caretRect) m_caretRect->setVisible(false);
}

void TextInputItem::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (newGeo.size() != oldGeo.size()) syncVisuals();
}

} // namespace lerp::kit::detail
