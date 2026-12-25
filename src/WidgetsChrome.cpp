// LerpKit Desktop Chrome & Layout Widgets: WindowTitle, HeaderBar, Clamp, WrapBox, FormLayout, Card.
#include "lerp/kit/Widgets.hpp"
#include "MotionAndShadow.hpp"
#include "WidgetsInternal.hpp"

#include <QFont>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

using detail::itemDpr;
using detail::snapPhys;

// WindowTitle
WindowTitle::WindowTitle(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  FlexItem::setAlign(FlexAlign::Stretch);
  setJustify(FlexJustify::Center);
  setSpacing(Tokens::Space::None);

  m_titleRow = new FlexItem(FlexDirection::Row);
  m_titleRow->setAlign(FlexAlign::Center);
  m_titleRow->setJustify(FlexJustify::Center);
  m_titleRow->setSpacing(Tokens::Space::Xs);

  m_modDot = new FlexItem(FlexDirection::Row);
  m_modDot->setFixedWidth(6.0);
  m_modDot->setFixedHeight(6.0);
  m_modDot->setBackground(ColorRole::Accent, Tokens::Radius::Pill);
  m_modDot->setCornerCurve(CornerCurve::Circular);
  m_modDot->setVisibleInLayout(false);
  m_titleRow->addChild(m_modDot, 0.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::BodySm);
  m_titleLbl->setFontWeight(QFont::DemiBold);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setElide(TextElide::Right);
  m_titleRow->addChild(m_titleLbl, 0.0);

  addChild(m_titleRow, 0.0);

  m_subLbl = new Label();
  m_subLbl->setFontSize(Tokens::Type::Caption);
  m_subLbl->setColorRole(ColorRole::TextMuted);
  m_subLbl->setElide(TextElide::Right);
  m_subLbl->setVisibleInLayout(false);
  addChild(m_subLbl, 0.0);

  setAlign(FlexAlign::Center);
}

void WindowTitle::setTitle(const QString& title) {
  m_title = title;
  m_titleLbl->setText(title);
  markLayoutDirty();
}

void WindowTitle::setSubtitle(const QString& subtitle) {
  m_subtitle = subtitle;
  m_subLbl->setText(subtitle);
  m_subLbl->setVisibleInLayout(!subtitle.isEmpty());
  markLayoutDirty();
}

void WindowTitle::setSubtitleElide(TextElide elide) {
  if (m_subLbl) m_subLbl->setElide(elide);
}

void WindowTitle::setModified(bool modified) {
  if (m_modified == modified) return;
  m_modified = modified;
  if (m_modDot) m_modDot->setVisibleInLayout(modified);
  markLayoutDirty();
}

void WindowTitle::setAlign(FlexAlign align) {
  FlexItem::setAlign(FlexAlign::Stretch);
  const TextAlign ta = (align == FlexAlign::Start) ? TextAlign::Start
                     : (align == FlexAlign::End)   ? TextAlign::End
                                                   : TextAlign::Center;
  const FlexJustify fj = (align == FlexAlign::Start) ? FlexJustify::Start
                       : (align == FlexAlign::End)   ? FlexJustify::End
                                                     : FlexJustify::Center;
  if (m_titleRow) m_titleRow->setJustify(fj);
  if (m_titleLbl) m_titleLbl->setTextAlign(ta);
  if (m_subLbl) m_subLbl->setTextAlign(ta);
}

