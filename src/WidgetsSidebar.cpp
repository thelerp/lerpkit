// LerpKit Sidebar & Responsive Split Layout: Sidebar, OverlaySplitView.
#include "lerp/kit/Widgets.hpp"
#include "MotionAndShadow.hpp"
#include "WidgetsInternal.hpp"

#include <QColor>
#include <QFont>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

using detail::itemDpr;
using detail::snapPhys;

// Sidebar
Sidebar::Sidebar(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  syncBackground();

  m_headerSlot = new FlexItem(FlexDirection::Column);
  m_headerSlot->setVisibleInLayout(false);
  addChild(m_headerSlot, 0.0);

  m_scroll = new ScrollView();
  m_scroll->setContentPadding(8.0, 10.0);
  m_scroll->setContentSpacing(2.0);
  addChild(m_scroll, 1.0);
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    syncBackground();
    syncSelection();
  });
  detail::watchWindowActive(this, [this](bool) {
    syncBackground();
    syncSelection();
    syncActiveChrome();
  });
}

void Sidebar::setFrosted(bool frosted) {
  if (m_frosted == frosted) return;
  m_frosted = frosted;
  syncBackground();
}

void Sidebar::setSelectionStyle(SidebarSelectionStyle style) {
  if (m_selectionStyle == style) return;
  m_selectionStyle = style;
  syncSelection();
}

void Sidebar::syncBackground() {
  const bool winActive = detail::isItemWindowActive(this);
  const bool useGlass = m_frosted && winActive;
  const bool canAnim = isVisible() && window() != nullptr;
  if (useGlass) {
    if (canAnim) animateCustomBackground(sidebarGlassColor(), 145);
    else setCustomBackground(sidebarGlassColor(), Tokens::Radius::None);
  } else {
    if (canAnim) animateBackgroundRole(ColorRole::SidebarBg, 145);
    else setBackground(ColorRole::SidebarBg, Tokens::Radius::None);
  }
}

void Sidebar::syncActiveChrome() {
  const bool winActive = detail::isItemWindowActive(this);
  detail::animateItemOpacity(m_headerSlot, "sb_hdr_active", winActive ? 1.0 : 0.62, 140);
  detail::animateItemOpacity(m_scroll, "sb_list_active", winActive ? 1.0 : 0.72, 140);
}

void Sidebar::setHeader(QQuickItem* header) {
  m_headerSlot->clearChildren();
  if (header) m_headerSlot->addChild(header, 0.0);
  m_headerSlot->setVisibleInLayout(header != nullptr);
  markLayoutDirty();
}

FlexItem* Sidebar::setTitleHeader(Window* win, const QString& title, QQuickItem* trailing) {
  auto* hdr = new FlexItem(FlexDirection::Row);
  hdr->setFixedHeight(Tokens::ControlSize::Header);
  hdr->setPadding(Tokens::Space::None, Tokens::Space::Md);
  hdr->setSpacing(Tokens::Space::Sm);
  hdr->setAlign(FlexAlign::Center);

  // Align left edge of the app title cleanly with the 20dp sidebar item rail
  // (m_scroll 10dp + row 10dp = 20dp) and well clear of the top-left window radius.
  auto* leadPad = new Spacer();
  leadPad->setImplicitWidth(0.0); // 12dp pad + 8dp FlexItem spacing = exact 20dp left rail!
  hdr->addChild(leadPad, 0.0);

  auto* lbl = new Label();
  lbl->setText(title);
  lbl->setFontSize(Tokens::Type::TitleLg);
  lbl->setFontWeight(QFont::Bold);
  lbl->setOpticalSize(48.0f);
  lbl->setLetterSpacing(-0.45);
  lbl->setColorRole(ColorRole::Text);
  lbl->setElide(TextElide::Right);
  hdr->addChild(lbl, 1.0);

  if (trailing) hdr->addChild(trailing, 0.0);
  if (win) win->attachDragArea(hdr);
  setHeader(hdr);
  return hdr;
}

