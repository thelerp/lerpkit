// LerpKit Scrolling Primitives: SmoothFlickable, OverlayScrollbar & VirtualList.
#include "lerp/kit/LerpKit.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include <QCursor>
#include <QHoverEvent>
#include <QInputDevice>
#include <QMouseEvent>
#include <QWheelEvent>

#include <QtQuick/private/qquickevents_p_p.h>

#include <algorithm>
#include <cmath>

namespace lerp::kit::detail {

// SmoothFlickable
SmoothFlickable::SmoothFlickable(QQuickItem* parent) : QQuickFlickable(parent) {
  setClip(true);
  setFlickableDirection(QQuickFlickable::VerticalFlick);
  setBoundsBehavior(QQuickFlickable::StopAtBounds);
  setPixelAligned(true);
}

void SmoothFlickable::cancelWheelAnim() {
  stopTaggedAnim(this, "flick_wheel");
  m_animActive = false;
  m_targetY = contentY();
}

void SmoothFlickable::wheelEvent(QWheelEvent* ev) {
  if (!ev) return;
  if (ev->modifiers() & Qt::ControlModifier) {
    ev->ignore();
    return;
  }
  const qreal maxY = std::max<qreal>(0.0, contentHeight() - height());
  if (maxY <= 0.5) {
    ev->ignore();
    return;
  }

  // Only treat as precision touchpad when the device is actually a TouchPad or reports a scroll phase.
  // On Qt6 Wayland, regular mouse wheels populate pixelDelta (~15px/notch) with NoScrollPhase;
  // using angleDelta with rapid-spin acceleration gives responsive wheel scrolling.
  const bool isTouchpad =
      (ev->deviceType() == QInputDevice::DeviceType::TouchPad) ||
      (ev->phase() != Qt::NoScrollPhase);
  if (isTouchpad && !ev->pixelDelta().isNull() && ev->pixelDelta().y() != 0) {
    cancelWheelAnim();
    const qreal nextY = std::clamp<qreal>(
        contentY() - static_cast<qreal>(ev->pixelDelta().y()) * 2.6, 0.0, maxY);
    m_targetY = nextY;
    setContentY(nextY);
    ev->accept();
    return;
  }

  qreal dy = static_cast<qreal>(ev->angleDelta().y());
  if (dy == 0.0 && !ev->pixelDelta().isNull()) {
    dy = static_cast<qreal>(ev->pixelDelta().y()) * 8.0;
  }
  if (dy == 0.0) {
    ev->ignore();
    return;
  }

  // Progressive wheel spin acceleration (macOS/Chromium feel): fast consecutive flicks
  // ramp smoothly from 360dp/notch up to 2.2x so large folders zip by effortlessly.
  const int dir = (dy > 0.0) ? 1 : -1;
  if (m_wheelTimer.isValid() && m_wheelTimer.elapsed() < 155 && dir == m_lastWheelDir) {
    m_wheelStreak = std::min(m_wheelStreak + 1, 6);
  } else {
    m_wheelStreak = 0;
  }
  m_lastWheelDir = dir;
  m_wheelTimer.restart();

  const qreal accel = 1.0 + static_cast<qreal>(m_wheelStreak) * 0.22;
  const qreal step = -(dy / 120.0) * 360.0 * accel;
  const qreal baseY = m_animActive ? m_targetY : contentY();
  const qreal nextTarget = std::clamp<qreal>(baseY + step, 0.0, maxY);
  if (std::abs(nextTarget - contentY()) < 0.5) {
    ev->accept();
    return;
  }
  m_targetY = nextTarget;
  m_animActive = true;
  QPointer<SmoothFlickable> self(this);
  animateScalar(
      this, "flick_wheel", contentY(), nextTarget, 78, QEasingCurve::OutCubic,
      [self](qreal y) {
        if (self) self->setContentY(y);
      },
      [self]() {
        if (self) self->m_animActive = false;
      });
  ev->accept();
}

// OverlayScrollbar
OverlayScrollbar::OverlayScrollbar(QQuickItem* parent) : QQuickItem(parent) {
  setZ(25);
  setVisible(false);
  setAcceptedMouseButtons(Qt::LeftButton);
  setAcceptHoverEvents(true);
  setCursor(Qt::PointingHandCursor);

  m_pill = new QQuickRectangle(this);
  m_pill->setAntialiasing(true);
  m_pill->setRadius(Tokens::Scrollbar::Radius);
  m_pill->setWidth(Tokens::Scrollbar::Width);
  m_pill->setOpacity(0.0);

  m_hideTimer = new QTimer(this);
  m_hideTimer->setSingleShot(true);
  m_hideTimer->setInterval(850);
  connect(m_hideTimer, &QTimer::timeout, this, [this]() {
    if (!m_hovered && !m_dragging) fadePillTo(0.0, 280);
  });
}

void OverlayScrollbar::syncFrom(QQuickItem* flickItem, qreal viewW, qreal viewH) {
  m_flick = flickItem;
  auto* f = asFlick(flickItem);
  const qreal ch = f ? f->contentHeight() : 0.0;
  if (!f || ch <= viewH + 1.0 || viewH < 20.0) {
    setVisible(false);
    m_dragging = false;
    m_hasLastY = false;
    if (m_hideTimer) m_hideTimer->stop();
    return;
  }
  setVisible(true);
  constexpr qreal kHitTrackW = 14.0;
  setPosition(QPointF(std::max<qreal>(0.0, viewW - kHitTrackW), 0.0));
  setSize(QSizeF(kHitTrackW, viewH));

  const qreal padV = Tokens::Scrollbar::Margin;
  const qreal availH = std::max<qreal>(1.0, viewH - padV * 2.0);
  m_thumbH = std::min<qreal>(availH, std::max<qreal>(Tokens::Scrollbar::MinThumb, availH * (viewH / ch)));
  const qreal maxScroll = std::max<qreal>(1.0, ch - viewH);
  const qreal cy = f->contentY();
  const qreal frac = std::clamp<qreal>(cy / maxScroll, 0.0, 1.0);
  m_thumbY = padV + frac * (availH - m_thumbH);
  syncPillVisuals();

  // Only reveal when the user actually scrolls (not on initial layout).
  if (m_hasLastY && std::abs(cy - m_lastContentY) > 0.5) {
    revealTemporarily();
  }
  m_lastContentY = cy;
  m_hasLastY = true;
}

void OverlayScrollbar::hoverEnterEvent(QHoverEvent*) {
  m_hovered = true;
  if (m_hideTimer) m_hideTimer->stop();
  fadePillTo(1.0, 90);
  syncPillVisuals();
}

void OverlayScrollbar::hoverLeaveEvent(QHoverEvent*) {
  m_hovered = false;
  syncPillVisuals();
  if (!m_dragging && m_hideTimer) m_hideTimer->start();
}

void OverlayScrollbar::mousePressEvent(QMouseEvent* ev) {
  if (!ev || ev->button() != Qt::LeftButton || !m_flick) return;
  ev->accept();
  if (auto* sf = dynamic_cast<SmoothFlickable*>(m_flick.data())) sf->cancelWheelAnim();
  m_dragging = true;
  if (m_hideTimer) m_hideTimer->stop();
  fadePillTo(1.0, 60);
  const qreal y = ev->position().y();
  if (y >= m_thumbY && y <= m_thumbY + m_thumbH) {
    m_dragOffset = y - m_thumbY;
  } else {
    m_dragOffset = m_thumbH * 0.5;
    scrollToThumbTop(y - m_dragOffset);
  }
  syncPillVisuals();
}

void OverlayScrollbar::mouseMoveEvent(QMouseEvent* ev) {
  if (!ev || !m_dragging || !m_flick) return;
  ev->accept();
  scrollToThumbTop(ev->position().y() - m_dragOffset);
}

void OverlayScrollbar::mouseReleaseEvent(QMouseEvent* ev) {
  if (ev) ev->accept();
  m_dragging = false;
  syncPillVisuals();
  if (!m_hovered && m_hideTimer) m_hideTimer->start();
}

void OverlayScrollbar::wheelEvent(QWheelEvent* ev) {
  if (auto* sf = dynamic_cast<SmoothFlickable*>(m_flick.data())) {
    sf->wheelEvent(ev);
  } else if (ev) {
    ev->ignore();
  }
}

void OverlayScrollbar::revealTemporarily() {
  fadePillTo(1.0, 90);
  if (!m_hovered && !m_dragging && m_hideTimer) m_hideTimer->start();
}

void OverlayScrollbar::fadePillTo(qreal targetOpacity, int durationMs) {
  if (!m_pill) return;
  if (std::abs(m_targetOpacity - targetOpacity) < 1e-4) return;
  m_targetOpacity = targetOpacity;
  if (!window() || !isVisible()) {
    stopTaggedAnim(this, "sb_fade");
    m_pill->setOpacity(targetOpacity);
    return;
  }
  QPointer<QQuickRectangle> pill(m_pill);
  animateScalar(this, "sb_fade", m_pill->opacity(), targetOpacity, durationMs,
                QEasingCurve::OutCubic, [pill](qreal op) {
                  if (pill) pill->setOpacity(op);
                });
}

void OverlayScrollbar::scrollToThumbTop(qreal thumbTop) {
  auto* f = asFlick(m_flick);
  if (!f) return;
  const qreal viewH = height();
  const qreal ch = f->contentHeight();
  const qreal maxScroll = std::max<qreal>(0.0, ch - viewH);
  if (maxScroll <= 0.0) return;
  const qreal padV = Tokens::Scrollbar::Margin;
  const qreal travel = std::max<qreal>(1.0, (viewH - padV * 2.0) - m_thumbH);
  const qreal frac = std::clamp<qreal>((thumbTop - padV) / travel, 0.0, 1.0);
  f->setContentY(frac * maxScroll);
}

void OverlayScrollbar::syncPillVisuals() {
  if (!m_pill) return;
  const bool active = m_hovered || m_dragging;
  const qreal pw = active ? 7.0 : Tokens::Scrollbar::Width;
  const qreal px = std::max<qreal>(0.0, width() - pw - Tokens::Scrollbar::Margin);
  m_pill->setPosition(QPointF(px, m_thumbY));
  m_pill->setSize(QSizeF(pw, m_thumbH));
  m_pill->setRadius(pw * 0.5);
  m_pill->setColor(resolveColor(active ? ColorRole::TextMuted : ColorRole::ScrollThumb));
}

QQuickItem* createOverlayScrollbar(QQuickItem* parent) {
  return new OverlayScrollbar(parent);
}

void syncOverlayScrollbar(QQuickItem* flickItem, QQuickItem* thumbItem, qreal viewW, qreal viewH) {
  if (auto* sb = dynamic_cast<OverlayScrollbar*>(thumbItem)) {
    sb->syncFrom(flickItem, viewW, viewH);
  }
}

} // namespace lerp::kit::detail

