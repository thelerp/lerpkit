// LerpKit Composite Controls: Chip, ShortcutLabel, SearchField, SplitButton, ButtonGroup, ToggleGroup.
#include "lerp/kit/Widgets.hpp"

#include <QFont>

#include <algorithm>

namespace lerp::kit {

// Chip
Chip::Chip(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(6.0);
  setPadding(5.0, 10.0);
  setMinHeight(28.0);
  setRadius(Tokens::Radius::Pill);

  m_icon = new Icon();
  m_icon->setSize(13.0);
  m_icon->setVisibleInLayout(false);
  addChild(m_icon, 0.0);

  m_lbl = new Label();
  m_lbl->setFontSize(Tokens::Type::Label);
  m_lbl->setFontWeight(QFont::Medium);
  addChild(m_lbl, 0.0);

  m_closeBtn = new Button();
  m_closeBtn->setIcon(IconId::X);
  m_closeBtn->setIconSize(11.0);
  m_closeBtn->setVariant(ButtonVariant::Ghost);
  m_closeBtn->setCircular(true);
  m_closeBtn->setControlHeight(16.0);
  m_closeBtn->setFixedWidth(16.0);
  m_closeBtn->setVisibleInLayout(false);
  m_closeBtn->setOnClick([this]() {
    if (m_onClosed) m_onClosed();
  });
  addChild(m_closeBtn, 0.0);

  setOnClick([this]() {
    if (m_checkable) {
      setChecked(!m_checked);
      if (m_onToggled) m_onToggled(m_checked);
    }
    if (m_onClick) m_onClick();
  });
  connect(&Theme::instance(), &Theme::changed, this, &Chip::syncTheme);
  syncTheme();
}

void Chip::setText(const QString& text) { m_lbl->setText(text); }
void Chip::setIcon(IconId icon) { m_icon->setIcon(icon); m_icon->setVisibleInLayout(icon != IconId::None); }
void Chip::setCheckable(bool checkable) { m_checkable = checkable; syncTheme(); }
void Chip::setChecked(bool checked) { m_checked = checked; syncTheme(); }
void Chip::setClosable(bool closable) { m_closable = closable; m_closeBtn->setVisibleInLayout(closable); }
void Chip::setOnClicked(std::function<void()> cb) { m_onClick = std::move(cb); }
void Chip::setOnToggled(std::function<void(bool)> cb) { m_onToggled = std::move(cb); }
void Chip::setOnClosed(std::function<void()> cb) { m_onClosed = std::move(cb); }

void Chip::syncTheme() {
  if (m_checkable && m_checked) {
    setBackground(ColorRole::SurfaceActive, Tokens::Radius::Pill);
    setHoverRole(ColorRole::SurfaceHighest);
    m_lbl->setColorRole(ColorRole::Text);
    m_icon->setColorRole(ColorRole::Text);
  } else {
    setBackground(ColorRole::Surface, Tokens::Radius::Pill);
    setHoverRole(ColorRole::SurfaceHigh);
    m_lbl->setColorRole(ColorRole::TextMuted);
    m_icon->setColorRole(ColorRole::TextMuted);
  }
}

// ShortcutLabel
ShortcutLabel::ShortcutLabel(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(4.0);
  connect(&Theme::instance(), &Theme::changed, this, &ShortcutLabel::rebuild);
}

void ShortcutLabel::setShortcut(const QString& sequence) {
  QStringList parts;
  for (const QString& p : sequence.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
    parts.append(p.trimmed());
  }
  setKeys(parts);
}

void ShortcutLabel::setKeys(const QStringList& keys) {
  m_keys = keys;
  rebuild();
}

void ShortcutLabel::rebuild() {
  clearChildren();
  for (int i = 0; i < m_keys.size(); ++i) {
    auto* cap = new FlexItem(FlexDirection::Row);
    cap->setAlign(FlexAlign::Center);
    cap->setJustify(FlexJustify::Center);
    cap->setPadding(3.0, 7.0);
    cap->setMinHeight(22.0);
    cap->setBackground(ColorRole::SurfaceHigh, Tokens::Radius::Sm);

    auto* lbl = new Label();
    lbl->setText(m_keys[i]);
    lbl->setFontSize(Tokens::Type::Caption);
    lbl->setFontWeight(QFont::Medium);
    lbl->setColorRole(ColorRole::Text);
    cap->addChild(lbl, 0.0);
    addChild(cap, 0.0);
  }
}

// SearchField
SearchField::SearchField(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(6.0);

  m_field = new TextField();
  m_field->setLeadingIcon(IconId::Search);
  m_field->setPlaceholder(QStringLiteral("Search…"));
  m_field->setRadius(Tokens::Radius::Pill);
  m_field->setCornerCurve(CornerCurve::Circular);
  m_field->setControlHeight(Tokens::ControlSize::Md);
  addChild(m_field, 1.0);

  m_countLbl = new Label();
  m_countLbl->setFontSize(Tokens::Type::Caption);
  m_countLbl->setColorRole(ColorRole::TextMuted);
  m_countLbl->setVisibleInLayout(false);
  addChild(m_countLbl, 0.0);

  m_prevBtn = makeIconButton(IconId::ArrowUp, [this]() { if (m_onPrev) m_onPrev(); },
                             Tokens::ControlSize::Md, 13.0, ButtonVariant::Subtle, true);
  m_prevBtn->setVisibleInLayout(false);
  addChild(m_prevBtn, 0.0);

  m_nextBtn = makeIconButton(IconId::ArrowDown, [this]() { if (m_onNext) m_onNext(); },
                             Tokens::ControlSize::Md, 13.0, ButtonVariant::Subtle, true);
  m_nextBtn->setVisibleInLayout(false);
  addChild(m_nextBtn, 0.0);
}

void SearchField::setPlaceholder(const QString& text) { m_field->setPlaceholder(text); }
void SearchField::setText(const QString& text) { m_field->setText(text); }
QString SearchField::text() const { return m_field->text(); }
void SearchField::focusInput() { m_field->focusInput(); }
void SearchField::clearFocus() { m_field->clearFocus(); }
void SearchField::clear() { m_field->clear(); }
void SearchField::selectAll() { m_field->selectAll(); }
void SearchField::setCursorPosition(int pos) { m_field->setCursorPosition(pos); }

void SearchField::setMatchCount(int current, int total) {
  if (total <= 0) {
    if (m_showZeroMatches && !m_field->text().isEmpty()) {
      m_countLbl->setText(QStringLiteral("0 / 0"));
      m_countLbl->setColorRole(ColorRole::Danger);
      m_countLbl->setVisibleInLayout(true);
    } else {
      m_countLbl->setVisibleInLayout(false);
    }
  } else {
    m_countLbl->setText(QStringLiteral("%1 / %2").arg(current).arg(total));
    m_countLbl->setColorRole(ColorRole::TextMuted);
    m_countLbl->setVisibleInLayout(true);
  }
}

void SearchField::setShowZeroMatches(bool show) { m_showZeroMatches = show; }

void SearchField::setShowNavigation(bool show) {
  m_prevBtn->setVisibleInLayout(show);
  m_nextBtn->setVisibleInLayout(show);
}

void SearchField::setOnTextChanged(std::function<void(const QString&)> cb) { m_field->setOnTextChanged(std::move(cb)); }
void SearchField::setOnAccepted(std::function<void()> cb) { m_field->setOnAccepted(std::move(cb)); }
void SearchField::setOnKeyPressed(std::function<bool(int, Qt::KeyboardModifiers)> cb) { m_field->setOnKeyPressed(std::move(cb)); }
void SearchField::setOnNext(std::function<void()> cb) { m_onNext = std::move(cb); }
void SearchField::setOnPrev(std::function<void()> cb) { m_onPrev = std::move(cb); }

// SplitButton
SplitButton::SplitButton(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Stretch);
  setSpacing(0.0);
  setClip(true);
  setRadius(Tokens::Radius::Md);

