// LerpKit Navigation & Multi-View Widgets: BreadcrumbBar, ViewStack, ViewSwitcher, TabBar, NavigationView, Carousel.
#include "lerp/kit/Widgets.hpp"
#include "MotionAndShadow.hpp"

#include <QFont>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

namespace {

class HostItem final : public QQuickItem {
public:
  explicit HostItem(QQuickItem* parent = nullptr) : QQuickItem(parent) {
    setClip(true);
  }
  void setResizeCallback(std::function<void()> cb) { m_onResize = std::move(cb); }

protected:
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override {
    QQuickItem::geometryChange(newGeo, oldGeo);
    if (m_onResize) m_onResize();
  }

private:
  std::function<void()> m_onResize;
};

} // namespace

// BreadcrumbBar
BreadcrumbBar::BreadcrumbBar(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(2.0);
  setPadding(3.0, 6.0);
  setMinHeight(Tokens::ControlSize::Md);
  setBackground(ColorRole::SurfaceLow, Tokens::Radius::Md);
}

void BreadcrumbBar::setCrumbs(const std::vector<Crumb>& crumbs) {
  m_crumbs = crumbs;
  rebuild();
}

void BreadcrumbBar::setOnCrumbClicked(std::function<void(int, const QString&)> cb) { m_onClicked = std::move(cb); }

void BreadcrumbBar::rebuild() {
  clearChildren();
  const int n = static_cast<int>(m_crumbs.size());
  for (int i = 0; i < n; ++i) {
    if (i > 0) {
      auto* sep = new Icon();
      sep->setIcon(IconId::ChevR);
      sep->setSize(12.0);
      sep->setColorRole(ColorRole::TextSubtle);
      addChild(sep, 0.0);
    }
    const auto& c = m_crumbs[i];
    const bool last = (i == n - 1);
    const bool rich = c.onMiddleClick || c.onContextMenu || c.onDrop;
    if (rich) {
      auto* seg = new FlexItem(FlexDirection::Row);
      seg->setAlign(FlexAlign::Center);
      seg->setSpacing(Tokens::Space::Xs);
      seg->setPadding(Tokens::Space::None, Tokens::Space::Sm);
      seg->setFixedHeight(26.0);
      seg->setBackground(ColorRole::Transparent, Tokens::Radius::Sm);
      seg->setHoverRole(ColorRole::HoverOverlay);
      if (c.icon != IconId::None) {
        auto* ic = new Icon();
        ic->setIcon(c.icon);
        ic->setSize(13.0);
        ic->setColorRole(last ? ColorRole::Text : ColorRole::TextMuted);
        seg->addChild(ic, 0.0);
      }
      auto* lbl = new Label();
      lbl->setText(c.label);
      lbl->setFontSize(Tokens::Type::BodySm);
      lbl->setFontWeight(last ? QFont::DemiBold : QFont::Normal);
      lbl->setColorRole(last ? ColorRole::Text : ColorRole::TextMuted);
      seg->addChild(lbl, 0.0);
      const QString id = c.id;
      auto onMid = c.onMiddleClick;
      seg->setOnClickEx([this, i, id, onMid = std::move(onMid)](Qt::KeyboardModifiers, Qt::MouseButton btn) {
        if (btn == Qt::MiddleButton) {
          if (onMid) onMid();
        } else if (btn == Qt::LeftButton && m_onClicked) {
          m_onClicked(i, id);
        }
      });
      if (c.onContextMenu) seg->setOnContextMenu(c.onContextMenu);
      if (c.onDrop) seg->setOnDrop(c.onDrop, c.canAcceptDrop);
      addChild(seg, 0.0);
    } else {
      auto* b = new Button();
      b->setText(c.label);
      if (c.icon != IconId::None) {
        b->setIcon(c.icon);
        b->setIconSize(13.0);
      }
      b->setFontSize(Tokens::Type::BodySm);
      b->setFontWeight(last ? QFont::DemiBold : QFont::Normal);
      b->setVariant(ButtonVariant::Ghost);
      b->setRadius(Tokens::Radius::Sm);
      b->setControlHeight(26.0);
      const QString id = c.id;
      b->setOnClick([this, i, id]() {
        if (m_onClicked) m_onClicked(i, id);
      });
      addChild(b, 0.0);
    }
  }
}

// ViewStack & ViewSwitcher
ViewStack::ViewStack(QQuickItem* parent) : QQuickItem(parent) { setClip(true); }