namespace lerp::kit {

using detail::asFlick;
using detail::asMouse;

// VirtualList (O(1) Recycled C++23 Row Pool on QQuickFlickable)
VirtualList::VirtualList(QQuickItem* parent)
    : QQuickItem(parent) {
  auto* f = new detail::SmoothFlickable(this);
  m_flick = f;

  m_scrollThumb = detail::createOverlayScrollbar(this);

  connect(f, &QQuickFlickable::contentYChanged, this, [this]() {
    syncViewport(false);
    syncScrollbar();
  });
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    syncScrollbar();
    syncViewport(true);
  });
}

VirtualList::~VirtualList() { clearRows(true); }

void VirtualList::clearRows(bool synchronous) {
  auto destroyRow = [synchronous](std::unique_ptr<VirtualRow>& row) {
    if (!row) return;
    if (QQuickItem* item = row->rootItem()) {
      if (auto* fl = qobject_cast<FlexItem*>(item)) {
        fl->setOnClick({});
        fl->setOnClickEx({});
        fl->setOnDoubleClick({});
        fl->setOnContextMenu({});
        fl->setOnDragStart({});
        fl->setOnDragFinished({});
        fl->setOnDrop({}, {});
      }
      item->setVisible(false);
      item->setParentItem(nullptr);
      if (synchronous) delete item;
      else item->deleteLater();
    }
    row.reset();
  };
  for (auto& [idx, row] : m_active) destroyRow(row);
  m_active.clear();
  for (auto& row : m_freePool) destroyRow(row);
  m_freePool.clear();
}