void Sidebar::addSection(const QString& title) {
  if (title.trimmed().isEmpty()) {
    if (m_rows.empty()) return;
    auto* sepWrap = new FlexItem(FlexDirection::Row);
    sepWrap->setPadding(6.0, 10.0);
    auto* sep = new Divider(false);
    sep->setOpacity(Tokens::Opacity::MutedSep);
    sepWrap->addChild(sep, 1.0);
    m_scroll->content()->addChild(sepWrap, 0.0);
    return;
  }
  if (!m_rows.empty()) {
    auto* topGap = new Spacer();
    topGap->setImplicitHeight(10.0);
    m_scroll->content()->addChild(topGap, 0.0);
  }
  auto* wrap = new FlexItem(FlexDirection::Row);
  wrap->setPadding(2.0, 10.0);
  auto* lbl = new Label();
  lbl->setText(title.toUpper());
  lbl->setFontSize(Tokens::Type::Micro);
  lbl->setFontWeight(QFont::DemiBold);
  lbl->setColorRole(ColorRole::TextSubtle);
  wrap->addChild(lbl, 1.0);
  m_scroll->content()->addChild(wrap, 0.0);
}

void Sidebar::addItem(const ItemSpec& spec) {
  auto* row = new FlexItem(FlexDirection::Row);
  row->setAlign(FlexAlign::Center);
  row->setSpacing(10.0);
  row->setPadding(6.0, 10.0);
  row->setMinHeight(Tokens::ControlSize::RowCompact);
  row->setRadius(Tokens::Radius::concentric(Tokens::Radius::Window, Tokens::Space::Md));
  row->setHoverRole(ColorRole::HoverOverlay);

  Icon* ic = nullptr;
  if (spec.icon != IconId::None) {
    ic = new Icon();
    ic->setIcon(spec.icon);
    ic->setSize(17.0);
    row->addChild(ic, 0.0);
  }

  auto* lbl = new Label();
  lbl->setText(spec.label);
  lbl->setFontSize(Tokens::Type::Body);
  lbl->setFontWeight(QFont::Normal);
  lbl->setElide(TextElide::Right);
  row->addChild(lbl, 1.0);

  auto* badge = new Label();
  badge->setText(spec.badge);
  badge->setFontSize(Tokens::Type::Caption);
  badge->setColorRole(ColorRole::TextSubtle);
  badge->setVisibleInLayout(!spec.badge.isEmpty());
  row->addChild(badge, 0.0);

  QPointer<Button> trailingBtn;
  if (spec.trailing) {
    trailingBtn = qobject_cast<Button*>(spec.trailing);
    row->addChild(spec.trailing, 0.0);
  }

  const QString id = spec.id;
  if (spec.onClick || spec.onMiddleClick) {
    auto onClick = spec.onClick;
    auto onMid = spec.onMiddleClick;
    row->setOnClickEx([this, id, onClick = std::move(onClick), onMid = std::move(onMid)](
                          Qt::KeyboardModifiers, Qt::MouseButton btn) {
      if (btn == Qt::MiddleButton) {
        if (onMid) onMid();
        return;
      }
      if (btn != Qt::LeftButton) return;
      if (onClick) onClick();
      else setSelectedId(id);
    });
  } else {
    row->setOnClick([this, id]() { setSelectedId(id); });
  }
  if (spec.onContextMenu) row->setOnContextMenu(spec.onContextMenu);
  if (spec.onDrop) row->setOnDrop(spec.onDrop, spec.canAcceptDrop);

  m_scroll->content()->addChild(row, 0.0);
  m_rows.push_back(RowRefs{id, row, ic, lbl, badge, trailingBtn});

  if (m_selectedId.isEmpty() && !id.isEmpty() && !spec.onClick) m_selectedId = id;
  syncSelection();
}

void Sidebar::setSelectedId(const QString& id, bool notify) {
  const bool changed = (m_selectedId != id);
  m_selectedId = id;
  syncSelection();
  if (notify && changed && m_onSelected) m_onSelected(m_selectedId);
}

void Sidebar::setItemBadge(const QString& id, const QString& badge) {
  for (auto& r : m_rows) {
    if (r.id == id && r.badge) {
      r.badge->setText(badge);
      r.badge->setVisibleInLayout(!badge.isEmpty());
      return;
    }
  }
}

void Sidebar::setOnSelected(std::function<void(const QString&)> cb) { m_onSelected = std::move(cb); }

void Sidebar::syncContentGeometry() {
  if (m_scroll) m_scroll->syncContentGeometry();
}

void Sidebar::clear() {
  m_scroll->content()->clearChildren();
  m_rows.clear();
  m_selectedId.clear();
}