void ViewStack::addPage(const QString& id, const QString& title, IconId icon, QQuickItem* page) {
  if (!page) return;
  page->setParentItem(this);
  if (!page->parent()) page->setParent(this);
  m_pages.push_back(PageInfo{id, title, icon, page, 0, false});
  if (m_currentIndex < 0) m_currentIndex = 0;
  layoutPages();
  emit pagesChanged();
}

void ViewStack::setVisibleChildName(const QString& id) {
  for (int i = 0; i < static_cast<int>(m_pages.size()); ++i) {
    if (m_pages[i].id == id) { setVisibleChildIndex(i); return; }
  }
}

void ViewStack::setVisibleChildIndex(int index) {
  if (index < 0 || index >= static_cast<int>(m_pages.size()) || m_currentIndex == index) return;
  m_currentIndex = index;
  layoutPages();
  if (isVisible() && window() && m_currentIndex >= 0) {
    if (QQuickItem* page = m_pages[m_currentIndex].item.data()) {
      QPointer<QQuickItem> safePage(page);
      page->setOpacity(0.0);
      page->setY(6.0);
      detail::animateScalar(this, "vs_fade", 0.0, 1.0, 150, QEasingCurve::OutCubic,
                            [safePage](qreal t) {
                              if (!safePage) return;
                              safePage->setOpacity(t);
                              safePage->setY((1.0 - t) * 6.0);
                            });
    }
  }
  emit currentChanged(m_currentIndex);
  if (m_onChanged) m_onChanged(m_pages[m_currentIndex].id, m_currentIndex);
}

QString ViewStack::visibleChildName() const {
  if (m_currentIndex < 0 || m_currentIndex >= static_cast<int>(m_pages.size())) return {};
  return m_pages[m_currentIndex].id;
}

void ViewStack::setBadgeCount(const QString& id, int count) {
  for (auto& p : m_pages) {
    if (p.id == id) { p.badgeCount = std::max(0, count); emit pagesChanged(); return; }
  }
}

void ViewStack::setNeedsAttention(const QString& id, bool needsAttention) {
  for (auto& p : m_pages) {
    if (p.id == id) { p.needsAttention = needsAttention; emit pagesChanged(); return; }
  }
}

void ViewStack::setOnChanged(std::function<void(const QString&, int)> cb) { m_onChanged = std::move(cb); }

void ViewStack::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutPages();
}

void ViewStack::layoutPages() {
  for (int i = 0; i < static_cast<int>(m_pages.size()); ++i) {
    auto* item = m_pages[i].item.data();
    if (!item) continue;
    const bool active = (i == m_currentIndex);
    item->setVisible(active);
    if (active) {
      item->setPosition(QPointF(0.0, 0.0));
      item->setSize(QSizeF(width(), height()));
      if (auto* flex = qobject_cast<FlexItem*>(item)) flex->relayout(false);
    }
  }
}

ViewSwitcher::ViewSwitcher(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(4.0);
  setPadding(2.0, 2.0);
  connect(&Theme::instance(), &Theme::changed, this, &ViewSwitcher::syncActiveState);
}

void ViewSwitcher::setStack(ViewStack* stack) {
  if (m_stack) disconnect(m_stack, nullptr, this, nullptr);
  m_stack = stack;
  if (m_stack) {
    connect(m_stack, &ViewStack::pagesChanged, this, &ViewSwitcher::rebuildButtons);
    connect(m_stack, &ViewStack::currentChanged, this, &ViewSwitcher::syncActiveState);
  }
  rebuildButtons();
}

void ViewSwitcher::setStyle(ViewSwitcherStyle style) {
  if (m_style == style) return;
  m_style = style;
  rebuildButtons();
}

