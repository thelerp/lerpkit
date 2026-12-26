#pragma once

#include "lerp/kit/ui/Core.hpp"

namespace lerp::kit::ui {

// Stack & Box builders (FlexItem)

template <typename Derived>
class FlexBuilderBase : public NodeBuilder<Derived, FlexItem> {
public:
  using NodeBuilder<Derived, FlexItem>::NodeBuilder;

  Derived& spacing(qreal gap) { this->m_item->setSpacing(gap); return this->self(); }
  Derived& padding(qreal all) { this->m_item->setPadding(all); return this->self(); }
  Derived& padding(qreal v, qreal h) { this->m_item->setPadding(v, h); return this->self(); }
  Derived& padding(qreal t, qreal r, qreal b, qreal l) { this->m_item->setPadding(t, r, b, l); return this->self(); }
  Derived& align(FlexAlign a) { this->m_item->setAlign(a); return this->self(); }
  Derived& justify(FlexJustify j) { this->m_item->setJustify(j); return this->self(); }
  Derived& minWidth(qreal w) { this->m_item->setMinWidth(w); return this->self(); }
  Derived& minHeight(qreal h) { this->m_item->setMinHeight(h); return this->self(); }
  Derived& fixedWidth(qreal w) { this->m_item->setFixedWidth(w); return this->self(); }
  Derived& fixedHeight(qreal h) { this->m_item->setFixedHeight(h); return this->self(); }
  Derived& fixedSize(qreal w, qreal h) {
    this->m_item->setFixedWidth(w);
    this->m_item->setFixedHeight(h);
    return this->self();
  }
  Derived& fitContent(bool enabled = true) {
    this->m_item->setAutoSize(enabled);
    return this->self();
  }

  Derived& bg(ColorRole role, qreal r = 0.0) { this->m_item->setBackground(role, r); return this->self(); }
  Derived& bg(const QColor& c, qreal r = -1.0) { this->m_item->setCustomBackground(c, r); return this->self(); }

  template <SignalOf<QColor> S>
  Derived& bg(const S& sig, qreal r = -1.0) {
    detail::bindSignal(this->m_item, sig, [r](FlexItem* raw, const QColor& c) {
      raw->setCustomBackground(c, r);
    });
    return this->self();
  }

  template <SignalOf<ColorRole> S>
  Derived& bg(const S& sig, qreal r = 0.0) {
    detail::bindSignal(this->m_item, sig, [r](FlexItem* raw, ColorRole role) {
      raw->setBackground(role, r);
    });
    return this->self();
  }

  Derived& hover(ColorRole role) { this->m_item->setHoverRole(role); return this->self(); }
  Derived& radius(qreal r) { this->m_item->setRadius(r); return this->self(); }
  Derived& cornerRadii(qreal tl, qreal tr, qreal br, qreal bl) { this->m_item->setCornerRadii(tl, tr, br, bl); return this->self(); }
  Derived& curve(CornerCurve c) { this->m_item->setCornerCurve(c); return this->self(); }
  Derived& border(ColorRole role, qreal w = Tokens::Border::Hairline) { this->m_item->setBorder(role, w); return this->self(); }
  Derived& border(const QColor& c, qreal w = Tokens::Border::Hairline) { this->m_item->setCustomBorder(c, w); return this->self(); }

  template <SignalOf<ColorRole> S>
  Derived& border(const S& sig, qreal w = Tokens::Border::Hairline) {
    detail::bindSignal(this->m_item, sig, [w](FlexItem* raw, ColorRole role) {
      raw->setBorder(role, w);
    });
    return this->self();
  }

  template <SignalOf<QColor> S>
  Derived& border(const S& sig, qreal w = Tokens::Border::Hairline) {
    detail::bindSignal(this->m_item, sig, [w](FlexItem* raw, const QColor& c) {
      raw->setCustomBorder(c, w);
    });
    return this->self();
  }

