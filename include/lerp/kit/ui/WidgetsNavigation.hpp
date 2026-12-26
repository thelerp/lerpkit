#pragma once

#include "lerp/kit/Widgets.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QQuickItem>
#include <QString>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace lerp::kit::ui {

namespace detail {

inline void addPageToCarousel(kit::Carousel* carousel, const Child& c) {
  if (carousel && c.item) carousel->addPage(c.item);
}

} // namespace detail

// Navigation & Multi-View

class Sidebar final : public NodeBuilder<Sidebar, kit::Sidebar> {
public:
  explicit Sidebar(QQuickItem* parent = nullptr)
      : NodeBuilder<Sidebar, kit::Sidebar>(new kit::Sidebar(parent)) {}

  Sidebar& header(const Child& c) { m_item->setHeader(c.item); return *this; }

  Sidebar& titleHeader(Window* win,
                           const QString& titleText,
                           const Child& trailing = Child::none()) {
    m_item->setTitleHeader(win, titleText, trailing.item);
    return *this;
  }

  Sidebar& frosted(bool on = true) { m_item->setFrosted(on); return *this; }
  template <SignalOf<bool> S>
  Sidebar& frosted(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Sidebar* w, bool v) { w->setFrosted(v); });
    return *this;
  }

  Sidebar& selectionStyle(SidebarSelectionStyle style) {
    m_item->setSelectionStyle(style);
    return *this;
  }

  Sidebar& section(const QString& titleText) { m_item->addSection(titleText); return *this; }
  Sidebar& item(const kit::Sidebar::ItemSpec& spec) { m_item->addItem(spec); return *this; }

  Sidebar& item(const QString& id,
                    const QString& label,
                    IconId iconId = IconId::None,
                    const QString& badgeText = {}) {
    m_item->addItem(kit::Sidebar::ItemSpec(id, label, iconId, badgeText));
    return *this;
  }

  Sidebar& selectedId(const QString& id, bool notify = false) {
    m_item->setSelectedId(id, notify);
    return *this;
  }
  template <SignalOf<QString> S>
  Sidebar& selectedId(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Sidebar* w, const QString& id) {
      w->setSelectedId(id, false);
    });
    return *this;
  }

  template <WritableSignalOf<QString> S>
  Sidebar& bindSelectedId(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onSelected,
        [](kit::Sidebar* w, auto cb) { w->setOnSelected(std::move(cb)); },
        [](kit::Sidebar* w, const QString& id) { w->setSelectedId(id, false); });
    return *this;
  }

  Sidebar& itemBadge(const QString& id, const QString& badgeText) {
    m_item->setItemBadge(id, badgeText);
    return *this;
  }
  template <SignalOf<QString> S>
  Sidebar& itemBadge(const QString& id, const S& sig) {
    detail::bindSignal(m_item, sig, [id](kit::Sidebar* w, const QString& badgeText) {
      w->setItemBadge(id, badgeText);
    });
    return *this;
  }

  Sidebar& onSelected(std::function<void(const QString&)> cb) {
    m_onSelected.add(std::move(cb));
    m_item->setOnSelected(m_onSelected);
    return *this;
  }

private:
  detail::CallbackSlot<const QString&> m_onSelected;
};

class OverlaySplitView final : public NodeBuilder<OverlaySplitView, kit::OverlaySplitView> {
public:
  explicit OverlaySplitView(QQuickItem* parent = nullptr)
      : NodeBuilder<OverlaySplitView, kit::OverlaySplitView>(new kit::OverlaySplitView(parent)) {}

  OverlaySplitView& sidebar(const Child& c, qreal widthPx = 248.0) {
    m_item->setSidebar(c.item, widthPx);
    return *this;
  }

  OverlaySplitView& content(const Child& c) { m_item->setContent(c.item); return *this; }
  OverlaySplitView& collapseBreakpoint(qreal px) { m_item->setCollapseBreakpoint(px); return *this; }
  OverlaySplitView& sidebarOnRight(bool right = true) { m_item->setSidebarOnRight(right); return *this; }

  OverlaySplitView& frostedSidebar(bool on = true) { m_item->setFrostedSidebar(on); return *this; }
  template <SignalOf<bool> S>
  OverlaySplitView& frostedSidebar(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::OverlaySplitView* w, bool v) { w->setFrostedSidebar(v); });
    return *this;
  }

  OverlaySplitView& showSidebar(bool show) { m_item->setShowSidebar(show); return *this; }
  template <SignalOf<bool> S>
  OverlaySplitView& showSidebar(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::OverlaySplitView* w, bool v) { w->setShowSidebar(v); });
    return *this;
  }

  OverlaySplitView& onCollapsedChanged(std::function<void(bool)> cb) {
    m_item->setOnCollapsedChanged(std::move(cb));
    return *this;
  }
};