  m_primaryBtn = new Button();
  m_primaryBtn->setFontSize(Tokens::Type::BodySm);
  m_primaryBtn->setCornerRadii(Tokens::Radius::Md, 0.0, 0.0, Tokens::Radius::Md);
  m_primaryBtn->setControlHeight(Tokens::ControlSize::Md);
  addChild(m_primaryBtn, 0.0);

  m_sep = new Divider(true);
  addChild(m_sep, 0.0);

  m_dropBtn = new Button();
  m_dropBtn->setIcon(IconId::ChevD);
  m_dropBtn->setIconSize(13.0);
  m_dropBtn->setCornerRadii(0.0, Tokens::Radius::Md, Tokens::Radius::Md, 0.0);
  m_dropBtn->setControlHeight(Tokens::ControlSize::Md);
  m_dropBtn->setFixedWidth(30.0);
  m_dropBtn->setOnClick([this]() {
    auto* win = qobject_cast<Window*>(window());
    if (!win || m_menuItems.empty()) return;
    showContextMenu(win, mapToScene(QPointF(0.0, height() + 4.0)), m_menuItems);
  });
  addChild(m_dropBtn, 0.0);

  connect(&Theme::instance(), &Theme::changed, this, &SplitButton::syncTheme);
  syncTheme();
}

void SplitButton::setText(const QString& text) { m_primaryBtn->setText(text); }
void SplitButton::setIcon(IconId icon) { m_primaryBtn->setIcon(icon); m_primaryBtn->setIconSize(14.0); }
void SplitButton::setVariant(ButtonVariant variant) { m_variant = variant; syncTheme(); }
void SplitButton::setControlHeight(qreal h) {
  m_primaryBtn->setControlHeight(h);
  m_dropBtn->setControlHeight(h);
  setFixedHeight(h);
}
void SplitButton::setMenuItems(std::vector<MenuItem> items) { m_menuItems = std::move(items); }
void SplitButton::setOnClick(std::function<void()> cb) { m_primaryBtn->setOnClick(std::move(cb)); }