void ViewSwitcher::rebuildButtons() {
  clearChildren();
  m_buttons.clear();
  m_icons.clear();
  m_labels.clear();
  if (!m_stack) return;

  const auto& pages = m_stack->pages();
  const bool narrow = (m_style == ViewSwitcherStyle::Narrow);
  for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
    const auto& p = pages[i];
    auto* btn = new FlexItem(narrow ? FlexDirection::Column : FlexDirection::Row);
    btn->setAlign(FlexAlign::Center);
    btn->setJustify(FlexJustify::Center);
    btn->setSpacing(narrow ? 2.0 : 6.0);
    btn->setPadding(narrow ? 4.0 : 5.0, narrow ? 10.0 : 12.0);
    btn->setMinHeight(narrow ? 42.0 : 28.0);
    btn->setRadius(Tokens::Radius::Md);
    btn->setHoverRole(ColorRole::HoverOverlay);
    btn->setOnClick([this, i]() { if (m_stack) m_stack->setVisibleChildIndex(i); });

    Icon* ic = nullptr;
    if (p.icon != IconId::None) {
      ic = new Icon();
      ic->setIcon(p.icon);
      ic->setSize(narrow ? 15.0 : 14.0);
      btn->addChild(ic, 0.0);
    }

    auto* lbl = new Label();
    lbl->setText(p.title);
    lbl->setFontSize(narrow ? Tokens::Type::Micro : Tokens::Type::BodySm);
    lbl->setFontWeight(QFont::Medium);
    btn->addChild(lbl, 0.0);

    if (p.badgeCount > 0) {
      auto badge = makeBadge(QString::number(p.badgeCount), ColorRole::Accent, ColorRole::AccentText, Tokens::Radius::Pill);
      btn->addChild(badge.root, 0.0);
    } else if (p.needsAttention) {
      auto* dot = new FlexItem(FlexDirection::Row);
      dot->setFixedWidth(7.0);
      dot->setFixedHeight(7.0);
      dot->setBackground(ColorRole::Accent, Tokens::Radius::Pill);
      btn->addChild(dot, 0.0);
    }

    addChild(btn, narrow ? 1.0 : 0.0);
    m_buttons.push_back(btn);
    m_icons.push_back(ic);
    m_labels.push_back(lbl);
  }
  syncActiveState();
}

void ViewSwitcher::syncActiveState() {
  if (!m_stack) return;
  const int cur = m_stack->visibleChildIndex();
  for (int i = 0; i < static_cast<int>(m_buttons.size()); ++i) {
    const bool active = (i == cur);
    m_buttons[i]->setBackgroundRole(active ? ColorRole::SurfaceActive : ColorRole::Transparent);
    if (m_icons[i]) m_icons[i]->setColorRole(active ? ColorRole::Text : ColorRole::TextMuted);
    if (m_labels[i]) m_labels[i]->setColorRole(active ? ColorRole::Text : ColorRole::TextMuted);
  }
}

// TabBar
TabBar::TabBar(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(Tokens::Space::Sm);
  setPadding(Tokens::Space::Xs, Tokens::Space::Md);
  setFixedHeight(44.0);
  setBackground(ColorRole::Transparent, Tokens::Radius::None);

  m_track = new FlexItem(FlexDirection::Row);
  m_track->setAlign(FlexAlign::Center);
  m_track->setPadding(3.0, 3.0);
  m_track->setSpacing(0.0);
  m_track->setFixedHeight(36.0);
  m_track->setCornerCurve(CornerCurve::Circular);
  addChild(m_track, 1.0);

  // Gliding active tab capsule behind equal-width tab cells.
  m_activePill = new FlexItem(FlexDirection::Row, m_track);
  m_activePill->setZ(0);
  m_activePill->setCornerCurve(CornerCurve::Circular);
  m_activePill->setVisible(false);
  connect(m_track, &QQuickItem::widthChanged, this, [this]() {
    if (m_track && m_track->width() > 4.0) {
      m_track->relayout(true);
      positionActivePill(false);
    }
  });

  m_addBtn = new FlexItem(FlexDirection::Row);
  m_addBtn->setAlign(FlexAlign::Center);
  m_addBtn->setJustify(FlexJustify::Center);
  m_addBtn->setFixedWidth(36.0);
  m_addBtn->setFixedHeight(36.0);
  m_addBtn->setCornerCurve(CornerCurve::Circular);
  auto* addIc = new Icon();
  addIc->setIcon(IconId::Plus);
  addIc->setSize(15.0);
  addIc->setColorRole(ColorRole::TextMuted);
  m_addBtn->addChild(addIc, 0.0);
  m_addBtn->setOnClick([this]() { if (m_onAdd) m_onAdd(); });
  addChild(m_addBtn, 0.0);

  syncTrackTheme();
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    syncTrackTheme();
    rebuildTabs(false);
  });
  detail::watchWindowActive(this, [this](bool active) {
    const qreal op = active ? 1.0 : 0.62;
    detail::animateItemOpacity(m_track, "tb_active", op, 140);
    detail::animateItemOpacity(m_addBtn, "tb_active", op, 140);
  });
}