void Sidebar::syncSelection() {
  const bool canAnim = isVisible() && window() != nullptr;
  const bool winActive = detail::isItemWindowActive(this);
  const bool dark = Theme::instance().isDark();
  const bool useAccent = winActive && (m_selectionStyle == SidebarSelectionStyle::Accent);
  const QColor neutralActiveBg = dark ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 22);
  const QColor inactiveSelBg = dark ? QColor(255, 255, 255, 20) : QColor(0, 0, 0, 14);

  for (auto& r : m_rows) {
    const bool selected = (!m_selectedId.isEmpty() && r.id == m_selectedId);
    if (!selected) {
      r.row->setHoverRole(ColorRole::HoverOverlay);
      if (canAnim) r.row->animateBackgroundRole(ColorRole::Transparent, 135);
      else r.row->setBackgroundRole(ColorRole::Transparent);
      if (r.icon) r.icon->setColorRole(ColorRole::TextMuted);
      if (r.label) {
        r.label->setColorRole(ColorRole::Text);
        r.label->setFontWeight(QFont::Normal);
      }
      if (r.badge) r.badge->setColorRole(ColorRole::TextSubtle);
      if (r.trailingBtn) {
        r.trailingBtn->setCustomColors(QColor(), resolveColor(ColorRole::TextMuted));
      }
      continue;
    }

    if (useAccent) {
      r.row->setHoverRole(ColorRole::Accent);
      if (canAnim) r.row->animateBackgroundRole(ColorRole::Accent, 135);
      else r.row->setBackgroundRole(ColorRole::Accent);
      if (r.icon) r.icon->setColorRole(ColorRole::AccentText);
      if (r.label) {
        r.label->setColorRole(ColorRole::AccentText);
        r.label->setFontWeight(QFont::Bold);
      }
      if (r.badge) r.badge->setColorRole(ColorRole::AccentText);
      if (r.trailingBtn) {
        r.trailingBtn->setCustomColors(QColor(), resolveColor(ColorRole::AccentText));
      }
    } else {
      const QColor selBg = winActive ? neutralActiveBg : inactiveSelBg;
      r.row->setHoverRole(ColorRole::Transparent);
      if (canAnim) r.row->animateCustomBackground(selBg, 135);
      else r.row->setCustomBackground(selBg);
      const ColorRole fgRole = winActive ? ColorRole::Text : ColorRole::TextSecondary;
      const ColorRole subRole = winActive ? ColorRole::TextSecondary : ColorRole::TextMuted;
      if (r.icon) r.icon->setColorRole(winActive ? ColorRole::Text : ColorRole::TextMuted);
      if (r.label) {
        r.label->setColorRole(fgRole);
        r.label->setFontWeight(winActive ? QFont::Bold : QFont::Medium);
      }
      if (r.badge) r.badge->setColorRole(subRole);
      if (r.trailingBtn) {
        r.trailingBtn->setCustomColors(QColor(), resolveColor(subRole));
      }
    }
  }
}


// OverlaySplitView
OverlaySplitView::OverlaySplitView(QQuickItem* parent)
    : QQuickItem(parent) {
  setClip(true);
  m_divider = new Divider(true, this);
  m_divider->setZ(2);

  m_scrim = new FlexItem(FlexDirection::Row, this);
  m_scrim->setBackground(ColorRole::Scrim, 0.0);
  m_scrim->setZ(10);
  m_scrim->setVisible(false);
  m_scrim->setOnClick([this]() { setShowSidebar(false); });

  connect(&Theme::instance(), &Theme::changed, this, &OverlaySplitView::syncSidebarMaterial);
  detail::watchWindowActive(this, [this](bool) { syncSidebarMaterial(); });
}

void OverlaySplitView::setSidebar(QQuickItem* sidebar, qreal width) {
  if (m_sidebar == sidebar) {
    m_sidebarWidth = std::max<qreal>(160.0, width);
    syncSidebarMaterial();
    layoutParts();
    return;
  }
  if (auto* old = m_sidebar.data()) { old->setParentItem(nullptr); old->deleteLater(); }
  m_sidebar = sidebar;
  m_sidebarWidth = std::max<qreal>(160.0, width);
  if (auto* sb = m_sidebar.data()) {
    sb->setParentItem(this);
    if (!sb->parent()) sb->setParent(this);
  }
  syncSidebarMaterial();
  layoutParts();
}

