#pragma once

#include "lerp/kit/LerpKit.hpp"
#include "ContinuousRect.hpp"
#include "MotionAndShadow.hpp"
#include "PublicPrimitives.hpp"
#include "TextAtlas.hpp"

#include <QPointer>
#include <QQuickWindow>
#include <QTimer>
#include <QVariant>

#include <algorithm>
#include <cmath>

class QHoverEvent;
class QMouseEvent;
class QWheelEvent;

namespace lerp::kit::detail {

inline ContinuousRect* asCRect(QQuickItem* p) noexcept { return static_cast<ContinuousRect*>(p); }
inline ContinuousRect* asRect(QQuickItem* p) noexcept { return static_cast<ContinuousRect*>(p); }
inline TextItem* asText(QQuickItem* p) noexcept { return static_cast<TextItem*>(p); }
inline PointerArea* asMouse(QQuickItem* p) noexcept { return static_cast<PointerArea*>(p); }
inline TextInputItem* asTextInput(QQuickItem* p) noexcept { return static_cast<TextInputItem*>(p); }
inline SmoothScrollArea* asFlick(QQuickItem* p) noexcept { return static_cast<SmoothScrollArea*>(p); }

// Explicit visibility tracking for hidden parents.
inline void setExplicitVisibleHint(QQuickItem* item, bool visible) {
  if (item) item->setProperty(kExplicitVisibleProp, visible);
}

[[nodiscard]] inline bool isChildExplicitlyVisible(const QQuickItem* parent, const QQuickItem* child) noexcept {
  if (!child) return false;
  if (parent && parent->isVisible()) return child->isVisible();
  const QVariant hint = child->property(kExplicitVisibleProp);
  if (hint.isValid()) return hint.toBool();
  return child->isVisible();
}

[[nodiscard]] inline qreal itemDpr(const QQuickItem* item) noexcept {
  if (item && item->window()) {
    const qreal dpr = item->window()->effectiveDevicePixelRatio();
    if (dpr > 0.0) return dpr;
  }
  return 1.0;
}

[[nodiscard]] inline qreal snapToDprScale(qreal value, qreal dpr) noexcept {
  const qreal scale = dpr > 0.0 ? dpr : 1.0;
  return std::round(value * scale) / scale;
}

[[nodiscard]] inline qreal snapToDpr(const QQuickItem* item, qreal value) noexcept {
  return snapToDprScale(value, itemDpr(item));
}

inline void disconnectLayoutConns(QMetaObject::Connection& a,
                                  QMetaObject::Connection& b,
                                  QMetaObject::Connection& c) {
  QObject::disconnect(a);
  QObject::disconnect(b);
  QObject::disconnect(c);
}

template <typename EntryT>
void disconnectAllLayoutEntries(std::vector<EntryT>& entries) {
  for (EntryT& e : entries) {
    disconnectLayoutConns(e.visConn, e.iwConn, e.ihConn);
  }
  entries.clear();
}

template <typename EntryT>
bool removeLayoutEntry(LayoutContainerBase* self, std::vector<EntryT>& entries, QQuickItem* child) {
  if (!child) return false;
  for (auto it = entries.begin(); it != entries.end(); ++it) {
    if (it->item == child) {
      disconnectLayoutConns(it->visConn, it->iwConn, it->ihConn);
      entries.erase(it);
      child->setParentItem(nullptr);
      if (child->parent() == self) child->setParent(nullptr);
      self->markLayoutDirty();
      return true;
    }
  }
  return false;
}

template <typename EntryT>
void clearLayoutEntries(LayoutContainerBase* self, std::vector<EntryT>& entries) {
  auto copy = std::move(entries);
  entries.clear();
  for (EntryT& e : copy) {
    disconnectLayoutConns(e.visConn, e.iwConn, e.ihConn);
    if (e.item) {
      e.item->setVisible(false);
      e.item->setParentItem(nullptr);
      e.item->deleteLater();
    }
  }
  self->markLayoutDirty();
}

template <typename EntryT>
void handleLayoutChildRemoved(LayoutContainerBase* self, std::vector<EntryT>& entries, QQuickItem* child) {
  if (!child) return;
  for (auto it = entries.begin(); it != entries.end(); ++it) {
    if (it->item == child) {
      disconnectLayoutConns(it->visConn, it->iwConn, it->ihConn);
      entries.erase(it);
      self->markLayoutDirty();
      break;
    }
  }
}

template <typename EntryT, typename DirtyFn>
void attachLayoutEntry(LayoutContainerBase* self, EntryT& entry, QQuickItem* child, DirtyFn&& markDirty) {
  if (!child->parentItem()) {
    setExplicitVisibleHint(child, child->isVisible());
  }
  child->setParent(self);
  child->setParentItem(self);
  entry.item = child;
  entry.visConn = QObject::connect(child, &QQuickItem::visibleChanged, self, markDirty);
  entry.iwConn = QObject::connect(child, &QQuickItem::implicitWidthChanged, self, markDirty);
  entry.ihConn = QObject::connect(child, &QQuickItem::implicitHeightChanged, self, markDirty);
}

struct PremulRgba {
  float r = 0.0f;
  float g = 0.0f;
  float b = 0.0f;
  float a = 0.0f;
};

[[nodiscard]] inline PremulRgba toPremul(const QColor& c) noexcept {
  const float a = std::clamp(static_cast<float>(c.alphaF()), 0.0f, 1.0f);
  return PremulRgba{
      static_cast<float>(c.redF()) * a,
      static_cast<float>(c.greenF()) * a,
      static_cast<float>(c.blueF()) * a,
      a,
  };
}

inline QColor shiftLum(const QColor& c, int factor) {
  if (c.alpha() == 0) {
    QColor ov = resolveColor(ColorRole::HoverOverlay);
    if (factor < 100) ov.setAlpha(std::min(255, ov.alpha() + 14));
    return ov;
  }
  if (c.alpha() < 255) {
    QColor out = c;
    const int delta = std::max(10, (factor - 100) * 2);
    out.setAlpha(std::min(255, c.alpha() + delta));
    return out;
  }
  return Theme::instance().isDark() ? c.lighter(factor) : c.darker(factor);
}

// Interactive macOS/GNOME overlay scrollbar: auto-hides when idle, fades in on scroll/hover,
// clickable track jump + 1:1 thumb drag + hover widen.
class OverlayScrollbar final : public QQuickItem {
public:
  explicit OverlayScrollbar(QQuickItem* parent = nullptr);

