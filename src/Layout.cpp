#include "lerp/kit/Layout.hpp"
#include "lerp/kit/LerpKit.hpp"
#include "PrivateHelpers.hpp"

#include <algorithm>
#include <cmath>

namespace lerp::kit {

using detail::disconnectLayoutConns;
using detail::isChildExplicitlyVisible;
using detail::snapToDpr;

namespace {

void relayoutSubContainer(QQuickItem* child) {
  if (auto* c = qobject_cast<LayoutContainerBase*>(child)) {
    c->relayout(true);
  }
}

} // namespace

LayoutContainerBase::LayoutContainerBase(QQuickItem* parent)
    : QQuickItem(parent) {}

void LayoutContainerBase::setPadding(qreal all) { setPadding(all, all, all, all); }
void LayoutContainerBase::setPadding(qreal vertical, qreal horizontal) {
  setPadding(vertical, horizontal, vertical, horizontal);
}
void LayoutContainerBase::setPadding(qreal top, qreal right, qreal bottom, qreal left) {
  if (qFuzzyCompare(m_padTop, top) && qFuzzyCompare(m_padRight, right) &&
      qFuzzyCompare(m_padBottom, bottom) && qFuzzyCompare(m_padLeft, left)) {
    return;
  }
  m_padTop = top;
  m_padRight = right;
  m_padBottom = bottom;
  m_padLeft = left;
  markLayoutDirty();
}

void LayoutContainerBase::setMinWidth(qreal w) {
  if (qFuzzyCompare(m_minWidth, w)) return;
  m_minWidth = w;
  markLayoutDirty();
}

void LayoutContainerBase::setMinHeight(qreal h) {
  if (qFuzzyCompare(m_minHeight, h)) return;
  m_minHeight = h;
  markLayoutDirty();
}

void LayoutContainerBase::setFixedWidth(qreal w) {
  if (qFuzzyCompare(m_fixedWidth, w)) return;
  m_fixedWidth = w;
  setImplicitWidth(w);
  setWidth(w);
  markLayoutDirty();
}

void LayoutContainerBase::setFixedHeight(qreal h) {
  if (qFuzzyCompare(m_fixedHeight, h)) return;
  m_fixedHeight = h;
  setImplicitHeight(h);
  setHeight(h);
  markLayoutDirty();
}

void LayoutContainerBase::setAutoSize(bool enabled) {
  if (m_autoSize == enabled) return;
  m_autoSize = enabled;
  if (m_autoSize) markLayoutDirty();
}

void LayoutContainerBase::syncAutoSize() {
  if (!m_autoSize) return;
  const qreal targetW = m_fixedWidth > 0.0 ? m_fixedWidth : implicitWidth();
  const qreal targetH = m_fixedHeight > 0.0 ? m_fixedHeight : implicitHeight();
  if (!qFuzzyCompare(width() + 1.0, targetW + 1.0) ||
      !qFuzzyCompare(height() + 1.0, targetH + 1.0)) {
    const bool prevArrange = m_inArrange;
    m_inArrange = true;
    setSize(QSizeF(targetW, targetH));
    m_inArrange = prevArrange;
  }
}

QSizeF LayoutContainerBase::fitContentNow() {
  const bool prev = m_autoSize;
  m_autoSize = true;
  relayout(true);
  m_autoSize = prev;
  return size();
}

void LayoutContainerBase::markLayoutDirty() {
  m_layoutDirty = true;
  polish();
  if (auto* p = qobject_cast<LayoutContainerBase*>(parentItem())) {
    if (!p->m_layoutDirty) p->markLayoutDirty();
  }
}

void LayoutContainerBase::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
    markLayoutDirty();
  }
  if (change == ItemVisibleHasChanged && value.boolValue) {
    markLayoutDirty();
  }
  if (change == ItemChildRemovedChange && value.item) {
    onChildItemRemoved(value.item);
  }
}

ZStackItem::ZStackItem(QQuickItem* parent)
    : LayoutContainerBase(parent) {}

ZStackItem::~ZStackItem() {
  detail::disconnectAllLayoutEntries(m_entries);
}

void ZStackItem::addChild(QQuickItem* child, ZAlign align) {
  if (!child) return;
  for (Entry& e : m_entries) {
    if (e.item == child) {
      e.align = align;
      markLayoutDirty();
      return;
    }
  }
  Entry e;
  e.align = align;
  detail::attachLayoutEntry(this, e, child, [this]() {
    if (!m_inArrange) markLayoutDirty();
  });
  m_entries.push_back(std::move(e));
  markLayoutDirty();
}

void ZStackItem::removeChild(QQuickItem* child) {
  detail::removeLayoutEntry(this, m_entries, child);
}

void ZStackItem::clearChildren() {
  detail::clearLayoutEntries(this, m_entries);
}

