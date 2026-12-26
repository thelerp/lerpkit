#pragma once

#include <QQuickItem>

#include <vector>

namespace lerp::kit {

namespace detail {
inline constexpr const char* kExplicitVisibleProp = "_kitExplicitVisible";
} // namespace detail

// Shared base for layout containers (FlexItem, ZStackItem, GridItem).
// Centralizes padding, min/fixed bounds, dirty-flag propagation, and child lifecycle hooks.
class LayoutContainerBase : public QQuickItem {
  Q_OBJECT
public:
  explicit LayoutContainerBase(QQuickItem* parent = nullptr);
  ~LayoutContainerBase() override = default;

  void setPadding(qreal all);
  void setPadding(qreal vertical, qreal horizontal);
  void setPadding(qreal top, qreal right, qreal bottom, qreal left);
  void setMinWidth(qreal w);
  void setMinHeight(qreal h);
  void setFixedWidth(qreal w);
  void setFixedHeight(qreal h);
  void setAutoSize(bool enabled = true);
  [[nodiscard]] qreal fixedWidth() const noexcept { return m_fixedWidth; }
  [[nodiscard]] qreal fixedHeight() const noexcept { return m_fixedHeight; }
  [[nodiscard]] bool autoSize() const noexcept { return m_autoSize; }

  void markLayoutDirty();
  virtual void relayout(bool force = false) = 0;
  [[nodiscard]] QSizeF fitContentNow();

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  virtual void onChildItemRemoved(QQuickItem* child) = 0;
  void syncAutoSize();

  qreal m_padTop = 0.0;
  qreal m_padRight = 0.0;
  qreal m_padBottom = 0.0;
  qreal m_padLeft = 0.0;
  qreal m_minWidth = 0.0;
  qreal m_minHeight = 0.0;
  qreal m_fixedWidth = 0.0;
  qreal m_fixedHeight = 0.0;
  bool m_layoutDirty = true;
  bool m_inArrange = false;
  bool m_autoSize = false;
};

enum class ZAlign {
  Fill,
  TopStart,
  TopCenter,
  TopEnd,
  CenterStart,
  Center,
  CenterEnd,
  BottomStart,
  BottomCenter,
  BottomEnd,
};

// Layered overlay stack container. Sizes to the largest child's implicit bounds
// (or explicit fixed/min bounds) and arranges Fill or aligned children automatically
// on polish/resize without manual geometryChange boilerplate.
class ZStackItem : public LayoutContainerBase {
  Q_OBJECT
public:
  explicit ZStackItem(QQuickItem* parent = nullptr);
  ~ZStackItem() override;

  void addChild(QQuickItem* child, ZAlign align = ZAlign::Fill);
  void removeChild(QQuickItem* child);
  void clearChildren();

  void relayout(bool force = false) override;

protected:
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void updatePolish() override;
  void onChildItemRemoved(QQuickItem* child) override;

private:
  void measureSubtree();
  void arrangeSubtree();

  struct Entry {
    QQuickItem* item = nullptr;
    ZAlign align = ZAlign::Fill;
    QMetaObject::Connection visConn;
    QMetaObject::Connection iwConn;
    QMetaObject::Connection ihConn;
  };

  std::vector<Entry> m_entries;
};

// Uniform 2D grid container with fixed column count OR responsive auto-fit minCellWidth.
// Computes implicitHeight automatically from visible child count and row height.
class GridItem : public LayoutContainerBase {
  Q_OBJECT
public:
  explicit GridItem(QQuickItem* parent = nullptr);
  ~GridItem() override;

  void setColumns(int columns);        // >0 fixed column count; <=0 auto-fit from minCellWidth
  void setMinCellWidth(qreal w);       // used when columns <= 0
  void setCellWidth(qreal w);          // >0 fixed cell width; <=0 stretch cells to fill width
  void setCellHeight(qreal h);         // >0 fixed row height; <=0 max child implicitHeight
  void setSpacing(qreal gap);
  void setColumnSpacing(qreal gap);
  void setRowSpacing(qreal gap);

  void addChild(QQuickItem* child);
  void removeChild(QQuickItem* child);
  void clearChildren();

  [[nodiscard]] int resolvedColumns() const noexcept { return m_resolvedColumns; }
  void relayout(bool force = false) override;

protected:
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void updatePolish() override;
  void onChildItemRemoved(QQuickItem* child) override;

private:
  void measureAndArrange();

  struct Entry {
    QQuickItem* item = nullptr;
    QMetaObject::Connection visConn;
    QMetaObject::Connection iwConn;
    QMetaObject::Connection ihConn;
  };

  int m_columns = 0;
  int m_resolvedColumns = 1;
  qreal m_minCellW = 100.0;
  qreal m_cellW = 0.0;
  qreal m_cellH = 0.0;
  qreal m_colGap = 0.0;
  qreal m_rowGap = 0.0;
  std::vector<Entry> m_entries;
};

} // namespace lerp::kit