  void syncFrom(QQuickItem* flickItem, qreal viewW, qreal viewH);

protected:
  void hoverEnterEvent(QHoverEvent*) override;
  void hoverLeaveEvent(QHoverEvent*) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void wheelEvent(QWheelEvent* ev) override;

private:
  void revealTemporarily();
  void fadePillTo(qreal targetOpacity, int durationMs);
  void scrollToThumbTop(qreal thumbTop);
  void syncPillVisuals();

  QPointer<QQuickItem> m_flick;
  ContinuousRect* m_pill = nullptr;
  QTimer* m_hideTimer = nullptr;
  qreal m_thumbY = 0.0;
  qreal m_thumbH = 24.0;
  qreal m_dragOffset = 0.0;
  qreal m_lastContentY = 0.0;
  qreal m_targetOpacity = 0.0;
  bool m_hasLastY = false;
  bool m_hovered = false;
  bool m_dragging = false;
};

QQuickItem* createOverlayScrollbar(QQuickItem* parent);
void syncOverlayScrollbar(QQuickItem* flickItem, QQuickItem* thumbItem, qreal viewW, qreal viewH);

void syncWindowOverlayShadow(Window* win, QQuickItem* overlayContent);
void syncWindowPopupShadow(Window* win, QQuickItem* popupContent);

template <typename Item>
inline void applyFontFamily(Item* item, const QString& family) {
  QFont f = item->font();
  if (f.family() == family &&
      f.hintingPreference() == QFont::PreferVerticalHinting &&
      (f.styleStrategy() & QFont::NoSubpixelAntialias)) {
    return;
  }
  f.setFamily(family);
  Theme::configureUiFont(f);
  item->setFont(f);
}

} // namespace lerp::kit::detail