void ZStackItem::measureSubtree() {
  qreal maxW = 0.0;
  qreal maxH = 0.0;
  for (const Entry& e : m_entries) {
    if (!isChildExplicitlyVisible(this, e.item)) continue;
    if (auto* sub = qobject_cast<ZStackItem*>(e.item)) {
      if (sub->m_layoutDirty) sub->measureSubtree();
    } else if (auto* f = qobject_cast<FlexItem*>(e.item)) {
      f->relayout(false);
    }
    const qreal cw = e.item->implicitWidth() > 0.0 ? e.item->implicitWidth() : e.item->width();
    const qreal ch = e.item->implicitHeight() > 0.0 ? e.item->implicitHeight() : e.item->height();
    maxW = std::max(maxW, cw);
    maxH = std::max(maxH, ch);
  }
  const qreal padH = m_padLeft + m_padRight;
  const qreal padV = m_padTop + m_padBottom;
  setImplicitWidth(m_fixedWidth > 0.0 ? m_fixedWidth : std::max(m_minWidth, maxW + padH));
  setImplicitHeight(m_fixedHeight > 0.0 ? m_fixedHeight : std::max(m_minHeight, maxH + padV));
}

void ZStackItem::arrangeSubtree() {
  m_inArrange = true;
  m_layoutDirty = false;

  const qreal availW = std::max<qreal>(0.0, width() - m_padLeft - m_padRight);
  const qreal availH = std::max<qreal>(0.0, height() - m_padTop - m_padBottom);

  for (const Entry& e : m_entries) {
    if (!isChildExplicitlyVisible(this, e.item)) continue;
    if (e.align == ZAlign::Fill) {
      const qreal x = snapToDpr(this, m_padLeft);
      const qreal y = snapToDpr(this, m_padTop);
      const qreal w = snapToDpr(this, m_padLeft + availW) - x;
      const qreal h = snapToDpr(this, m_padTop + availH) - y;
      e.item->setPosition(QPointF(x, y));
      e.item->setSize(QSizeF(w, h));
    } else {
      const qreal cw = e.item->implicitWidth() > 0.0 ? e.item->implicitWidth() : e.item->width();
      const qreal ch = e.item->implicitHeight() > 0.0 ? e.item->implicitHeight() : e.item->height();
      qreal x = m_padLeft;
      qreal y = m_padTop;
      switch (e.align) {
      case ZAlign::TopStart:
      case ZAlign::CenterStart:
      case ZAlign::BottomStart:
        x = m_padLeft;
        break;
      case ZAlign::TopCenter:
      case ZAlign::Center:
      case ZAlign::BottomCenter:
        x = m_padLeft + (availW - cw) * 0.5;
        break;
      case ZAlign::TopEnd:
      case ZAlign::CenterEnd:
      case ZAlign::BottomEnd:
        x = m_padLeft + (availW - cw);
        break;
      case ZAlign::Fill:
        break;
      }
      switch (e.align) {
      case ZAlign::TopStart:
      case ZAlign::TopCenter:
      case ZAlign::TopEnd:
        y = m_padTop;
        break;
      case ZAlign::CenterStart:
      case ZAlign::Center:
      case ZAlign::CenterEnd:
        y = m_padTop + (availH - ch) * 0.5;
        break;
      case ZAlign::BottomStart:
      case ZAlign::BottomCenter:
      case ZAlign::BottomEnd:
        y = m_padTop + (availH - ch);
        break;
      case ZAlign::Fill:
        break;
      }
      const qreal sx = snapToDpr(this, x);
      const qreal sy = snapToDpr(this, y);
      e.item->setPosition(QPointF(sx, sy));
      e.item->setSize(QSizeF(cw, ch));
    }
    relayoutSubContainer(e.item);
  }

  m_inArrange = false;
}

void ZStackItem::relayout(bool force) {
  if (!force && !m_layoutDirty) return;
  measureSubtree();
  syncAutoSize();
  arrangeSubtree();
}

void ZStackItem::updatePolish() {
  if (m_layoutDirty) relayout(false);
}

void ZStackItem::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (!m_inArrange && newGeo.size() != oldGeo.size()) {
    relayout(true);
  }
}

void ZStackItem::onChildItemRemoved(QQuickItem* child) {
  detail::handleLayoutChildRemoved(this, m_entries, child);
}

GridItem::GridItem(QQuickItem* parent)
    : LayoutContainerBase(parent) {}

GridItem::~GridItem() {
  detail::disconnectAllLayoutEntries(m_entries);
}

void GridItem::setColumns(int columns) {
  if (m_columns == columns) return;
  m_columns = columns;
  markLayoutDirty();
}

void GridItem::setMinCellWidth(qreal w) {
  if (qFuzzyCompare(m_minCellW, w)) return;
  m_minCellW = std::max<qreal>(1.0, w);
  markLayoutDirty();
}