void TabBar::syncTrackTheme() {
  const bool dark = Theme::instance().isDark();
  const ColorRole trackRole = dark ? ColorRole::Surface : ColorRole::SurfaceLow;
  const ColorRole activeRole = dark ? ColorRole::SurfaceHigh : ColorRole::Surface;
  if (m_track) {
    m_track->setBackground(trackRole, Tokens::Radius::Pill);
    m_track->setCornerCurve(CornerCurve::Circular);
  }
  if (m_activePill) {
    m_activePill->setBackground(activeRole, Tokens::Radius::Pill);
    m_activePill->setCornerCurve(CornerCurve::Circular);
  }
  if (m_addBtn) {
    m_addBtn->setBackground(trackRole, Tokens::Radius::Pill);
    m_addBtn->setCornerCurve(CornerCurve::Circular);
    m_addBtn->setHoverRole(dark ? ColorRole::SurfaceHigh : ColorRole::SurfaceHighest);
  }
}

void TabBar::positionActivePill(bool animate) {
  if (!m_activePill || !m_track) return;
  if (m_activeIndex < 0 || m_activeIndex >= static_cast<int>(m_tabPills.size()) || m_tabs.empty() ||
      (m_autoHide && m_tabs.size() <= 1)) {
    m_activePill->setVisible(false);
    return;
  }
  FlexItem* target = m_tabPills[static_cast<std::size_t>(m_activeIndex)];
  if (!target) return;
  const qreal tx = target->x();
  const qreal tw = target->width();
  if (tw <= 1.0) return;

  const bool dark = Theme::instance().isDark();
  m_activePill->setBackground(dark ? ColorRole::SurfaceHigh : ColorRole::Surface, Tokens::Radius::Pill);
  m_activePill->setCornerCurve(CornerCurve::Circular);

  const bool hadPrev = m_pillInitialized && m_activePill->isVisible() && m_activePill->width() > 1.0;
  m_activePill->setVisible(true);
  m_activePill->setY(3.0);
  m_activePill->setHeight(30.0);

  if (!animate || !hadPrev || !isVisible() || window() == nullptr) {
    Motion::stop(m_activePill, "tab_pill_glide");
    m_activePill->setX(tx);
    m_activePill->setWidth(tw);
    m_activePill->relayout(true);
    m_pillInitialized = true;
    return;
  }

  const qreal fx = m_activePill->x();
  const qreal fw = m_activePill->width();
  if (std::abs(fx - tx) < 0.5 && std::abs(fw - tw) < 0.5) {
    m_activePill->setX(tx);
    m_activePill->setWidth(tw);
    m_activePill->relayout(true);
    return;
  }

  QPointer<FlexItem> pill(m_activePill);
  Motion::animateScalar(
      m_activePill, "tab_pill_glide", 0.0, 1.0, 185, QEasingCurve::OutCubic,
      [pill, fx, tx, fw, tw](qreal t) {
        if (!pill) return;
        pill->setX(fx + (tx - fx) * t);
        pill->setWidth(fw + (tw - fw) * t);
        pill->relayout(true);
      });
}

int TabBar::addTab(const TabSpec& spec, bool activate) {
  m_tabs.push_back(spec);
  const int idx = static_cast<int>(m_tabs.size()) - 1;
  if (activate || m_activeIndex < 0) m_activeIndex = idx;
  rebuildTabs(true);
  return idx;
}

void TabBar::removeTab(int index) {
  if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
  const QString id = m_tabs[static_cast<std::size_t>(index)].id;
  m_tabs.erase(m_tabs.begin() + index);
  if (m_tabs.empty()) m_activeIndex = -1;
  else if (m_activeIndex >= static_cast<int>(m_tabs.size())) m_activeIndex = static_cast<int>(m_tabs.size()) - 1;
  rebuildTabs(true);
  if (m_onClosed) m_onClosed(index, id);
  if (m_activeIndex >= 0 && m_onSelected) m_onSelected(m_activeIndex, m_tabs[static_cast<std::size_t>(m_activeIndex)].id);
}

void TabBar::setTabs(std::vector<TabSpec> tabs, int activeIndex, bool animate) {
  m_tabs = std::move(tabs);
  if (m_tabs.empty()) {
    m_activeIndex = -1;
  } else {
    m_activeIndex = std::clamp(activeIndex, 0, static_cast<int>(m_tabs.size()) - 1);
  }
  rebuildTabs(animate);
}

