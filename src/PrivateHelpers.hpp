#pragma once

#include "lerp/kit/LerpKit.hpp"
#include "ContinuousRect.hpp"
#include "MotionAndShadow.hpp"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <QtQuick/private/qquickflickable_p.h>
#include <QtQuick/private/qquickmousearea_p.h>
#include <QtQuick/private/qquickrectangle_p.h>
#include <QtQuick/private/qquicktext_p.h>
#include <QtQuick/private/qquicktextinput_p.h>

#include <algorithm>

class QHoverEvent;
class QMouseEvent;
class QWheelEvent;

namespace lerp::kit::detail {

inline ContinuousRect* asCRect(QQuickItem* p) noexcept { return static_cast<ContinuousRect*>(p); }
inline QQuickRectangle* asRect(QQuickItem* p) noexcept { return static_cast<QQuickRectangle*>(p); }
inline QQuickText* asText(QQuickItem* p) noexcept { return static_cast<QQuickText*>(p); }
inline QQuickMouseArea* asMouse(QQuickItem* p) noexcept { return static_cast<QQuickMouseArea*>(p); }
inline QQuickTextInput* asTextInput(QQuickItem* p) noexcept { return static_cast<QQuickTextInput*>(p); }
inline QQuickFlickable* asFlick(QQuickItem* p) noexcept { return static_cast<QQuickFlickable*>(p); }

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

// Responsive desktop wheel + 1:1 touchpad flickable (fixes Qt6 Wayland's 15px axis pixelDelta mouse trap).
class SmoothFlickable final : public QQuickFlickable {
public:
  explicit SmoothFlickable(QQuickItem* parent = nullptr);

  void cancelWheelAnim();
  void wheelEvent(QWheelEvent* ev) override;

private:
  qreal m_targetY = 0.0;
  bool m_animActive = false;
  QElapsedTimer m_wheelTimer;
  int m_wheelStreak = 0;
  int m_lastWheelDir = 0;
};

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
  QQuickRectangle* m_pill = nullptr;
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

inline void applyFontFamily(QQuickText* txt, const QString& family) {
  QFont f = txt->font();
  if (f.family() == family &&
      f.hintingPreference() == QFont::PreferVerticalHinting &&
      (f.styleStrategy() & QFont::NoSubpixelAntialias)) {
    return;
  }
  f.setFamily(family);
  Theme::configureUiFont(f);
  txt->setFont(f);
}

inline void applyFontFamily(QQuickTextInput* inp, const QString& family) {
  QFont f = inp->font();
  if (f.family() == family &&
      f.hintingPreference() == QFont::PreferVerticalHinting &&
      (f.styleStrategy() & QFont::NoSubpixelAntialias)) {
    return;
  }
  f.setFamily(family);
  Theme::configureUiFont(f);
  inp->setFont(f);
}

} // namespace lerp::kit::detail