  Derived& glass(GlassStyle style) { this->m_item->setGlass(style); return this->self(); }
  Derived& onClick(std::function<void()> cb) { this->m_item->setOnClick(std::move(cb)); return this->self(); }
  Derived& onContextMenu(std::function<void(QPointF)> cb) { this->m_item->setOnContextMenu(std::move(cb)); return this->self(); }

  template <typename... Children>
  Derived& children(Children&&... kids) {
    (detail::addChildToFlex(this->m_item, Child(std::forward<Children>(kids))), ...);
    return this->self();
  }

  Derived& child(const Child& c) {
    detail::addChildToFlex(this->m_item, c);
    return this->self();
  }
};

class VStack final : public FlexBuilderBase<VStack> {
public:
  explicit VStack(QQuickItem* parent = nullptr)
      : FlexBuilderBase<VStack>(new FlexItem(FlexDirection::Column, parent)) {}
};

class HStack final : public FlexBuilderBase<HStack> {
public:
  explicit HStack(QQuickItem* parent = nullptr)
      : FlexBuilderBase<HStack>(new FlexItem(FlexDirection::Row, parent)) {}
};

// Lightweight styled box (backed by FlexItem::Column with zero gap).
class Box final : public FlexBuilderBase<Box> {
public:
  explicit Box(QQuickItem* parent = nullptr)
      : FlexBuilderBase<Box>(new FlexItem(FlexDirection::Column, parent)) {}
};

// ZStack, GlassBox & Grid builders

template <typename Derived, typename StackT>
class ZStackBuilderBase : public NodeBuilder<Derived, StackT> {
public:
  using NodeBuilder<Derived, StackT>::NodeBuilder;

  Derived& padding(qreal all) { this->m_item->setPadding(all); return this->self(); }
  Derived& padding(qreal v, qreal h) { this->m_item->setPadding(v, h); return this->self(); }
  Derived& padding(qreal t, qreal r, qreal b, qreal l) { this->m_item->setPadding(t, r, b, l); return this->self(); }
  Derived& minWidth(qreal w) { this->m_item->setMinWidth(w); return this->self(); }
  Derived& minHeight(qreal h) { this->m_item->setMinHeight(h); return this->self(); }
  Derived& fixedWidth(qreal w) { this->m_item->setFixedWidth(w); return this->self(); }
  Derived& fixedHeight(qreal h) { this->m_item->setFixedHeight(h); return this->self(); }
  Derived& fixedSize(qreal w, qreal h) {
    this->m_item->setFixedWidth(w);
    this->m_item->setFixedHeight(h);
    return this->self();
  }
  Derived& fitContent(bool enabled = true) {
    this->m_item->setAutoSize(enabled);
    return this->self();
  }

  template <typename... Children>
  Derived& children(Children&&... kids) {
    (detail::addChildToZStack(this->m_item, Child(std::forward<Children>(kids))), ...);
    return this->self();
  }

  Derived& child(const Child& c) {
    detail::addChildToZStack(this->m_item, c);
    return this->self();
  }
};

class ZStack final : public ZStackBuilderBase<ZStack, ZStackItem> {
public:
  explicit ZStack(QQuickItem* parent = nullptr)
      : ZStackBuilderBase<ZStack, ZStackItem>(new ZStackItem(parent)) {}
};

class GlassBox final : public ZStackBuilderBase<GlassBox, GlassContainer> {
public:
  explicit GlassBox(qreal r = Tokens::Radius::Card,
                    const QString& var = QStringLiteral("liquid"),
                    bool withSolidLayer = false,
                    bool withHoverLayer = false,
                    QQuickItem* parent = nullptr)
      : ZStackBuilderBase<GlassBox, GlassContainer>(
            new GlassContainer(parent, r, var, withSolidLayer, withHoverLayer)) {}

  GlassBox& radius(qreal r) { m_item->setRadius(r); return *this; }
  GlassBox& variant(const QString& v) { m_item->setVariant(v); return *this; }
  GlassBox& hovered(bool h) { m_item->setHovered(h); return *this; }
};

class Grid final : public NodeBuilder<Grid, GridItem> {
public:
  explicit Grid(QQuickItem* parent = nullptr)
      : NodeBuilder<Grid, GridItem>(new GridItem(parent)) {}