void TabBar::setActiveIndex(int index) {
  if (index < 0 || index >= static_cast<int>(m_tabs.size()) || index == m_activeIndex) return;
  m_activeIndex = index;
  rebuildTabs(true);
  if (m_onSelected) m_onSelected(m_activeIndex, m_tabs[static_cast<std::size_t>(m_activeIndex)].id);
}

void TabBar::setTabTitle(int index, const QString& title) {
  if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
  m_tabs[static_cast<std::size_t>(index)].title = title;
  rebuildTabs(false);
}

void TabBar::setTabModified(int index, bool modified) {
  if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
  m_tabs[static_cast<std::size_t>(index)].modified = modified;
  rebuildTabs(false);
}

void TabBar::setShowAddButton(bool show) {
  m_showAdd = show;
  if (m_addBtn) m_addBtn->setVisibleInLayout(show);
}

void TabBar::setAutoHide(bool autoHide) {
  if (m_autoHide == autoHide) return;
  m_autoHide = autoHide;
  if (m_autoHide && m_tabs.size() <= 1) {
    m_tabPills.clear();
    m_pillInitialized = false;
    if (m_activePill) m_activePill->setVisible(false);
    if (m_track) m_track->clearChildren();
    setVisibleInLayout(false);
  } else {
    rebuildTabs(false);
  }
}

void TabBar::setExternalModel(bool external) { m_externalModel = external; }
void TabBar::setOnTabSelected(std::function<void(int, const QString&)> cb) { m_onSelected = std::move(cb); }
void TabBar::setOnTabClosed(std::function<void(int, const QString&)> cb) { m_onClosed = std::move(cb); }
void TabBar::setOnAddRequested(std::function<void()> cb) { m_onAdd = std::move(cb); }