// HeaderBar
HeaderBar::HeaderBar(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setPadding(Tokens::Space::None, Tokens::Space::Md);
  setSpacing(Tokens::Space::Sm);
  setFixedHeight(Tokens::ControlSize::Header);

  m_left = new FlexItem(FlexDirection::Row);
  m_left->setAlign(FlexAlign::Center);
  m_left->setSpacing(8.0);
  addChild(m_left, 1.0);
  connect(m_left, &QQuickItem::implicitWidthChanged, this, &HeaderBar::positionCenter);

  // Mount m_center inside a plain non-FlexItem host so m_center acts as a
  // polish root: whenever a child (e.g. WindowTitle) changes text, m_center
  // polishes its own subtree, updates implicitWidth, and re-centers live.
  auto* centerHost = new QQuickItem(this);
  centerHost->setZ(2);
  m_center = new FlexItem(FlexDirection::Row, centerHost);
  m_center->setAlign(FlexAlign::Center);
  m_center->setJustify(FlexJustify::Center);
  m_center->setSpacing(6.0);
  connect(m_center, &QQuickItem::implicitWidthChanged, this, &HeaderBar::positionCenter);
  connect(m_center, &QQuickItem::implicitHeightChanged, this, &HeaderBar::positionCenter);

  m_right = new FlexItem(FlexDirection::Row);
  m_right->setAlign(FlexAlign::Center);
  m_right->setSpacing(6.0);
  addChild(m_right, 0.0);
  connect(m_right, &QQuickItem::implicitWidthChanged, this, &HeaderBar::positionCenter);

  detail::watchWindowActive(this, [this](bool active) {
    const qreal op = active ? 1.0 : 0.58;
    detail::animateItemOpacity(m_left, "hdr_active", op, 140);
    detail::animateItemOpacity(m_center, "hdr_active", op, 140);
    detail::animateItemOpacity(m_right, "hdr_active", op, 140);
  });
}

void HeaderBar::attachToWindow(Window* win, bool showWindowControls) {
  if (!win) return;
  win->attachDragArea(this);
  if (showWindowControls && !m_winControls) {
    // Mount window controls in a dedicated top-right host so (-, □, ×) stay locked to the
    // canonical concentric (10dp top, 10dp right) position across EVERY Lerp app regardless
    // of whether HeaderBar is 42dp, 46dp, or 56dp (HeaderTall) tall.
    auto* ctrlHost = new QQuickItem(this);
    ctrlHost->setZ(3);
    auto* ctrls = win->createWindowControls();
    ctrls->setParent(ctrlHost);
    ctrls->setParentItem(ctrlHost);
    ctrls->relayout(true);
    m_winControls = ctrls;

    auto* reserve = new Spacer();
    reserve->setObjectName(QStringLiteral("__headerWinCtrlReserve"));
    reserve->setImplicitWidth(std::max<qreal>(0.0, ctrls->implicitWidth() - 2.0));
    reserve->setImplicitHeight(1.0);
    addChild(reserve, 0.0);

    QPointer<Spacer> safeReserve(reserve);
    connect(ctrls, &QQuickItem::implicitWidthChanged, this, [this, safeReserve]() {
      if (m_winControls && safeReserve) {
        safeReserve->setImplicitWidth(std::max<qreal>(0.0, m_winControls->implicitWidth() - 2.0));
        markLayoutDirty();
      }
      positionCenter();
    });
  }
  positionCenter();
}

void HeaderBar::setHeightPx(qreal h) {
  setFixedHeight(h);
  positionCenter();
}

void HeaderBar::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  FlexItem::geometryChange(newGeo, oldGeo);
  positionCenter();
}

