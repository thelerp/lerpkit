#pragma once

#include <QQuickItem>
#include <QQuickWindow>

#include <cmath>

namespace lerp::kit::detail {

inline qreal snapPhys(qreal v, qreal dpr) noexcept {
  if (dpr <= 0.0) return std::round(v);
  return std::round(v * dpr) / dpr;
}

inline qreal itemDpr(const QQuickItem* it) noexcept {
  return (it && it->window()) ? it->window()->effectiveDevicePixelRatio() : 1.0;
}

} // namespace lerp::kit::detail