class BreadcrumbBar final : public NodeBuilder<BreadcrumbBar, kit::BreadcrumbBar> {
public:
  explicit BreadcrumbBar(QQuickItem* parent = nullptr)
      : NodeBuilder<BreadcrumbBar, kit::BreadcrumbBar>(new kit::BreadcrumbBar(parent)) {}

  explicit BreadcrumbBar(const std::vector<kit::BreadcrumbBar::Crumb>& list,
                          QQuickItem* parent = nullptr)
      : NodeBuilder<BreadcrumbBar, kit::BreadcrumbBar>(new kit::BreadcrumbBar(parent)) {
    m_item->setCrumbs(list);
  }

  template <SignalOf<std::vector<kit::BreadcrumbBar::Crumb>> S>
  explicit BreadcrumbBar(const S& sig, QQuickItem* parent = nullptr)
      : NodeBuilder<BreadcrumbBar, kit::BreadcrumbBar>(new kit::BreadcrumbBar(parent)) {
    crumbs(sig);
  }

  BreadcrumbBar& crumbs(const std::vector<kit::BreadcrumbBar::Crumb>& list) {
    m_item->setCrumbs(list);
    return *this;
  }
  template <SignalOf<std::vector<kit::BreadcrumbBar::Crumb>> S>
  BreadcrumbBar& crumbs(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::BreadcrumbBar* w, const std::vector<kit::BreadcrumbBar::Crumb>& list) {
      w->setCrumbs(list);
    });
    return *this;
  }

  BreadcrumbBar& onCrumbClicked(std::function<void(int, const QString&)> cb) {
    m_item->setOnCrumbClicked(std::move(cb));
    return *this;
  }
};

class ViewStack final : public NodeBuilder<ViewStack, kit::ViewStack> {
public:
  explicit ViewStack(QQuickItem* parent = nullptr)
      : NodeBuilder<ViewStack, kit::ViewStack>(new kit::ViewStack(parent)) {}

  ViewStack& page(const QString& id,
                      const QString& titleText,
                      IconId iconId,
                      const Child& c) {
    if (c.item) m_item->addPage(id, titleText, iconId, c.item);
    return *this;
  }

  ViewStack& page(const QString& id, const QString& titleText, const Child& c) {
    return page(id, titleText, IconId::None, c);
  }

  ViewStack& current(const QString& id) { m_item->setVisibleChildName(id); return *this; }
  template <SignalOf<QString> S>
  ViewStack& current(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ViewStack* w, const QString& id) {
      w->setVisibleChildName(id);
    });
    return *this;
  }

  template <WritableSignalOf<QString> S>
  ViewStack& bindCurrent(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onChanged,
        [](kit::ViewStack* w, auto cb) { w->setOnChanged(std::move(cb)); },
        [](kit::ViewStack* w, const QString& id) { w->setVisibleChildName(id); },
        [](const QString& id, int) { return id; });
    return *this;
  }

  ViewStack& currentIndex(int idx) { m_item->setVisibleChildIndex(idx); return *this; }
  template <SignalOf<int> S>
  ViewStack& currentIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ViewStack* w, int idx) { w->setVisibleChildIndex(idx); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  ViewStack& bindCurrentIndex(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onChanged,
        [](kit::ViewStack* w, auto cb) { w->setOnChanged(std::move(cb)); },
        [](kit::ViewStack* w, int idx) { w->setVisibleChildIndex(idx); },
        [](const QString&, int idx) { return idx; });
    return *this;
  }

  ViewStack& badge(const QString& id, int count) {
    m_item->setBadgeCount(id, count);
    return *this;
  }
  template <SignalOf<int> S>
  ViewStack& badge(const QString& id, const S& sig) {
    detail::bindSignal(m_item, sig, [id](kit::ViewStack* w, int count) {
      w->setBadgeCount(id, count);
    });
    return *this;
  }

  ViewStack& needsAttention(const QString& id, bool on) {
    m_item->setNeedsAttention(id, on);
    return *this;
  }
  template <SignalOf<bool> S>
  ViewStack& needsAttention(const QString& id, const S& sig) {
    detail::bindSignal(m_item, sig, [id](kit::ViewStack* w, bool on) {
      w->setNeedsAttention(id, on);
    });
    return *this;
  }

  ViewStack& onChanged(std::function<void(const QString&, int)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->setOnChanged(m_onChanged);
    return *this;
  }

private:
  detail::CallbackSlot<const QString&, int> m_onChanged;
};

class ViewSwitcher final : public NodeBuilder<ViewSwitcher, kit::ViewSwitcher> {
public:
  explicit ViewSwitcher(kit::ViewStack* stackPtr = nullptr, QQuickItem* parent = nullptr)
      : NodeBuilder<ViewSwitcher, kit::ViewSwitcher>(new kit::ViewSwitcher(parent)) {
    if (stackPtr) m_item->setStack(stackPtr);
  }

  ViewSwitcher& stack(kit::ViewStack* stackPtr) { m_item->setStack(stackPtr); return *this; }