void HeaderBar::positionCenter() {
  if (m_positioning) return;
  struct ResetGuard {
    bool& flag;
    ~ResetGuard() { flag = false; }
  } guard{m_positioning};
  m_positioning = true;

  const qreal w = width();
  const qreal h = height();
  const qreal dpr = itemDpr(this);

  // Pin canonical window controls (-, □, ×) to fixed concentric top-right inset (10dp top, 10dp right).
  if (m_winControls && w > 0.0 && h > 0.0) {
    if (auto* ctrlFlex = qobject_cast<FlexItem*>(m_winControls.data())) {
      ctrlFlex->relayout(true);
    }
    const qreal ctrlW = m_winControls->implicitWidth();
    const qreal ctrlH = m_winControls->implicitHeight();
    constexpr qreal kWinCtrlInset = 10.0;
    const qreal ctrlX = snapPhys(std::max<qreal>(0.0, w - kWinCtrlInset - ctrlW), dpr);
    const qreal ctrlY = snapPhys(kWinCtrlInset, dpr);
    const qreal snappedCW = snapPhys(ctrlW, dpr);
    const qreal snappedCH = snapPhys(ctrlH, dpr);
    if (auto* ctrlHost = m_winControls->parentItem(); ctrlHost && ctrlHost != this) {
      ctrlHost->setVisible(true);
      ctrlHost->setPosition(QPointF(ctrlX, ctrlY));
      ctrlHost->setSize(QSizeF(snappedCW, snappedCH));
      m_winControls->setPosition(QPointF(0.0, 0.0));
    } else {
      m_winControls->setPosition(QPointF(ctrlX, ctrlY));
    }
    m_winControls->setSize(QSizeF(snappedCW, snappedCH));
    if (auto* ctrlFlex = qobject_cast<FlexItem*>(m_winControls.data())) {
      ctrlFlex->relayout(true);
    }
  }

  if (!m_center) return;
  auto* host = m_center->parentItem();
  m_center->relayout(true);
  const qreal cw = m_center->implicitWidth();
  const qreal ch = m_center->implicitHeight();
  if (cw <= 0.0 || ch <= 0.0) {
    if (host && host != this) host->setSize(QSizeF(0.0, 0.0));
    m_center->setSize(QSizeF(0.0, 0.0));
    return;
  }
  if (w <= 0.0 || h <= 0.0) return;
  const qreal leftUsed = (m_left && m_left->implicitWidth() > 0.0) ? (10.0 + m_left->implicitWidth() + 12.0) : 12.0;
  qreal rightUsed = 10.0;
  if (m_right && m_right->implicitWidth() > 0.0) rightUsed += m_right->implicitWidth() + 8.0;
  if (m_winControls && m_winControls->implicitWidth() > 0.0) rightUsed += m_winControls->implicitWidth() + 8.0;
  const qreal maxCenterW = std::max<qreal>(0.0, w - leftUsed - rightUsed - 8.0);
  const qreal targetW = std::min(cw, maxCenterW);
  const qreal idealX = (w - targetW) * 0.5;
  const qreal maxX = std::max<qreal>(leftUsed, w - rightUsed - targetW - 4.0);
  const qreal finalX = snapPhys(std::clamp(idealX, leftUsed, maxX), dpr);
  const qreal finalY = snapPhys((h - ch) * 0.5, dpr);
  const qreal snappedW = snapPhys(targetW, dpr);
  const qreal snappedH = snapPhys(ch, dpr);
  if (host && host != this) {
    host->setVisible(true);
    host->setPosition(QPointF(finalX, finalY));
    host->setSize(QSizeF(snappedW, snappedH));
    m_center->setPosition(QPointF(0.0, 0.0));
  } else {
    m_center->setPosition(QPointF(finalX, finalY));
  }
  m_center->setSize(QSizeF(snappedW, snappedH));
  m_center->relayout(true);
}

// Clamp
Clamp::Clamp(QQuickItem* parent)
    : QQuickItem(parent) {
  setImplicitWidth(320.0);
  setImplicitHeight(0.0);
}

Clamp::~Clamp() {
  if (m_child) {
    disconnect(m_child, nullptr, this, nullptr);
    m_child.clear();
  }
}

void Clamp::setMaximumSize(qreal maxPx) {
  m_maxSize = std::max<qreal>(120.0, maxPx);
  polish();
}

void Clamp::setTighteningThreshold(qreal thresholdPx) {
  m_tightening = std::max<qreal>(80.0, thresholdPx);
  polish();
}

void Clamp::setPadding(qreal vertical, qreal horizontal) {
  m_padV = std::max<qreal>(0.0, vertical);
  m_padH = std::max<qreal>(0.0, horizontal);
  polish();
}