void TabBar::rebuildTabs(bool animate) {
  const int prevCount = m_lastTabCount;
  const int curCount = static_cast<int>(m_tabs.size());
  const bool showTabs = !m_autoHide || (curCount > 1);
  const bool wasShown = !m_autoHide || (prevCount > 1);
  m_lastTabCount = curCount;

  if (!showTabs) {
    m_tabPills.clear();
    m_pillInitialized = false;
    if (m_activePill) m_activePill->setVisible(false);
    if (wasShown && animate && window() != nullptr) {
      QPointer<TabBar> self(this);
      Motion::revealHeight(this, false, 44.0, 180, [self]() {
        if (self && self->m_autoHide && self->m_tabs.size() <= 1 && self->m_track) {
          self->m_track->clearChildren();
        }
      });
    } else {
      if (m_track) m_track->clearChildren();
      setVisibleInLayout(false);
    }
    return;
  }

  syncTrackTheme();
  m_track->clearChildren();
  m_tabPills.clear();

  for (int i = 0; i < curCount; ++i) {
    const auto& t = m_tabs[static_cast<std::size_t>(i)];
    const bool active = (i == m_activeIndex);

    if (i > 0 && !active && (i - 1 != m_activeIndex)) {
      auto* sep = new FlexItem(FlexDirection::Column);
      sep->setZ(2);
      sep->setFixedWidth(1.0);
      sep->setFixedHeight(16.0);
      sep->setBackgroundRole(ColorRole::Border);
      m_track->addChild(sep, 0.0);
    }

    auto* pill = new FlexItem(FlexDirection::Row);
    pill->setZ(2);
    pill->setBackground(ColorRole::Transparent, Tokens::Radius::Pill);
    pill->setCornerCurve(CornerCurve::Circular);
    pill->setHoverRole(active ? ColorRole::Transparent : ColorRole::HoverOverlay);
    pill->setPadding(Tokens::Space::None, Tokens::Space::Sm);
    pill->setSpacing(Tokens::Space::Xs);
    pill->setAlign(FlexAlign::Center);
    pill->setFixedHeight(30.0);
    pill->setOnClickEx([this, i](Qt::KeyboardModifiers, Qt::MouseButton btn) {
      if (i < 0 || i >= static_cast<int>(m_tabs.size())) return;
      if (btn == Qt::MiddleButton && m_tabs[static_cast<std::size_t>(i)].closable) {
        if (m_externalModel) {
          if (m_onClosed) m_onClosed(i, m_tabs[static_cast<std::size_t>(i)].id);
        } else {
          removeTab(i);
        }
      } else if (btn == Qt::LeftButton) {
        if (m_externalModel) {
          if (m_onSelected) m_onSelected(i, m_tabs[static_cast<std::size_t>(i)].id);
        } else {
          setActiveIndex(i);
        }
      }
    });
    if (t.onContextMenu) {
      pill->setOnContextMenu(t.onContextMenu);
    }
    if (t.onDrop) {
      pill->setOnDrop(t.onDrop, t.canAcceptDrop);
    }

    // Left 20dp slot balances the 20dp close button so titles stay dead-center,
    // and hosts the modified accent dot or optional tab icon with zero horizontal shift.
    if (t.closable || t.modified || t.icon != IconId::None) {
      auto* leftSlot = new FlexItem(FlexDirection::Row);
      leftSlot->setAlign(FlexAlign::Center);
      leftSlot->setJustify(FlexJustify::Center);
      leftSlot->setSpacing(Tokens::Space::Xs);
      leftSlot->setFixedWidth((t.modified && t.icon != IconId::None) ? 26.0 : 20.0);
      if (t.modified) {
        auto* dot = new FlexItem(FlexDirection::Row);
        dot->setFixedWidth(6.0);
        dot->setFixedHeight(6.0);
        dot->setBackground(ColorRole::Accent, Tokens::Radius::Pill);
        dot->setCornerCurve(CornerCurve::Circular);
        leftSlot->addChild(dot, 0.0);
      }
      if (t.icon != IconId::None) {
        auto* ic = new Icon();
        ic->setIcon(t.icon);
        ic->setSize(13.0);
        ic->setColorRole(active ? ColorRole::Text : ColorRole::TextMuted);
        leftSlot->addChild(ic, 0.0);
      }
      pill->addChild(leftSlot, 0.0);
    }

    auto* lbl = new Label();
    lbl->setText(t.title);
    lbl->setFontSize(Tokens::Type::BodySm);
    lbl->setFontWeight(active ? QFont::Medium : QFont::Normal);
    lbl->setColorRole(active ? ColorRole::Text : ColorRole::TextMuted);
    lbl->setTextAlign(TextAlign::Center);
    lbl->setElide(TextElide::Right);
    pill->addChild(lbl, 1.0);

    if (t.closable) {
      auto* closeBtn = makeIconButton(IconId::X, [this, i]() {
        if (i < 0 || i >= static_cast<int>(m_tabs.size())) return;
        if (m_externalModel) {
          if (m_onClosed) m_onClosed(i, m_tabs[static_cast<std::size_t>(i)].id);
        } else {
          removeTab(i);
        }
      }, 20.0, 12.0, ButtonVariant::Ghost, true);
      pill->addChild(closeBtn, 0.0);
    } else if (t.modified || t.icon != IconId::None) {
      auto* balRight = new Spacer();
      balRight->setImplicitWidth(20.0);
      pill->addChild(balRight, 0.0);
    }

    m_track->addChild(pill, 1.0);
    m_tabPills.push_back(pill);

    if (animate && curCount > prevCount && i == curCount - 1 && wasShown && window() != nullptr) {
      Motion::fadeIn(pill, 160, 0.96);
    }
  }

  if (m_autoHide && !wasShown) {
    if (animate && window() != nullptr) {
      QPointer<TabBar> self(this);
      Motion::revealHeight(this, true, 44.0, 200, [self]() {
        if (!self) return;
        if (self->m_track) self->m_track->relayout(true);
        self->positionActivePill(false);
      });
    } else {
      setVisibleInLayout(true);
      setFixedHeight(44.0);
    }
  } else {
    setVisibleInLayout(true);
  }

  if (width() > 4.0) {
    relayout(true);
    m_track->relayout(true);
  }
  positionActivePill(animate && wasShown);
}