void GridItem::setCellWidth(qreal w) {
  if (qFuzzyCompare(m_cellW, w)) return;
  m_cellW = std::max<qreal>(0.0, w);
  markLayoutDirty();
}

void GridItem::setCellHeight(qreal h) {
  if (qFuzzyCompare(m_cellH, h)) return;
  m_cellH = std::max<qreal>(0.0, h);
  markLayoutDirty();
}

void GridItem::setSpacing(qreal gap) {
  if (qFuzzyCompare(m_colGap, gap) && qFuzzyCompare(m_rowGap, gap)) return;
  m_colGap = gap;
  m_rowGap = gap;
  markLayoutDirty();
}

void GridItem::setColumnSpacing(qreal gap) {
  if (qFuzzyCompare(m_colGap, gap)) return;
  m_colGap = gap;
  markLayoutDirty();
}

void GridItem::setRowSpacing(qreal gap) {
  if (qFuzzyCompare(m_rowGap, gap)) return;
  m_rowGap = gap;
  markLayoutDirty();
}

void GridItem::addChild(QQuickItem* child) {
  if (!child) return;
  for (const Entry& e : m_entries) {
    if (e.item == child) return;
  }
  Entry e;
  detail::attachLayoutEntry(this, e, child, [this]() {
    if (!m_inArrange) markLayoutDirty();
  });
  m_entries.push_back(std::move(e));
  markLayoutDirty();
}

void GridItem::removeChild(QQuickItem* child) {
  detail::removeLayoutEntry(this, m_entries, child);
}

void GridItem::clearChildren() {
  detail::clearLayoutEntries(this, m_entries);
}

void GridItem::measureAndArrange() {
  m_inArrange = true;
  m_layoutDirty = false;

  std::vector<QQuickItem*> vis;
  vis.reserve(m_entries.size());
  qreal maxChildH = 0.0;
  for (const Entry& e : m_entries) {
    if (!isChildExplicitlyVisible(this, e.item)) continue;
    vis.push_back(e.item);
    const qreal ch = e.item->implicitHeight() > 0.0 ? e.item->implicitHeight() : e.item->height();
    maxChildH = std::max(maxChildH, ch);
  }

  const qreal refW = width() > 0.0 ? width() : (m_fixedWidth > 0.0 ? m_fixedWidth : implicitWidth());
  const qreal availW = std::max<qreal>(0.0, refW - m_padLeft - m_padRight);

  int cols = 1;
  if (m_columns > 0) {
    cols = m_columns;
  } else if (availW > 0.0) {
    const qreal unit = (m_cellW > 0.0 ? m_cellW : m_minCellW);
    cols = std::max(1, static_cast<int>(std::floor((availW + m_colGap) / std::max<qreal>(1.0, unit + m_colGap))));
  }
  m_resolvedColumns = cols;

  const qreal cellW = (m_cellW > 0.0)
      ? m_cellW
      : (availW > 0.0 ? std::max<qreal>(0.0, (availW - m_colGap * (cols - 1)) / cols) : m_minCellW);
  const qreal cellH = m_cellH > 0.0 ? m_cellH : maxChildH;

  const int count = static_cast<int>(vis.size());
  const int rows = count > 0 ? ((count + cols - 1) / cols) : 0;
  const qreal contentH = rows > 0 ? (rows * cellH + (rows - 1) * m_rowGap) : 0.0;
  const qreal totalH = m_padTop + contentH + m_padBottom;

  if (m_fixedWidth > 0.0) {
    setImplicitWidth(m_fixedWidth);
  } else if (cols > 0 && cellW > 0.0) {
    setImplicitWidth(m_padLeft + cols * cellW + (cols - 1) * m_colGap + m_padRight);
  }
  setImplicitHeight(totalH);
  syncAutoSize();

  for (int i = 0; i < count; ++i) {
    const int r = i / cols;
    const int c = i % cols;
    const qreal x = snapToDpr(this, m_padLeft + c * (cellW + m_colGap));
    const qreal y = snapToDpr(this, m_padTop + r * (cellH + m_rowGap));
    const qreal w = snapToDpr(this, x + cellW) - x;
    const qreal h = snapToDpr(this, y + cellH) - y;
    vis[static_cast<size_t>(i)]->setPosition(QPointF(x, y));
    vis[static_cast<size_t>(i)]->setSize(QSizeF(w, h));
    relayoutSubContainer(vis[static_cast<size_t>(i)]);
  }

  m_inArrange = false;
}

void GridItem::relayout(bool force) {
  if (!force && !m_layoutDirty) return;
  measureAndArrange();
}

void GridItem::updatePolish() {
  if (m_layoutDirty) relayout(false);
}

void GridItem::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (!m_inArrange && newGeo.size() != oldGeo.size()) {
    relayout(true);
  }
}

void GridItem::onChildItemRemoved(QQuickItem* child) {
  detail::handleLayoutChildRemoved(this, m_entries, child);
}

} // namespace lerp::kit