void Clamp::setChild(QQuickItem* child) {
  if (m_child == child) return;
  if (m_child) {
    disconnect(m_child, nullptr, this, nullptr);
    m_child->setParentItem(nullptr);
    m_child->deleteLater();
  }
  m_child = child;
  if (m_child) {
    m_child->setParentItem(this);
    if (!m_child->parent()) m_child->setParent(this);
    connect(m_child, &QQuickItem::implicitHeightChanged, this, &Clamp::layoutChild);
  }
  layoutChild();
}

void Clamp::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutChild();
}

void Clamp::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) polish();
}

void Clamp::updatePolish() { layoutChild(); }

void Clamp::layoutChild() {
  if (!m_child || m_child->parentItem() != this) {
    setImplicitHeight(m_padV * 2.0);
    return;
  }
  const qreal dpr = itemDpr(this);
  const qreal availW = std::max<qreal>(0.0, width() - m_padH * 2.0);
  qreal targetW = availW;
  if (availW > m_tightening) {
    const qreal upper = std::max(m_maxSize, m_tightening + 1.0);
    if (availW >= upper) {
      targetW = m_maxSize;
    } else {
      const qreal t = (availW - m_tightening) / (upper - m_tightening);
      const qreal eased = 1.0 - (1.0 - t) * (1.0 - t);
      targetW = m_tightening + (m_maxSize - m_tightening) * eased;
    }
  }
  targetW = std::min(availW, std::max<qreal>(0.0, targetW));
  const qreal x = snapPhys(m_padH + (availW - targetW) * 0.5, dpr);
  const qreal w = snapPhys(targetW, dpr);

  m_child->setX(x);
  m_child->setY(snapPhys(m_padV, dpr));
  if (!qFuzzyCompare(m_child->width(), w)) m_child->setWidth(w);
  if (auto* flex = qobject_cast<FlexItem*>(m_child.data())) flex->relayout(false);

  const qreal ch = std::max<qreal>(0.0, m_child->implicitHeight());
  const qreal h = snapPhys(ch, dpr);
  if (!qFuzzyCompare(m_child->height(), h)) m_child->setHeight(h);
  const qreal totalH = snapPhys(ch + m_padV * 2.0, dpr);
  if (!qFuzzyCompare(implicitHeight(), totalH)) setImplicitHeight(totalH);
}

// WrapBox
WrapBox::WrapBox(QQuickItem* parent) : QQuickItem(parent) {}

WrapBox::~WrapBox() {
  for (auto& c : m_children) {
    if (c) disconnect(c, nullptr, this, nullptr);
  }
  m_children.clear();
}

void WrapBox::setSpacing(qreal horizontalGap, qreal verticalGap) {
  m_hGap = std::max<qreal>(0.0, horizontalGap);
  m_vGap = (verticalGap < 0.0) ? m_hGap : std::max<qreal>(0.0, verticalGap);
  polish();
}

void WrapBox::setPadding(qreal vertical, qreal horizontal) {
  m_padV = std::max<qreal>(0.0, vertical);
  m_padH = std::max<qreal>(0.0, horizontal);
  polish();
}

void WrapBox::addChild(QQuickItem* child) {
  if (!child) return;
  child->setParentItem(this);
  if (!child->parent()) child->setParent(this);
  m_children.push_back(child);
  connect(child, &QQuickItem::implicitWidthChanged, this, &WrapBox::relayout);
  connect(child, &QQuickItem::implicitHeightChanged, this, &WrapBox::relayout);
  connect(child, &QQuickItem::visibleChanged, this, &WrapBox::relayout);
  relayout();
}

void WrapBox::clearChildren() {
  for (auto& c : m_children) {
    if (c) {
      disconnect(c, nullptr, this, nullptr);
      c->setParentItem(nullptr);
      c->deleteLater();
    }
  }
  m_children.clear();
  relayout();
}

void WrapBox::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  relayout();
}

void WrapBox::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) polish();
}

void WrapBox::updatePolish() { relayout(); }