void VirtualList::setRowHeight(qreal px) {
  m_rowHeight = std::max<qreal>(12.0, px);
  setCount(m_count);
}

void VirtualList::setSpacing(qreal px) {
  m_spacing = std::max<qreal>(0.0, px);
  setCount(m_count);
}

void VirtualList::setOverscan(int rows) {
  m_overscan = std::clamp(rows, 1, 10);
  syncViewport(false);
}

void VirtualList::setRowFactory(std::function<std::unique_ptr<VirtualRow>(QQuickItem*)> factory) {
  m_factory = std::move(factory);
  clearRows();
  syncViewport(true);
}

void VirtualList::setCount(int count) {
  m_count = std::max(0, count);
  auto* f = asFlick(m_flick);
  const qreal stride = m_rowHeight + m_spacing;
  const qreal totalH = m_count > 0 ? (m_count * stride - m_spacing) : 0.0;
  f->setContentHeight(totalH);
  if (m_bgMouse) m_bgMouse->setSize(QSizeF(width(), std::max(height(), totalH)));
  const qreal maxScroll = std::max<qreal>(0.0, totalH - height());
  if (f->contentY() > maxScroll) f->setContentY(maxScroll);
  syncViewport(true);
  syncScrollbar();
}

void VirtualList::refreshVisible() { syncViewport(true); }