// NavigationView
NavigationView::NavigationView(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  m_navBar = new FlexItem(FlexDirection::Row);
  m_navBar->setAlign(FlexAlign::Center);
  m_navBar->setSpacing(Tokens::Space::Sm);
  m_navBar->setPadding(6.0, Tokens::Space::Md);
  m_navBar->setMinHeight(40.0);
  m_navBar->setBackground(ColorRole::SurfaceLow, 0.0);

  m_backBtn = new Button();
  m_backBtn->setIcon(IconId::ChevL);
  m_backBtn->setIconSize(14.0);
  m_backBtn->setFontSize(Tokens::Type::Label);
  m_backBtn->setVariant(ButtonVariant::Subtle);
  m_backBtn->setRadius(Tokens::Radius::Md);
  m_backBtn->setControlHeight(26.0);
  m_backBtn->setVisibleInLayout(false);
  m_backBtn->setOnClick([this]() { pop(); });
  m_navBar->addChild(m_backBtn, 0.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::Body);
  m_titleLbl->setFontWeight(QFont::DemiBold);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_navBar->addChild(m_titleLbl, 1.0);

  m_trailLbl = new Label();
  m_trailLbl->setFontSize(Tokens::Type::Caption);
  m_trailLbl->setColorRole(ColorRole::TextSubtle);
  m_navBar->addChild(m_trailLbl, 0.0);
  addChild(m_navBar, 0.0);

  m_navDiv = new Divider(false);
  addChild(m_navDiv, 0.0);

  auto* host = new HostItem();
  host->setResizeCallback([this]() { syncVisible(); });
  m_host = host;
  addChild(m_host, 1.0);
}

void NavigationView::push(const QString& id, const QString& title, QQuickItem* page) {
  if (!page) return;
  const bool shouldAnim = !m_stack.empty() && isVisible() && window() != nullptr;
  page->setParentItem(m_host);
  if (!page->parent()) page->setParent(m_host);
  m_stack.push_back(Entry{id, title, page});
  syncVisible();
  if (shouldAnim) {
    QPointer<QQuickItem> safePage(page);
    page->setX(28.0);
    page->setOpacity(0.0);
    detail::animateScalar(this, "nav_slide", 0.0, 1.0, 210, QEasingCurve::OutCubic,
                          [safePage](qreal t) {
                            if (!safePage) return;
                            safePage->setX((1.0 - t) * 28.0);
                            safePage->setOpacity(t);
                          });
  }
  if (m_onDepthChanged) m_onDepthChanged(depth());
}

bool NavigationView::pop() {
  if (m_stack.size() <= 1) return false;
  Entry top = std::move(m_stack.back());
  m_stack.pop_back();
  if (top.page) {
    top.page->setVisible(false);
    top.page->setParentItem(nullptr);
    top.page->deleteLater();
  }
  syncVisible();
  if (isVisible() && window() && !m_stack.empty()) {
    if (QQuickItem* prev = m_stack.back().page.data()) {
      QPointer<QQuickItem> safePrev(prev);
      prev->setX(-22.0);
      prev->setOpacity(0.0);
      detail::animateScalar(this, "nav_slide", 0.0, 1.0, 200, QEasingCurve::OutCubic,
                            [safePrev](qreal t) {
                              if (!safePrev) return;
                              safePrev->setX(-(1.0 - t) * 22.0);
                              safePrev->setOpacity(t);
                            });
    }
  }
  if (m_onDepthChanged) m_onDepthChanged(depth());
  return true;
}

void NavigationView::popToRoot() {
  bool changed = false;
  while (m_stack.size() > 1) {
    Entry top = std::move(m_stack.back());
    m_stack.pop_back();
    if (top.page) {
      top.page->setVisible(false);
      top.page->setParentItem(nullptr);
      top.page->deleteLater();
    }
    changed = true;
  }
  if (changed) {
    syncVisible();
    if (m_onDepthChanged) m_onDepthChanged(depth());
  }
}

void NavigationView::setShowHeader(bool show) {
  m_showHeader = show;
  m_navBar->setVisibleInLayout(show);
  m_navDiv->setVisible(show);
  markLayoutDirty();
}
QString NavigationView::currentTitle() const { return m_stack.empty() ? QString() : m_stack.back().title; }
QString NavigationView::currentId() const { return m_stack.empty() ? QString() : m_stack.back().id; }
void NavigationView::setOnDepthChanged(std::function<void(int)> cb) { m_onDepthChanged = std::move(cb); }

void NavigationView::syncVisible() {
  const int n = static_cast<int>(m_stack.size());
  for (int i = 0; i < n; ++i) {
    auto* p = m_stack[i].page.data();
    if (!p) continue;
    const bool top = (i == n - 1);
    p->setVisible(top);
    if (top) {
      p->setPosition(QPointF(0.0, 0.0));
      p->setSize(QSizeF(m_host->width(), m_host->height()));
      if (auto* flex = qobject_cast<FlexItem*>(p)) flex->relayout(false);
    }
  }
  m_backBtn->setVisibleInLayout(n > 1);
  if (n > 1) m_backBtn->setText(m_stack[n - 2].title);
  m_titleLbl->setText(n > 0 ? m_stack.back().title : QString());
  QStringList trail;
  for (const auto& e : m_stack) trail.append(e.title);
  m_trailLbl->setText(n > 1 ? trail.join(QStringLiteral(" / ")) : QString());
}