  Grid& columns(int cols) { m_item->setColumns(cols); return *this; }
  Grid& minCellWidth(qreal w) { m_item->setMinCellWidth(w); return *this; }
  Grid& cellWidth(qreal w) { m_item->setCellWidth(w); return *this; }
  Grid& cellHeight(qreal h) { m_item->setCellHeight(h); return *this; }
  Grid& cellSize(qreal w, qreal h) { m_item->setCellWidth(w); m_item->setCellHeight(h); return *this; }
  Grid& spacing(qreal gap) { m_item->setSpacing(gap); return *this; }
  Grid& columnSpacing(qreal gap) { m_item->setColumnSpacing(gap); return *this; }
  Grid& rowSpacing(qreal gap) { m_item->setRowSpacing(gap); return *this; }
  Grid& padding(qreal all) { m_item->setPadding(all); return *this; }
  Grid& padding(qreal v, qreal h) { m_item->setPadding(v, h); return *this; }
  Grid& padding(qreal t, qreal r, qreal b, qreal l) { m_item->setPadding(t, r, b, l); return *this; }
  Grid& fixedWidth(qreal w) { m_item->setFixedWidth(w); return *this; }
  Grid& fitContent(bool enabled = true) { m_item->setAutoSize(enabled); return *this; }

  template <typename... Children>
  Grid& children(Children&&... kids) {
    (detail::addChildToGrid(m_item, Child(std::forward<Children>(kids))), ...);
    return *this;
  }
};

class Scroll final : public NodeBuilder<Scroll, ScrollView> {
public:
  explicit Scroll(QQuickItem* parent = nullptr)
      : NodeBuilder<Scroll, ScrollView>(new ScrollView(parent)) {}

  Scroll& contentPadding(qreal all) { m_item->setContentPadding(all, all); return *this; }
  Scroll& contentPadding(qreal v, qreal h) { m_item->setContentPadding(v, h); return *this; }
  Scroll& contentSpacing(qreal gap) { m_item->setContentSpacing(gap); return *this; }

  template <typename... Children>
  Scroll& children(Children&&... kids) {
    FlexItem* host = m_item->content();
    (detail::addChildToFlex(host, Child(std::forward<Children>(kids))), ...);
    return *this;
  }

  Scroll& child(const Child& c) {
    detail::addChildToFlex(m_item->content(), c);
    return *this;
  }
};

class HitArea final : public NodeBuilder<HitArea, InteractiveArea> {
public:
  explicit HitArea(QQuickItem* parent = nullptr)
      : NodeBuilder<HitArea, InteractiveArea>(new InteractiveArea(parent)) {}

  HitArea& onClick(std::function<void()> cb) { m_item->onClick = std::move(cb); return *this; }
  HitArea& onRightClick(std::function<void()> cb) { m_item->onRightClick = std::move(cb); return *this; }
  HitArea& onHover(std::function<void(bool)> cb) { m_item->onHoverChanged = std::move(cb); return *this; }
  HitArea& onWheel(std::function<void(int)> cb) { m_item->onWheel = std::move(cb); return *this; }
};

class Divider final : public NodeBuilder<Divider, kit::Divider> {
public:
  explicit Divider(bool vertical = false, QQuickItem* parent = nullptr)
      : NodeBuilder<Divider, kit::Divider>(new kit::Divider(vertical, parent)) {}

  Divider& color(ColorRole role) { m_item->setColorRole(role); return *this; }

  template <SignalOf<ColorRole> S>
  Divider& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Divider* raw, ColorRole role) { raw->setColorRole(role); });
    return *this;
  }
};

class Spacer final : public NodeBuilder<Spacer, kit::Spacer> {
public:
  explicit Spacer(qreal growVal = 1.0, QQuickItem* parent = nullptr)
      : NodeBuilder<Spacer, kit::Spacer>(new kit::Spacer(parent)) {
    grow(growVal);
  }
};

using ScrollView = Scroll;

} // namespace lerp::kit::ui