void VirtualList::scrollToIndex(int index) {
  if (m_count <= 0) return;
  index = std::clamp(index, 0, m_count - 1);
  const qreal stride = m_rowHeight + m_spacing;
  const qreal itemTop = index * stride;
  const qreal itemBot = itemTop + m_rowHeight;
  auto* f = asFlick(m_flick);
  const qreal vh = height();
  const qreal curY = f->contentY();
  const qreal maxScroll = std::max<qreal>(0.0, f->contentHeight() - vh);
  if (vh <= 0.0) {
    f->setContentY(std::clamp(itemTop, 0.0, maxScroll));
    return;
  }
  if (itemTop < curY) {
    f->setContentY(std::clamp(itemTop, 0.0, maxScroll));
  } else if (itemBot > curY + vh) {
    f->setContentY(std::clamp(itemBot - vh, 0.0, maxScroll));
  }
}

int VirtualList::visibleRows() const noexcept {
  const qreal stride = std::max<qreal>(1.0, m_rowHeight + m_spacing);
  return std::max(1, static_cast<int>(std::floor(height() / stride)));
}

void VirtualList::ensureBgMouseArea() {
  if (m_bgMouse) return;
  auto* f = asFlick(m_flick);
  auto* ma = new QQuickMouseArea(f->contentItem());
  ma->setZ(-1);
  ma->setAcceptedButtons(Qt::LeftButton | Qt::RightButton);
  ma->setSize(QSizeF(width(), std::max(height(), f->contentHeight())));
  connect(ma, &QQuickMouseArea::clicked, this, [this](QQuickMouseEvent* ev) {
    if (!ev) return;
    if (ev->button() == Qt::RightButton) {
      if (m_onBgContextMenu) m_onBgContextMenu(m_bgMouse->mapToScene(QPointF(ev->x(), ev->y())));
    } else if (ev->button() == Qt::LeftButton) {
      if (m_onBgClick) m_onBgClick();
    }
  });
  m_bgMouse = ma;
}

void VirtualList::setOnBackgroundClick(std::function<void()> cb) {
  m_onBgClick = std::move(cb);
  if (m_onBgClick) ensureBgMouseArea();
}