// Carousel
Carousel::Carousel(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  setSpacing(Tokens::Space::Sm);

  auto* stage = new HostItem();
  stage->setResizeCallback([this]() { syncPages(); });
  m_stage = stage;
  addChild(m_stage, 1.0);

  m_footer = new FlexItem(FlexDirection::Row);
  m_footer->setAlign(FlexAlign::Center);
  m_footer->setJustify(FlexJustify::Center);
  m_footer->setSpacing(Tokens::Space::Md);

  m_prevBtn = makeIconButton(IconId::ChevL, [this]() { previous(); }, 26.0, 14.0, ButtonVariant::Ghost, true);
  m_footer->addChild(m_prevBtn, 0.0);

  m_dotsRow = new FlexItem(FlexDirection::Row);
  m_dotsRow->setAlign(FlexAlign::Center);
  m_dotsRow->setSpacing(6.0);
  m_footer->addChild(m_dotsRow, 0.0);

  m_nextBtn = makeIconButton(IconId::ChevR, [this]() { next(); }, 26.0, 14.0, ButtonVariant::Ghost, true);
  m_footer->addChild(m_nextBtn, 0.0);
  addChild(m_footer, 0.0);
}

void Carousel::addPage(QQuickItem* page) {
  if (!page) return;
  page->setParentItem(m_stage);
  if (!page->parent()) page->setParent(m_stage);
  m_pages.push_back(page);
  syncPages();
}

void Carousel::setCurrentIndex(int index) {
  if (m_pages.empty()) return;
  const int clamped = std::clamp(index, 0, static_cast<int>(m_pages.size()) - 1);
  if (clamped == m_current) return;
  const int dir = (clamped > m_current) ? 1 : -1;
  m_current = clamped;
  syncPages();
  if (isVisible() && window()) {
    if (QQuickItem* active = m_pages[m_current].data()) {
      QPointer<QQuickItem> safePage(active);
      const qreal offset = dir * 32.0;
      active->setX(offset);
      active->setOpacity(0.0);
      detail::animateScalar(this, "car_slide", 0.0, 1.0, 210, QEasingCurve::OutCubic,
                            [safePage, offset](qreal t) {
                              if (!safePage) return;
                              safePage->setX(offset * (1.0 - t));
                              safePage->setOpacity(t);
                            });
    }
  }
  if (m_onChanged) m_onChanged(m_current);
}

void Carousel::next() { setCurrentIndex(m_current + 1); }
void Carousel::previous() { setCurrentIndex(m_current - 1); }
void Carousel::setShowControls(bool show) { m_showControls = show; m_footer->setVisibleInLayout(show && m_pages.size() > 1); }
void Carousel::setOnChanged(std::function<void(int)> cb) { m_onChanged = std::move(cb); }

void Carousel::syncPages() {
  const int n = static_cast<int>(m_pages.size());
  for (int i = 0; i < n; ++i) {
    auto* p = m_pages[i].data();
    if (!p) continue;
    const bool active = (i == m_current);
    p->setVisible(active);
    if (active) {
      p->setPosition(QPointF(0.0, 0.0));
      p->setSize(QSizeF(m_stage->width(), m_stage->height()));
      if (auto* f = qobject_cast<FlexItem*>(p)) f->relayout(false);
    }
  }
  m_footer->setVisibleInLayout(m_showControls && n > 1);
  m_prevBtn->setEnabled(m_current > 0);
  m_nextBtn->setEnabled(m_current < n - 1);

  m_dotsRow->clearChildren();
  for (int i = 0; i < n; ++i) {
    const bool active = (i == m_current);
    auto* dot = new FlexItem(FlexDirection::Row);
    dot->setFixedWidth(active ? 16.0 : 6.0);
    dot->setFixedHeight(6.0);
    dot->setBackground(active ? ColorRole::Text : ColorRole::SurfaceHighest, Tokens::Radius::Pill);
    dot->setOnClick([this, i]() { setCurrentIndex(i); });
    m_dotsRow->addChild(dot, 0.0);
  }
}


} // namespace lerp::kit