void OverlaySplitView::setContent(QQuickItem* content) {
  if (m_content == content) return;
  if (auto* old = m_content.data()) { old->setParentItem(nullptr); old->deleteLater(); }
  m_content = content;
  if (auto* ct = m_content.data()) {
    ct->setParentItem(this);
    if (!ct->parent()) ct->setParent(this);
    ct->setZ(0);
  }
  layoutParts();
}

void OverlaySplitView::setCollapseBreakpoint(qreal minWidthPx) { m_breakpoint = std::max<qreal>(320.0, minWidthPx); layoutParts(); }
void OverlaySplitView::setShowSidebar(bool show) {
  if (m_showSidebar == show) return;
  m_showSidebar = show;
  detail::stopTaggedAnim(this, "osv_drawer");
  detail::stopTaggedAnim(this, "osv_dock");
  if (!isVisible() || !window() || !m_sidebar || Theme::instance().reduceMotion()) {
    m_sidebarProgress = show ? 1.0 : 0.0;
    layoutParts();
    return;
  }
  if (m_collapsed) {
    const qreal w = width();
    const qreal h = height();
    const qreal dpr = itemDpr(this);
    const qreal sw = snapPhys(std::min(m_sidebarWidth, w * 0.82), dpr);
    const qreal openX = snapPhys(m_sidebarRight ? (w - sw) : 0.0, dpr);
    const qreal closedX = snapPhys(m_sidebarRight ? w : -sw, dpr);
    m_sidebar->setZ(20);
    m_sidebar->setSize(QSizeF(sw, h));
    m_sidebar->setVisible(true);
    if (auto* f = qobject_cast<FlexItem*>(m_sidebar.data())) f->relayout(false);
    m_scrim->setPosition(QPointF(0.0, 0.0));
    m_scrim->setSize(QSizeF(w, h));
    m_scrim->setVisible(true);
    m_divider->setVisible(false);

    QPointer<OverlaySplitView> self(this);
    QPointer<QQuickItem> sb(m_sidebar);
    QPointer<FlexItem> scrim(m_scrim);
    const qreal startX = show ? closedX : openX;
    const qreal endX = show ? openX : closedX;
    detail::animateScalar(
        this, "osv_drawer", 0.0, 1.0, 210, QEasingCurve::OutCubic,
        [sb, scrim, startX, endX, show](qreal t) {
          if (sb) sb->setX(startX + (endX - startX) * t);
          if (scrim) scrim->setOpacity(show ? t : (1.0 - t));
        },
        [self, sb, scrim, show]() {
          auto* s = self.data();
          if (!s) return;
          s->m_sidebarProgress = show ? 1.0 : 0.0;
          if (!show) {
            if (auto* sbPtr = sb.data()) sbPtr->setVisible(false);
            if (auto* scPtr = scrim.data()) scPtr->setVisible(false);
          } else {
            s->layoutParts();
          }
          if (auto* scPtr = scrim.data()) scPtr->setOpacity(1.0);
        });
    return;
  }
  // Smooth desktop uncollapsed sidebar slide (matches SplitView).
  QPointer<OverlaySplitView> self(this);
  const qreal from = m_sidebarProgress;
  const qreal to = show ? 1.0 : 0.0;
  detail::animateScalar(
      this, "osv_dock", from, to, 210, QEasingCurve::OutCubic,
      [self](qreal p) {
        if (auto* s = self.data()) {
          s->m_sidebarProgress = p;
          s->layoutParts();
        }
      },
      [self, to]() {
        if (auto* s = self.data()) {
          s->m_sidebarProgress = to;
          s->layoutParts();
        }
      });
}
void OverlaySplitView::toggleSidebar() { setShowSidebar(!m_showSidebar); }
void OverlaySplitView::setSidebarOnRight(bool right) { m_sidebarRight = right; layoutParts(); }
void OverlaySplitView::setFrostedSidebar(bool frosted) {
  if (m_frostedSidebar == frosted) return;
  m_frostedSidebar = frosted;
  syncSidebarMaterial();
}
void OverlaySplitView::setOnCollapsedChanged(std::function<void(bool)> cb) { m_onCollapsedChanged = std::move(cb); }

void OverlaySplitView::syncSidebarMaterial() {
  if (!m_sidebar) return;
  const bool useGlass = m_frostedSidebar && !m_collapsed;
  if (auto* sb = qobject_cast<Sidebar*>(m_sidebar.data())) {
    sb->setFrosted(useGlass);
  } else if (auto* flex = qobject_cast<FlexItem*>(m_sidebar.data())) {
    const bool activeGlass = useGlass && detail::isItemWindowActive(this);
    if (activeGlass) flex->setCustomBackground(sidebarGlassColor(), Tokens::Radius::None);
    else flex->setBackground(ColorRole::SidebarBg, Tokens::Radius::None);
  }
}