void SplitButton::syncTheme() {
  m_primaryBtn->setVariant(m_variant);
  m_dropBtn->setVariant(m_variant);
  const bool isAccent = (m_variant == ButtonVariant::Primary);
  m_sep->setColorRole(isAccent ? ColorRole::AccentSubtle : ColorRole::Border);
}

// ButtonGroup
ButtonGroup::ButtonGroup(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Stretch);
  setSpacing(0.0);
  setPadding(0.0, 0.0);
  setClip(true);
  setBackground(ColorRole::SurfaceHigh, Tokens::Radius::Md);
}

void ButtonGroup::setControlHeight(qreal h) { setFixedHeight(h); }

void ButtonGroup::addSegment(QQuickItem* item, qreal flexGrow) {
  if (!item) return;
  if (m_count > 0) {
    auto* sep = new Divider(true);
    sep->setColorRole(ColorRole::Border);
    addChild(sep, 0.0);
  }
  addChild(item, flexGrow);
  m_segments.emplace_back(item);
  ++m_count;
  syncSegmentRadii();
}

void ButtonGroup::clearSegments() {
  clearChildren();
  m_segments.clear();
  m_count = 0;
}

void ButtonGroup::syncSegmentRadii() {
  std::vector<QQuickItem*> live;
  live.reserve(m_segments.size());
  for (const auto& s : m_segments) {
    if (s) live.push_back(s.data());
  }
  const std::size_t n = live.size();
  constexpr qreal kR = Tokens::Radius::Md;
  for (std::size_t i = 0; i < n; ++i) {
    const qreal l = (i == 0) ? kR : 0.0;
    const qreal r = (i + 1 == n) ? kR : 0.0;
    if (auto* btn = qobject_cast<Button*>(live[i])) {
      btn->setCornerRadii(l, r, r, l);
    } else if (auto* fl = qobject_cast<FlexItem*>(live[i])) {
      fl->setCornerRadii(l, r, r, l);
    }
  }
}

// ToggleGroup
ToggleGroup::ToggleGroup(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(2.0);
  setPadding(3.0, 3.0);
  setBackground(ColorRole::SurfaceLow, Tokens::Radius::Lg);
}

void ToggleGroup::setOptions(const std::vector<Option>& options) {
  clearChildren();
  m_buttons.clear();
  m_options = options;
  m_selected.assign(options.size(), false);
  if (!m_multi && !m_selected.empty()) m_selected[0] = true;

  for (int i = 0; i < static_cast<int>(m_options.size()); ++i) {
    const auto& opt = m_options[i];
    auto* b = new Button();
    if (!opt.label.isEmpty()) b->setText(opt.label);
    if (opt.icon != IconId::None) {
      b->setIcon(opt.icon);
      b->setIconSize(14.0);
    }
    b->setFontSize(Tokens::Type::BodySm);
    b->setVariant(ButtonVariant::Ghost);
    b->setRadius(Tokens::Radius::concentric(Tokens::Radius::Lg, 3.0));
    b->setControlHeight(Tokens::ControlSize::Sm);
    b->setOnClick([this, i]() { setSelectedIndex(i, m_multi ? !m_selected[i] : true); });
    addChild(b, 0.0);
    m_buttons.push_back(b);
  }
  syncButtons();
}

void ToggleGroup::setMultiSelect(bool multi) {
  m_multi = multi;
  if (!m_multi) {
    const int first = selectedIndex();
    std::fill(m_selected.begin(), m_selected.end(), false);
    if (first >= 0) m_selected[first] = true;
    else if (!m_selected.empty()) m_selected[0] = true;
  }
  syncButtons();
}

void ToggleGroup::setSelectedIndex(int index, bool selected) {
  if (index < 0 || index >= static_cast<int>(m_selected.size())) return;
  if (m_multi) {
    m_selected[index] = selected;
  } else {
    std::fill(m_selected.begin(), m_selected.end(), false);
    m_selected[index] = true;
  }
  syncButtons();
  if (m_onChanged) m_onChanged(selectedIndices());
}

int ToggleGroup::selectedIndex() const noexcept {
  for (int i = 0; i < static_cast<int>(m_selected.size()); ++i) {
    if (m_selected[i]) return i;
  }
  return -1;
}

std::vector<int> ToggleGroup::selectedIndices() const {
  std::vector<int> out;
  for (int i = 0; i < static_cast<int>(m_selected.size()); ++i) {
    if (m_selected[i]) out.push_back(i);
  }
  return out;
}

void ToggleGroup::setOnChanged(std::function<void(const std::vector<int>&)> cb) { m_onChanged = std::move(cb); }

void ToggleGroup::syncButtons() {
  for (int i = 0; i < static_cast<int>(m_buttons.size()); ++i) {
    const bool active = (i < static_cast<int>(m_selected.size())) && m_selected[i];
    m_buttons[i]->setActive(active);
    m_buttons[i]->setVariant(active ? ButtonVariant::Subtle : ButtonVariant::Ghost);
  }
}


} // namespace lerp::kit
