#pragma once

#include "lerp/kit/LerpKit.hpp"

#include <QColor>
#include <QEasingCurve>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

#include <cmath>
#include <functional>
#include <memory>

namespace lerp::kit::detail {

enum class ShadowLevel {
  Popover, // Context menus, ComboBox dropdowns, toolbar popovers
  Dialog,  // Modal dialogs (Properties, Confirm, Input, Shortcuts)
  Toast,   // Floating bottom toast pill
};

// Pure C++23 9-slice analytical Gaussian drop shadow (1 GPU draw call, 0 FBOs, 0 QML).
class DropShadowItem final : public QQuickItem {
  Q_OBJECT
public:
  explicit DropShadowItem(ShadowLevel level, qreal radius, QQuickItem* parent = nullptr);

  void setCornerRadius(qreal radius);
  void setLevel(ShadowLevel level);
  [[nodiscard]] qreal spreadMargin() const noexcept;

  // Syncs position, size, opacity, scale, and exact pivot point to target item.
  void syncToTarget(const QQuickItem* target, QQuickItem::TransformOrigin targetOrigin);

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  ShadowLevel m_level = ShadowLevel::Popover;
  qreal m_radius = 12.0;
  bool m_texDirty = true;
};

// Stops and destroys any in-flight animation registered under (owner, tag).
void stopTaggedAnim(QObject* owner, const char* tag);

// Vsync-locked QVariantAnimation scalar tween; auto-cancels prior animation with same tag.
void animateScalar(QObject* owner, const char* tag, qreal from, qreal to, int durationMs,
                   QEasingCurve::Type easing, std::function<void(qreal)> onStep,
                   std::function<void()> onDone = {});

// Vsync-locked analytical damped harmonic spring for sheet and modal transitions.
void animateSpring(QObject* owner, const char* tag, int durationMs, qreal dampingRatio, qreal stiffness,
                   std::function<void(qreal)> onStep, std::function<void()> onDone = {});

// Smooth RGBA color transition (for Switch tracks, Buttons, etc.).
void animateColor(QObject* owner, const char* tag, const QColor& from, const QColor& to, int durationMs,
                  std::function<void(const QColor&)> onStep);

// Best-effort corner radius extraction from a LerpKit card / FlexItem.
qreal detectItemCornerRadius(const QQuickItem* item, qreal fallback);

inline bool isItemWindowActive(const QQuickItem* item) {
  if (!item) return true;
  QQuickWindow* w = item->window();
  return !w || w->isActive();
}

inline void animateItemOpacity(QQuickItem* item, const char* tag, qreal targetOpacity, int durationMs = 140) {
  if (!item) return;
  if (!item->window() || !item->isVisible() || Theme::instance().reduceMotion() || durationMs <= 0) {
    stopTaggedAnim(item, tag);
    item->setOpacity(targetOpacity);
    return;
  }
  if (std::abs(item->opacity() - targetOpacity) < 0.005) {
    item->setOpacity(targetOpacity);
    return;
  }
  QPointer<QQuickItem> safe(item);
  animateScalar(item, tag, item->opacity(), targetOpacity, durationMs, QEasingCurve::OutCubic,
                [safe](qreal op) {
                  if (safe) safe->setOpacity(op);
                });
}

inline void watchWindowActive(QQuickItem* item, std::function<void(bool active)> onChanged) {
  if (!item || !onChanged) return;
  QPointer<QQuickItem> safeItem(item);
  auto activeConn = std::make_shared<QMetaObject::Connection>();
  auto bindTo = [safeItem, activeConn, onChanged](QQuickWindow* win) {
    if (*activeConn) {
      QObject::disconnect(*activeConn);
      *activeConn = {};
    }
    // Never invoke onChanged when win == nullptr: ~QQuickItem() emits windowChanged(nullptr)
    // after derived class members have already been destroyed.
    if (!safeItem || !win) return;
    QPointer<QQuickWindow> safeWin(win);
    *activeConn = QObject::connect(win, &QWindow::activeChanged, safeItem.data(), [safeItem, safeWin, onChanged]() {
      if (!safeItem || !safeWin) return;
      onChanged(safeWin->isActive());
    });
    onChanged(win->isActive());
  };
  QObject::connect(item, &QQuickItem::windowChanged, item, bindTo);
  if (QQuickWindow* cur = item->window()) {
    bindTo(cur);
  }
}

} // namespace lerp::kit::detail