void WrapBox::relayout() {
  const qreal dpr = itemDpr(this);
  const qreal availW = std::max<qreal>(0.0, width() - m_padH * 2.0);
  qreal x = m_padH;
  qreal y = m_padV;
  qreal rowH = 0.0;
  qreal maxRowW = 0.0;

  for (auto& ptr : m_children) {
    QQuickItem* c = ptr.data();
    if (!c || c->parentItem() != this || !c->isVisible()) continue;
    if (auto* f = qobject_cast<FlexItem*>(c)) f->relayout(false);

    const qreal cw = (c->implicitWidth() > 0.0) ? c->implicitWidth() : c->width();
    const qreal ch = (c->implicitHeight() > 0.0) ? c->implicitHeight() : c->height();

    if (availW > 0.0 && x > m_padH && (x - m_padH + cw) > availW) {
      x = m_padH;
      y += rowH + m_vGap;
      rowH = 0.0;
    }
    c->setPosition(QPointF(snapPhys(x, dpr), snapPhys(y, dpr)));
    c->setSize(QSizeF(snapPhys(cw, dpr), snapPhys(ch, dpr)));
    if (auto* f = qobject_cast<FlexItem*>(c)) f->relayout(false);

    x += cw + m_hGap;
    rowH = std::max(rowH, ch);
    maxRowW = std::max(maxRowW, x - m_hGap - m_padH);
  }

  const qreal totalH = snapPhys(y + rowH + m_padV, dpr);
  if (!qFuzzyCompare(implicitHeight(), totalH)) setImplicitHeight(totalH);
  const qreal totalW = snapPhys(maxRowW + m_padH * 2.0, dpr);
  if (width() <= 0.0 && !qFuzzyCompare(implicitWidth(), totalW)) setImplicitWidth(totalW);
}

// FormLayout
FormLayout::FormLayout(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  setSpacing(Tokens::Space::Md);
  setPadding(Tokens::Space::Lg, Tokens::Space::Lg);
  setBackground(ColorRole::Surface, Tokens::Radius::Card);
}

void FormLayout::setLabelWidth(qreal px) { m_labelWidth = std::max<qreal>(80.0, px); }

void FormLayout::addSection(const QString& title) {
  auto* hdr = new Label();
  hdr->setText(title);
  hdr->setFontSize(Tokens::Type::BodySm);
  hdr->setFontWeight(QFont::DemiBold);
  hdr->setColorRole(ColorRole::Text);
  addChild(hdr, 0.0);
}

void FormLayout::addRow(const QString& label, QQuickItem* field, qreal fieldGrow) {
  if (!field) return;
  auto* row = new FlexItem(FlexDirection::Row);
  row->setAlign(FlexAlign::Center);
  row->setSpacing(Tokens::Space::Md);

  auto* lbl = new Label();
  lbl->setText(label);
  lbl->setFontSize(Tokens::Type::BodySm);
  lbl->setColorRole(ColorRole::TextMuted);
  lbl->setTextAlign(TextAlign::End);
  lbl->setFixedWidth(m_labelWidth);
  lbl->setElide(TextElide::Right);
  row->addChild(lbl, 0.0);

  row->addChild(field, fieldGrow);
  if (fieldGrow <= 0.0) row->addChild(new Spacer(), 1.0);
  addChild(row, 0.0);
}

void FormLayout::addSeparator() { addChild(new Divider(false), 0.0); }

