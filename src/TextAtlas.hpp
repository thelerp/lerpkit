#pragma once

#include <QColor>
#include <QFont>
#include <QGlyphRun>
#include <QQuickItem>
#include <QString>
#include <QTextOption>

#include <cstdint>
#include <vector>

class QTextLine;

namespace lerp::kit::detail {

[[nodiscard]] qreal effectiveTextDpr(const QQuickItem* item) noexcept;
[[nodiscard]] QFont makePhysicalFont(const QFont& logicalFont, qreal dpr);

// GPU glyph-atlas text item shaped via QTextLayout + QRawFont.
// Batches all TextItems in a window into a shared atlas draw call.
class TextItem final : public QQuickItem {
  Q_OBJECT
public:
  explicit TextItem(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  [[nodiscard]] const QString& text() const noexcept { return m_text; }

  void setFont(const QFont& font);
  [[nodiscard]] const QFont& font() const noexcept { return m_font; }

  void setColor(const QColor& color);
  [[nodiscard]] const QColor& color() const noexcept { return m_color; }

  void setHAlign(Qt::Alignment align);
  void setVAlign(Qt::Alignment align);
  void setElideMode(Qt::TextElideMode mode);
  void setMaximumLineCount(int count);
  void setWrapMode(QTextOption::WrapMode mode);
  void setHighlightRange(int start, int end, const QColor& color);
  void clearHighlightRange();
  void resetWidth();

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  struct ColoredRuns {
    QList<QGlyphRun> runs;
    bool highlighted = false;
  };

  struct ShapedLine {
    std::vector<ColoredRuns> segments;
    qreal x = 0.0;
    qreal y = 0.0;
    qreal width = 0.0;
    qreal height = 0.0;
  };

  void populateSegments(const QTextLine& line, ShapedLine& sl) const;
  bool shapeSingleLine(const QString& text, const QFont& physFont, qreal tabStopPhys, qreal yPhys,
                       bool applyHighlight, ShapedLine& out) const;
  void rebuildLayout(bool onGuiThread = true);

  QString m_text;
  QFont m_font;
  QColor m_color = Qt::white;
  Qt::Alignment m_hAlign = Qt::AlignLeft;
  Qt::Alignment m_vAlign = Qt::AlignTop;
  Qt::TextElideMode m_elide = Qt::ElideNone;
  int m_maxLines = 0; // 0 = unlimited
  QTextOption::WrapMode m_wrap = QTextOption::NoWrap;

  int m_hlStart = -1;
  int m_hlEnd = -1;
  QColor m_hlColor;

  std::vector<ShapedLine> m_lines;
  qreal m_contentHPhys = 0.0;
  qreal m_layoutDpr = 1.0;
  qreal m_lastDpr = 1.0;
  qreal m_lastSceneFracX = 0.0;
  qreal m_lastSceneFracY = 0.0;
  std::uint64_t m_lastAtlasGen = 0;
  bool m_layoutDirty = true;
  bool m_geomDirty = true;
};

} // namespace lerp::kit::detail