void VirtualList::setOnBackgroundContextMenu(std::function<void(QPointF)> cb) {
  m_onBgContextMenu = std::move(cb);
  if (m_onBgContextMenu) ensureBgMouseArea();
}

void VirtualList::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  auto* f = asFlick(m_flick);
  f->setWidth(newGeo.width());
  f->setHeight(newGeo.height());
  f->setContentWidth(newGeo.width());
  if (m_bgMouse) m_bgMouse->setSize(QSizeF(newGeo.width(), std::max(newGeo.height(), f->contentHeight())));
  syncViewport(false);
  syncScrollbar();
}

void VirtualList::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemVisibleHasChanged && value.boolValue) {
    syncViewport(true);
    syncScrollbar();
  }
}

void VirtualList::syncScrollbar() {
  detail::syncOverlayScrollbar(m_flick, m_scrollThumb, width(), height());
}

void VirtualList::syncViewport(bool forceRebind) {
  if (!m_factory || !isVisible() || width() <= 0.0 || height() <= 0.0) return;
  auto* f = asFlick(m_flick);
  const qreal stride = m_rowHeight + m_spacing;
  const bool hasScrollbar = (f->contentHeight() > height() + 1.0);
  const qreal rowW = std::max<qreal>(0.0, width() - (hasScrollbar ? 10.0 : 0.0));

  if (m_count <= 0) {
    for (auto& [idx, row] : m_active) {
      row->boundIndex = -1;
      if (auto* fl = qobject_cast<FlexItem*>(row->rootItem())) fl->resetHover();
      row->rootItem()->setVisible(false);
      m_freePool.push_back(std::move(row));
    }
    m_active.clear();
    return;
  }

  const qreal y = f->contentY();
  const int first = std::clamp(static_cast<int>(std::floor(y / stride)) - m_overscan, 0, m_count - 1);
  const int last = std::clamp(static_cast<int>(std::ceil((y + height()) / stride)) + m_overscan, 0, m_count - 1);

  // Pass 1: recycle rows outside [first, last] FIRST so pool stays strictly bounded!
  for (auto it = m_active.begin(); it != m_active.end();) {
    if (it->first < first || it->first > last) {
      it->second->boundIndex = -1;
      if (auto* fl = qobject_cast<FlexItem*>(it->second->rootItem())) fl->resetHover();
      it->second->rootItem()->setVisible(false);
      m_freePool.push_back(std::move(it->second));
      it = m_active.erase(it);
    } else {
      ++it;
    }
  }

  // Pass 2: materialize or rebind rows in [first, last].
  for (int idx = first; idx <= last; ++idx) {
    auto it = m_active.find(idx);
    if (it != m_active.end()) {
      QQuickItem* rItem = it->second->rootItem();
      const qreal targetY = idx * stride;
      if (!qFuzzyCompare(rItem->y(), targetY)) rItem->setY(targetY);
      if (!qFuzzyCompare(rItem->width(), rowW) || !qFuzzyCompare(rItem->height(), m_rowHeight)) {
        rItem->setSize(QSizeF(rowW, m_rowHeight));
        if (auto* fl = qobject_cast<FlexItem*>(rItem)) fl->relayout(false);
      }
      if (forceRebind) {
        it->second->bind(idx);
        if (auto* fl = qobject_cast<FlexItem*>(rItem)) fl->relayout(false);
      }
      continue;
    }

    std::unique_ptr<VirtualRow> row;
    if (!m_freePool.empty()) {
      row = std::move(m_freePool.back());
      m_freePool.pop_back();
    } else {
      row = m_factory(f->contentItem());
    }
    QQuickItem* rItem = row->rootItem();
    rItem->setPosition(QPointF(0.0, idx * stride));
    rItem->setSize(QSizeF(rowW, m_rowHeight));
    row->bind(idx);
    rItem->setVisible(true);
    if (auto* fl = qobject_cast<FlexItem*>(rItem)) fl->relayout(false);
    m_active.emplace(idx, std::move(row));
  }
}


} // namespace lerp::kit