// Card
Card::Card(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  setBackground(ColorRole::Surface, Tokens::Radius::Card);
  setClip(true);

  m_banner = new ImageView();
  m_banner->setFit(ImageFit::Cover);
  m_banner->setVisible(false);
  addChild(m_banner, 0.0);

  m_inner = new FlexItem(FlexDirection::Column);
  m_inner->setPadding(Tokens::Space::Lg, Tokens::Space::Lg);
  m_inner->setSpacing(Tokens::Space::Md);
  addChild(m_inner, 1.0);

  m_hdrRow = new FlexItem(FlexDirection::Row);
  m_hdrRow->setAlign(FlexAlign::Center);
  m_hdrRow->setSpacing(Tokens::Space::Md);
  m_hdrRow->setVisibleInLayout(false);

  m_iconWrap = new FlexItem(FlexDirection::Row);
  m_iconWrap->setAlign(FlexAlign::Center);
  m_iconWrap->setJustify(FlexJustify::Center);
  m_iconWrap->setFixedWidth(36.0);
  m_iconWrap->setFixedHeight(36.0);
  m_iconWrap->setBackground(ColorRole::SurfaceHigh,
                            Tokens::Radius::concentric(Tokens::Radius::Card, Tokens::Space::Xs));
  m_iconWrap->setVisibleInLayout(false);
  m_icon = new Icon();
  m_icon->setSize(18.0);
  m_icon->setColorRole(ColorRole::TextMuted);
  m_iconWrap->addChild(m_icon, 0.0);
  m_hdrRow->addChild(m_iconWrap, 0.0);

  auto* titleCol = new FlexItem(FlexDirection::Column);
  titleCol->setSpacing(2.0);
  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::TitleSm);
  m_titleLbl->setFontWeight(QFont::DemiBold);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setVisibleInLayout(false);
  titleCol->addChild(m_titleLbl, 0.0);

  m_subLbl = new Label();
  m_subLbl->setFontSize(Tokens::Type::Label);
  m_subLbl->setColorRole(ColorRole::TextMuted);
  m_subLbl->setWrap(true);
  m_subLbl->setMaxLines(2);
  m_subLbl->setVisibleInLayout(false);
  titleCol->addChild(m_subLbl, 0.0);
  m_hdrRow->addChild(titleCol, 1.0);
  m_inner->addChild(m_hdrRow, 0.0);

  m_bodySlot = new FlexItem(FlexDirection::Column);
  m_bodySlot->setVisibleInLayout(false);
  m_inner->addChild(m_bodySlot, 1.0);

  m_footerRow = new FlexItem(FlexDirection::Row);
  m_footerRow->setAlign(FlexAlign::Center);
  m_footerRow->setJustify(FlexJustify::End);
  m_footerRow->setSpacing(Tokens::Space::Sm);
  m_footerRow->setVisibleInLayout(false);
  m_inner->addChild(m_footerRow, 0.0);
}

void Card::setTitle(const QString& title) {
  m_titleLbl->setText(title);
  m_titleLbl->setVisibleInLayout(!title.isEmpty());
  m_hdrRow->setVisibleInLayout(true);
}

void Card::setSubtitle(const QString& subtitle) {
  m_subLbl->setText(subtitle);
  m_subLbl->setVisibleInLayout(!subtitle.isEmpty());
  m_hdrRow->setVisibleInLayout(true);
}

void Card::setIcon(IconId icon, ColorRole role) {
  m_icon->setIcon(icon);
  m_icon->setColorRole(role);
  m_iconWrap->setVisibleInLayout(icon != IconId::None);
  m_hdrRow->setVisibleInLayout(true);
}

void Card::setBannerImage(const QImage& image, qreal height) {
  m_banner->setImage(image);
  m_banner->setImplicitHeight(height);
  m_banner->setHeight(height);
  m_banner->setVisible(!image.isNull());
  markLayoutDirty();
}

void Card::setBody(QQuickItem* body) {
  m_bodySlot->clearChildren();
  if (body) m_bodySlot->addChild(body, 0.0);
  m_bodySlot->setVisibleInLayout(body != nullptr);
}

void Card::addFooterAction(const QString& label, ButtonVariant variant, std::function<void()> onClick) {
  auto* b = new Button();
  b->setText(label);
  b->setVariant(variant);
  b->setFontSize(Tokens::Type::BodySm);
  b->setControlHeight(Tokens::ControlSize::Md);
  b->setRadius(Tokens::Radius::Md);
  b->setOnClick(std::move(onClick));
  m_footerRow->addChild(b, 0.0);
  m_footerRow->setVisibleInLayout(true);
}

void Card::setClickable(std::function<void()> onClick) {
  setHoverRole(onClick ? ColorRole::SurfaceHigh : ColorRole::Transparent);
  setOnClick(std::move(onClick));
}


} // namespace lerp::kit