void OverlaySplitView::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutParts();
}

void OverlaySplitView::layoutParts() {
  const qreal w = width();
  const qreal h = height();
  if (w <= 0.0 || h <= 0.0) return;

  const bool nowCollapsed = (w < m_breakpoint);
  if (nowCollapsed != m_collapsed) {
    detail::stopTaggedAnim(this, "osv_drawer");
    detail::stopTaggedAnim(this, "osv_dock");
    m_collapsed = nowCollapsed;
    m_showSidebar = !m_collapsed;
    m_sidebarProgress = m_showSidebar ? 1.0 : 0.0;
    syncSidebarMaterial();
    if (m_onCollapsedChanged) m_onCollapsedChanged(m_collapsed);
  }

  const qreal dpr = itemDpr(this);
  const qreal sw = snapPhys(std::min(m_sidebarWidth, w * 0.82), dpr);

  if (m_collapsed) {
    if (m_content) {
      m_content->setPosition(QPointF(0.0, 0.0));
      m_content->setSize(QSizeF(w, h));
      if (auto* f = qobject_cast<FlexItem*>(m_content.data())) f->relayout(false);
    }
    m_scrim->setVisible(m_showSidebar);
    m_scrim->setPosition(QPointF(0.0, 0.0));
    m_scrim->setSize(QSizeF(w, h));

    if (m_sidebar) {
      m_sidebar->setZ(20);
      m_sidebar->setVisible(m_showSidebar);
      const qreal sx = m_sidebarRight ? (w - sw) : 0.0;
      m_sidebar->setPosition(QPointF(snapPhys(sx, dpr), 0.0));
      m_sidebar->setSize(QSizeF(sw, h));
      if (auto* f = qobject_cast<FlexItem*>(m_sidebar.data())) f->relayout(false);
    }
    m_divider->setVisible(m_showSidebar);
    m_divider->setZ(21);
    m_divider->setPosition(QPointF(snapPhys(m_sidebarRight ? (w - sw) : sw, dpr), 0.0));
    m_divider->setSize(QSizeF(1.0, h));
  } else {
    m_scrim->setVisible(false);
    const qreal prog = std::clamp<qreal>(m_sidebarProgress, 0.0, 1.0);
    const bool show = (prog > 0.001) && (m_sidebar != nullptr);
    const qreal visSw = show ? snapPhys(sw * prog, dpr) : 0.0;
    const qreal cw = std::max<qreal>(0.0, w - visSw);

    // Abut sidebar and content with ZERO transparent gap, and paint m_divider
    // on top of the opaque content edge so compositor blur never leaks a 1px slit.
    if (m_sidebar) {
      m_sidebar->setZ(1);
      m_sidebar->setVisible(show);
      if (show) {
        const qreal sx = m_sidebarRight ? cw : (visSw - sw);
        m_sidebar->setPosition(QPointF(snapPhys(sx, dpr), 0.0));
        m_sidebar->setSize(QSizeF(sw, h));
        m_sidebar->setOpacity(std::clamp<qreal>(prog * 1.25, 0.0, 1.0));
        if (auto* f = qobject_cast<FlexItem*>(m_sidebar.data())) f->relayout(false);
      } else {
        m_sidebar->setOpacity(1.0);
      }
    }
    if (m_content) {
      m_content->setPosition(QPointF(snapPhys(m_sidebarRight ? 0.0 : visSw, dpr), 0.0));
      m_content->setSize(QSizeF(cw, h));
      if (auto* f = qobject_cast<FlexItem*>(m_content.data())) f->relayout(false);
    }
    m_divider->setVisible(show);
    m_divider->setZ(2);
    if (show) {
      const qreal divX = m_sidebarRight ? std::max<qreal>(0.0, cw - 1.0) : visSw;
      m_divider->setPosition(QPointF(snapPhys(divX, dpr), 0.0));
      m_divider->setSize(QSizeF(1.0, h));
      m_divider->setOpacity(std::clamp<qreal>(prog * 1.25, 0.0, 1.0));
    }
  }
}


} // namespace lerp::kit
