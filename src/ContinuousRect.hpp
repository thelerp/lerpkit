#pragma once

#include "lerp/kit/LerpKit.hpp"

#include <QColor>
#include <QPainterPath>
#include <QQuickItem>
#include <QRectF>

namespace lerp::kit::detail {

struct CornerRadii4 {
  qreal topLeft = 0.0;
  qreal topRight = 0.0;
  qreal bottomRight = 0.0;
  qreal bottomLeft = 0.0;
};

// Builds a rectangle path with continuous G2-smoothed corners or circular arcs.
// Falls back to pure semicircles when radius >= min(w, h) / 2.
QPainterPath buildContinuousRectPath(const QRectF& rect, const CornerRadii4& radii,
                                     CornerCurve curve = CornerCurve::Continuous);

inline QPainterPath buildContinuousRectPath(const QRectF& rect, qreal radius,
                                            CornerCurve curve = CornerCurve::Continuous) {
  return buildContinuousRectPath(rect, CornerRadii4{radius, radius, radius, radius}, curve);
}

// Batchable 4-vertex GPU SDF rounded rectangle with analytic 1px physical AA.
class ContinuousRect final : public QQuickItem {
public:
  explicit ContinuousRect(QQuickItem* parent = nullptr);

  void setColor(const QColor& color);
  [[nodiscard]] const QColor& color() const noexcept { return m_color; }

  void setBorderColor(const QColor& color);
  [[nodiscard]] const QColor& borderColor() const noexcept { return m_borderColor; }

  void setBorderWidth(qreal width);
  [[nodiscard]] qreal borderWidth() const noexcept { return m_borderWidth; }

  void setRadius(qreal radius);
  [[nodiscard]] qreal radius() const noexcept { return m_uniformRadius; }

  void setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft);
  [[nodiscard]] CornerRadii4 cornerRadii() const noexcept;

  void setCornerCurve(CornerCurve curve);
  [[nodiscard]] CornerCurve cornerCurve() const noexcept { return m_curve; }

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  QColor m_color = Qt::transparent;
  QColor m_borderColor = Qt::transparent;
  qreal m_borderWidth = 0.0;
  qreal m_uniformRadius = 0.0;
  CornerRadii4 m_perCorner{};
  bool m_usePerCorner = false;
  CornerCurve m_curve = CornerCurve::Continuous;
  qreal m_lastDpr = 1.0;
  bool m_dirty = true;
};

} // namespace lerp::kit::detail