  ViewSwitcher& style(ViewSwitcherStyle s) { m_item->setStyle(s); return *this; }
  template <SignalOf<ViewSwitcherStyle> S>
  ViewSwitcher& style(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ViewSwitcher* w, ViewSwitcherStyle s) { w->setStyle(s); });
    return *this;
  }
};

class TabBar final : public NodeBuilder<TabBar, kit::TabBar> {
public:
  explicit TabBar(QQuickItem* parent = nullptr)
      : NodeBuilder<TabBar, kit::TabBar>(new kit::TabBar(parent)) {}

  TabBar& tab(const kit::TabBar::TabSpec& spec, bool activate = true) {
    m_item->addTab(spec, activate);
    return *this;
  }

  TabBar& tabs(std::vector<kit::TabBar::TabSpec> list,
                   int activeIdx = -1,
                   bool animate = true) {
    const int targetIdx = (activeIdx >= 0) ? activeIdx : std::max(0, m_item->activeIndex());
    m_item->setTabs(std::move(list), targetIdx, animate);
    return *this;
  }
  template <SignalOf<std::vector<kit::TabBar::TabSpec>> S>
  TabBar& tabs(const S& sig, bool animate = true) {
    detail::bindSignal(
        m_item, sig, [animate](kit::TabBar* w, const std::vector<kit::TabBar::TabSpec>& list) {
          const int cur = std::max(0, w->activeIndex());
          w->setTabs(list, cur, animate);
        });
    return *this;
  }

  TabBar& activeIndex(int idx) { m_item->setActiveIndex(idx); return *this; }
  template <SignalOf<int> S>
  TabBar& activeIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::TabBar* w, int idx) { w->setActiveIndex(idx); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  TabBar& bindActiveIndex(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onTabSelected,
        [](kit::TabBar* w, auto cb) { w->setOnTabSelected(std::move(cb)); },
        [](kit::TabBar* w, int idx) { w->setActiveIndex(idx); },
        [](int idx, const QString&) { return idx; });
    return *this;
  }

  TabBar& showAddButton(bool show = true) { m_item->setShowAddButton(show); return *this; }
  TabBar& autoHide(bool on = true) { m_item->setAutoHide(on); return *this; }
  TabBar& externalModel(bool on = true) { m_item->setExternalModel(on); return *this; }

  TabBar& onTabSelected(std::function<void(int, const QString&)> cb) {
    m_onTabSelected.add(std::move(cb));
    m_item->setOnTabSelected(m_onTabSelected);
    return *this;
  }

  TabBar& onTabClosed(std::function<void(int, const QString&)> cb) {
    m_item->setOnTabClosed(std::move(cb));
    return *this;
  }

  TabBar& onAddRequested(std::function<void()> cb) {
    m_item->setOnAddRequested(std::move(cb));
    return *this;
  }

private:
  detail::CallbackSlot<int, const QString&> m_onTabSelected;
};

class NavigationView final : public NodeBuilder<NavigationView, kit::NavigationView> {
public:
  explicit NavigationView(QQuickItem* parent = nullptr)
      : NodeBuilder<NavigationView, kit::NavigationView>(new kit::NavigationView(parent)) {}

  NavigationView& showHeader(bool show = true) { m_item->setShowHeader(show); return *this; }

  NavigationView& push(const QString& id, const QString& titleText, const Child& c) {
    if (c.item) m_item->push(id, titleText, c.item);
    return *this;
  }

  NavigationView& onDepthChanged(std::function<void(int)> cb) {
    m_item->setOnDepthChanged(std::move(cb));
    return *this;
  }
};

class Carousel final : public NodeBuilder<Carousel, kit::Carousel> {
public:
  explicit Carousel(QQuickItem* parent = nullptr)
      : NodeBuilder<Carousel, kit::Carousel>(new kit::Carousel(parent)) {}

  Carousel& page(const Child& c) { detail::addPageToCarousel(m_item, c); return *this; }

  template <typename... Children>
  Carousel& pages(Children&&... kids) {
    (detail::addPageToCarousel(m_item, Child(std::forward<Children>(kids))), ...);
    return *this;
  }

  Carousel& showControls(bool show = true) { m_item->setShowControls(show); return *this; }

  Carousel& currentIndex(int idx) { m_item->setCurrentIndex(idx); return *this; }
  template <SignalOf<int> S>
  Carousel& currentIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Carousel* w, int idx) { w->setCurrentIndex(idx); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  Carousel& bindIndex(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onChanged,
        [](kit::Carousel* w, auto cb) { w->setOnChanged(std::move(cb)); },
        [](kit::Carousel* w, int idx) { w->setCurrentIndex(idx); });
    return *this;
  }

  Carousel& onChanged(std::function<void(int)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->setOnChanged(m_onChanged);
    return *this;
  }

private:
  detail::CallbackSlot<int> m_onChanged;
};

using OverlaySplit = OverlaySplitView;

} // namespace lerp::kit::ui
