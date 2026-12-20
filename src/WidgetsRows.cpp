// LerpKit Preference Rows & Groups: ActionRow, SwitchRow, CheckRow, ComboRow, EntryRow,
// SpinRow, SliderRow, ColorRow, ExpanderRow, ButtonRow, PreferencesGroup, PreferencesPage.
#include "lerp/kit/Widgets.hpp"
#include "MotionAndShadow.hpp"

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

namespace {

class SwatchCircle final : public QQuickPaintedItem {
public:
  SwatchCircle(QColor color, bool active, std::function<void()> onClick, QQuickItem* parent = nullptr)
      : QQuickPaintedItem(parent), m_color(color), m_active(active), m_onClick(std::move(onClick)) {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setCursor(Qt::PointingHandCursor);
    setImplicitWidth(26.0);
    setImplicitHeight(26.0);
    setWidth(26.0);
    setHeight(26.0);
  }

  void paint(QPainter* p) override {
    if (!p) return;
    p->setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds(0.0, 0.0, width(), height());
    const QPointF center = bounds.center();
    const qreal outerR = std::min(width(), height()) * 0.5 - 1.5;

    if (m_active) {
      p->setPen(QPen(m_color, 2.0));
      p->setBrush(Qt::NoBrush);
      p->drawEllipse(center, outerR, outerR);
      p->setPen(Qt::NoPen);
      p->setBrush(m_color);
      p->drawEllipse(center, outerR - 3.5, outerR - 3.5);
    } else {
      const qreal r = m_hovered ? (outerR - 0.5) : (outerR - 1.5);
      p->setPen(Qt::NoPen);
      p->setBrush(m_color);
      p->drawEllipse(center, r, r);
    }
  }

protected:
  void hoverEnterEvent(QHoverEvent*) override { m_hovered = true; update(); }
  void hoverLeaveEvent(QHoverEvent*) override { m_hovered = false; update(); }
  void mousePressEvent(QMouseEvent* ev) override { ev->accept(); }
  void mouseReleaseEvent(QMouseEvent* ev) override {
    ev->accept();
    if (boundingRect().contains(ev->position()) && m_onClick) m_onClick();
  }
  void itemChange(ItemChange change, const ItemChangeData& value) override {
    QQuickPaintedItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) update();
  }

private:
  QColor m_color;
  bool m_active = false;
  bool m_hovered = false;
  std::function<void()> m_onClick;
};

} // namespace

// ActionRow
ActionRow::ActionRow(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setSpacing(Tokens::Space::Md);
  setPadding(10.0, Tokens::Space::Lg);
  setMinHeight(Tokens::ControlSize::RowSpacious);
  setBackground(ColorRole::Transparent, 0.0);

  m_prefixBox = new FlexItem(FlexDirection::Row);
  m_prefixBox->setAlign(FlexAlign::Center);
  m_prefixBox->setSpacing(Tokens::Space::Sm);
  m_prefixBox->setVisibleInLayout(false);
  addChild(m_prefixBox, 0.0);

  m_icon = new Icon();
  m_icon->setSize(18.0);
  m_icon->setColorRole(ColorRole::TextMuted);
  m_icon->setVisibleInLayout(false);
  m_prefixBox->addChild(m_icon, 0.0);

  m_textCol = new FlexItem(FlexDirection::Column);
  m_textCol->setAlign(FlexAlign::Stretch);
  m_textCol->setJustify(FlexJustify::Center);
  m_textCol->setSpacing(2.0);
  addChild(m_textCol, 1.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::Body);
  m_titleLbl->setFontWeight(QFont::Medium);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setElide(TextElide::Right);
  m_textCol->addChild(m_titleLbl, 0.0);

  m_subLbl = new Label();
  m_subLbl->setFontSize(Tokens::Type::Label);
  m_subLbl->setColorRole(ColorRole::TextMuted);
  m_subLbl->setWrap(true);
  m_subLbl->setMaxLines(2);
  m_subLbl->setVisibleInLayout(false);
  m_textCol->addChild(m_subLbl, 0.0);

  m_suffixBox = new FlexItem(FlexDirection::Row);
  m_suffixBox->setAlign(FlexAlign::Center);
  m_suffixBox->setSpacing(Tokens::Space::Sm);
  m_suffixBox->setVisibleInLayout(false);
  addChild(m_suffixBox, 0.0);

  m_chevron = new Icon();
  m_chevron->setIcon(IconId::ChevR);
  m_chevron->setSize(15.0);
  m_chevron->setColorRole(ColorRole::TextSubtle);
  m_chevron->setVisibleInLayout(false);
  addChild(m_chevron, 0.0);
}

void ActionRow::setTitle(const QString& title) {
  m_title = title;
  m_titleLbl->setText(title);
  markLayoutDirty();
}

void ActionRow::setSubtitle(const QString& subtitle) {
  m_subtitle = subtitle;
  m_subLbl->setText(subtitle);
  m_subLbl->setVisibleInLayout(!subtitle.isEmpty());
  setMinHeight(subtitle.isEmpty() ? Tokens::ControlSize::RowSpacious : 58.0);
  markLayoutDirty();
}

void ActionRow::setIcon(IconId icon, ColorRole role) {
  m_icon->setIcon(icon);
  m_icon->setColorRole(role);
  m_icon->setVisibleInLayout(icon != IconId::None);
  m_prefixBox->setVisibleInLayout(true);
  markLayoutDirty();
}

void ActionRow::setActivatable(bool activatable) {
  m_activatable = activatable;
  syncState();
}

void ActionRow::setShowChevron(bool show) {
  m_chevron->setVisibleInLayout(show);
  markLayoutDirty();
}

void ActionRow::setEnabled(bool enabled) {
  m_enabled = enabled;
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  if (m_suffixBox) m_suffixBox->setEnabled(enabled);
  syncState();
}

void ActionRow::addPrefix(QQuickItem* item) {
  if (!item) return;
  m_prefixBox->addChild(item, 0.0);
  m_prefixBox->setVisibleInLayout(true);
  markLayoutDirty();
}

void ActionRow::addSuffix(QQuickItem* item) {
  if (!item) return;
  m_suffixBox->addChild(item, 0.0);
  m_suffixBox->setVisibleInLayout(true);
  markLayoutDirty();
}

void ActionRow::setOnActivated(std::function<void()> cb) {
  m_onActivated = std::move(cb);
  if (m_onActivated) m_activatable = true;
  syncState();
}

void ActionRow::syncState() {
  const bool interactive = m_enabled && (m_activatable || static_cast<bool>(m_onActivated));
  setHoverRole(interactive ? ColorRole::HoverOverlay : ColorRole::Transparent);
  if (interactive) {
    setOnClick([this]() {
      if (m_enabled && m_onActivated) m_onActivated();
    });
  } else {
    setOnClick({});
  }
}

// SwitchRow / CheckRow / ComboRow
SwitchRow::SwitchRow(QQuickItem* parent) : ActionRow(parent) {
  m_switch = new Switch();
  addSuffix(m_switch);
  m_switch->setOnToggled([this](bool checked) {
    if (m_onToggled) m_onToggled(checked);
  });
  setActivatable(true);
  setOnActivated([this]() {
    const bool next = !m_switch->isChecked();
    m_switch->setChecked(next);
    if (m_onToggled) m_onToggled(next);
  });
}

void SwitchRow::setChecked(bool checked) { m_switch->setChecked(checked); }
bool SwitchRow::isChecked() const noexcept { return m_switch->isChecked(); }
void SwitchRow::setOnToggled(std::function<void(bool)> cb) { m_onToggled = std::move(cb); }

CheckRow::CheckRow(QQuickItem* parent) : ActionRow(parent) {
  m_check = new CheckBox();
  addSuffix(m_check);
  m_check->setOnToggled([this](bool checked) {
    if (m_onToggled) m_onToggled(checked);
  });
  setActivatable(true);
  setOnActivated([this]() {
    const bool next = !m_check->isChecked();
    m_check->setChecked(next);
    if (m_onToggled) m_onToggled(next);
  });
}

void CheckRow::setChecked(bool checked) { m_check->setChecked(checked); }
bool CheckRow::isChecked() const noexcept { return m_check->isChecked(); }
void CheckRow::setOnToggled(std::function<void(bool)> cb) { m_onToggled = std::move(cb); }

ComboRow::ComboRow(QQuickItem* parent) : ActionRow(parent) {
  m_combo = new ComboBox();
  m_combo->setFixedWidth(150.0);
  m_combo->setControlHeight(Tokens::ControlSize::Md);
  addSuffix(m_combo);
}

void ComboRow::setOptions(const std::vector<QString>& options) { m_combo->setOptions(options); }
void ComboRow::setSelectedIndex(int index) { m_combo->setSelectedIndex(index); }
int ComboRow::selectedIndex() const noexcept { return m_combo->selectedIndex(); }
QString ComboRow::currentText() const { return m_combo->currentText(); }
void ComboRow::setComboWidth(qreal width) { m_combo->setFixedWidth(width); }
void ComboRow::setOnChanged(std::function<void(int)> cb) { m_combo->setOnChanged(std::move(cb)); }

// EntryRow
EntryRow::EntryRow(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  setPadding(10.0, Tokens::Space::Lg);
  setSpacing(6.0);
  setMinHeight(64.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::Caption);
  m_titleLbl->setFontWeight(QFont::Medium);
  m_titleLbl->setColorRole(ColorRole::TextMuted);
  m_titleLbl->setVisibleInLayout(false);
  addChild(m_titleLbl, 0.0);

  auto* inputRow = new FlexItem(FlexDirection::Row);
  inputRow->setAlign(FlexAlign::Center);
  inputRow->setSpacing(Tokens::Space::Sm);

  m_field = new TextField();
  m_field->setControlHeight(Tokens::ControlSize::Lg);
  m_field->setOnTextChanged([this](const QString& t) {
    if (m_showApply) m_applyBtn->setVariant(ButtonVariant::Primary);
    if (m_onTextChanged) m_onTextChanged(t);
  });
  m_field->setOnAccepted([this]() {
    if (m_onApply) m_onApply(m_field->text());
  });
  inputRow->addChild(m_field, 1.0);

  m_revealBtn = new Button();
  m_revealBtn->setIcon(IconId::Eye);
  m_revealBtn->setIconSize(15.0);
  m_revealBtn->setVariant(ButtonVariant::Ghost);
  m_revealBtn->setRadius(Tokens::Radius::Md);
  m_revealBtn->setControlHeight(Tokens::ControlSize::Lg);
  m_revealBtn->setFixedWidth(Tokens::ControlSize::Lg);
  m_revealBtn->setVisibleInLayout(false);
  m_revealBtn->setOnClick([this]() {
    m_revealed = !m_revealed;
    m_field->setPasswordMode(m_passwordMode && !m_revealed);
    m_revealBtn->setActive(m_revealed);
  });
  inputRow->addChild(m_revealBtn, 0.0);

  m_applyBtn = new Button();
  m_applyBtn->setIcon(IconId::Check);
  m_applyBtn->setIconSize(15.0);
  m_applyBtn->setVariant(ButtonVariant::Subtle);
  m_applyBtn->setRadius(Tokens::Radius::Md);
  m_applyBtn->setControlHeight(Tokens::ControlSize::Lg);
  m_applyBtn->setFixedWidth(Tokens::ControlSize::Lg);
  m_applyBtn->setVisibleInLayout(false);
  m_applyBtn->setOnClick([this]() {
    m_applyBtn->setVariant(ButtonVariant::Subtle);
    if (m_onApply) m_onApply(m_field->text());
  });
  inputRow->addChild(m_applyBtn, 0.0);
  addChild(inputRow, 0.0);

  m_errorLbl = new Label();
  m_errorLbl->setFontSize(Tokens::Type::Caption);
  m_errorLbl->setColorRole(ColorRole::Danger);
  m_errorLbl->setVisibleInLayout(false);
  addChild(m_errorLbl, 0.0);
}

void EntryRow::setTitle(const QString& title) {
  m_titleLbl->setText(title);
  m_titleLbl->setVisibleInLayout(!title.isEmpty());
  markLayoutDirty();
}
void EntryRow::setText(const QString& text) { m_field->setText(text); }
QString EntryRow::text() const { return m_field->text(); }
void EntryRow::setPlaceholder(const QString& placeholder) { m_field->setPlaceholder(placeholder); }
void EntryRow::setPasswordMode(bool password) {
  m_passwordMode = password;
  m_revealed = false;
  m_field->setPasswordMode(password);
  m_revealBtn->setActive(false);
  m_revealBtn->setVisibleInLayout(password);
  markLayoutDirty();
}
void EntryRow::setShowApplyButton(bool show) {
  m_showApply = show;
  m_applyBtn->setVisibleInLayout(show);
  markLayoutDirty();
}
void EntryRow::setErrorText(const QString& error) {
  m_errorLbl->setText(error);
  m_errorLbl->setVisibleInLayout(!error.isEmpty());
  markLayoutDirty();
}
void EntryRow::setOnTextChanged(std::function<void(const QString&)> cb) { m_onTextChanged = std::move(cb); }
void EntryRow::setOnApply(std::function<void(const QString&)> cb) { m_onApply = std::move(cb); }

// SpinRow
SpinRow::SpinRow(QQuickItem* parent) : ActionRow(parent) {
  auto* group = new ButtonGroup();
  group->setControlHeight(32.0);

  m_decBtn = new Button();
  m_decBtn->setIcon(IconId::Minus);
  m_decBtn->setIconSize(13.0);
  m_decBtn->setVariant(ButtonVariant::Ghost);
  m_decBtn->setRadius(0.0);
  m_decBtn->setControlHeight(30.0);
  m_decBtn->setFixedWidth(30.0);
  m_decBtn->setOnClick([this]() { stepBy(-m_step); });
  group->addSegment(m_decBtn, 0.0);

  auto* valCell = new FlexItem(FlexDirection::Row);
  valCell->setAlign(FlexAlign::Center);
  valCell->setJustify(FlexJustify::Center);
  valCell->setBackground(ColorRole::SurfaceHigh, 0.0);
  valCell->setFixedWidth(64.0);
  valCell->setFixedHeight(30.0);

  m_valLbl = new Label();
  m_valLbl->setFontSize(Tokens::Type::BodySm);
  m_valLbl->setFontWeight(QFont::Medium);
  m_valLbl->setColorRole(ColorRole::Text);
  m_valLbl->setTextAlign(TextAlign::Center);
  valCell->addChild(m_valLbl, 0.0);
  group->addSegment(valCell, 0.0);

  m_incBtn = new Button();
  m_incBtn->setIcon(IconId::Plus);
  m_incBtn->setIconSize(13.0);
  m_incBtn->setVariant(ButtonVariant::Ghost);
  m_incBtn->setRadius(0.0);
  m_incBtn->setControlHeight(30.0);
  m_incBtn->setFixedWidth(30.0);
  m_incBtn->setOnClick([this]() { stepBy(m_step); });
  group->addSegment(m_incBtn, 0.0);

  addSuffix(group);
  syncValue();
}

void SpinRow::setRange(double minVal, double maxVal) {
  m_min = std::min(minVal, maxVal);
  m_max = std::max(minVal, maxVal);
  m_value = std::clamp(m_value, m_min, m_max);
  syncValue();
}
void SpinRow::setStep(double step) { m_step = std::max(1e-6, std::abs(step)); }
void SpinRow::setDecimals(int decimals) { m_decimals = std::clamp(decimals, 0, 6); syncValue(); }
void SpinRow::setUnitSuffix(const QString& suffix) { m_suffix = suffix; syncValue(); }
void SpinRow::setValue(double value) { m_value = std::clamp(value, m_min, m_max); syncValue(); }
void SpinRow::setOnValueChanged(std::function<void(double)> cb) { m_onValueChanged = std::move(cb); }

void SpinRow::stepBy(double delta) {
  const double next = std::clamp(m_value + delta, m_min, m_max);
  if (std::abs(next - m_value) < 1e-9) return;
  m_value = next;
  syncValue();
  if (m_onValueChanged) m_onValueChanged(m_value);
}

void SpinRow::syncValue() {
  const QString num = QString::number(m_value, 'f', m_decimals);
  m_valLbl->setText(m_suffix.isEmpty() ? num : (num + m_suffix));
  m_decBtn->setEnabled(m_value > m_min + 1e-9);
  m_incBtn->setEnabled(m_value < m_max - 1e-9);
}

// SliderRow
SliderRow::SliderRow(QQuickItem* parent)
    : ActionRow(parent) {
  auto* box = new FlexItem(FlexDirection::Row);
  box->setAlign(FlexAlign::Center);
  box->setSpacing(10.0);

  m_slider = new Slider();
  m_slider->setImplicitWidth(200.0);
  m_slider->setWidth(200.0);
  m_slider->setOnValueChanged([this](double v) {
    syncReadout();
    if (m_onValueChanged) m_onValueChanged(v);
  });
  box->addChild(m_slider, 0.0);

  m_valLbl = new Label();
  m_valLbl->setFontSize(Tokens::Type::BodySm);
  m_valLbl->setFontWeight(QFont::Medium);
  m_valLbl->setColorRole(ColorRole::TextMuted);
  m_valLbl->setTextAlign(TextAlign::End);
  m_valLbl->setFixedWidth(40.0);
  box->addChild(m_valLbl, 0.0);

  addSuffix(box);
  syncReadout();
}

void SliderRow::setRange(double minVal, double maxVal) { m_slider->setRange(minVal, maxVal); syncReadout(); }
void SliderRow::setStep(double step) { m_slider->setStep(step); }
void SliderRow::setUnitSuffix(const QString& suffix) { m_suffix = suffix; syncReadout(); }
void SliderRow::setDecimals(int decimals) { m_decimals = std::clamp(decimals, 0, 4); syncReadout(); }
void SliderRow::setSliderWidth(qreal width) {
  const qreal w = std::max<qreal>(80.0, width);
  m_slider->setImplicitWidth(w);
  m_slider->setWidth(w);
  markLayoutDirty();
}
void SliderRow::setValue(double value) { m_slider->setValue(value); syncReadout(); }
double SliderRow::value() const noexcept { return m_slider->value(); }
void SliderRow::setOnValueChanged(std::function<void(double)> cb) { m_onValueChanged = std::move(cb); }

void SliderRow::syncReadout() {
  const QString num = QString::number(m_slider->value(), 'f', m_decimals);
  m_valLbl->setText(m_suffix.isEmpty() ? num : (num + m_suffix));
}

// ColorRow
ColorRow::ColorRow(QQuickItem* parent) : ActionRow(parent) {
  m_swatchRow = new FlexItem(FlexDirection::Row);
  m_swatchRow->setAlign(FlexAlign::Center);
  m_swatchRow->setSpacing(6.0);
  addSuffix(m_swatchRow);
}

void ColorRow::setColors(const std::vector<QColor>& colors) {
  m_colors = colors;
  if (m_selected >= static_cast<int>(m_colors.size())) m_selected = 0;
  rebuildSwatches();
}

void ColorRow::setSelectedIndex(int index) {
  if (index < 0 || index >= static_cast<int>(m_colors.size())) return;
  if (m_selected == index) return;
  m_selected = index;
  rebuildSwatches();
}

QColor ColorRow::selectedColor() const {
  if (m_selected < 0 || m_selected >= static_cast<int>(m_colors.size())) return {};
  return m_colors[m_selected];
}

void ColorRow::setOnSelected(std::function<void(int, const QColor&)> cb) { m_onSelected = std::move(cb); }

void ColorRow::rebuildSwatches() {
  m_swatchRow->clearChildren();
  for (int i = 0; i < static_cast<int>(m_colors.size()); ++i) {
    const QColor col = m_colors[i];
    auto* sw = new SwatchCircle(col, i == m_selected, [this, i, col]() {
      m_selected = i;
      rebuildSwatches();
      if (m_onSelected) m_onSelected(i, col);
    });
    m_swatchRow->addChild(sw, 0.0);
  }
}

// ExpanderRow
ExpanderRow::ExpanderRow(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  m_header = new ActionRow();
  m_header->setActivatable(true);
  m_header->setOnActivated([this]() { setExpanded(!m_expanded); });

  m_enableSwitch = new Switch();
  m_enableSwitch->setVisible(false);
  m_enableSwitch->setOnToggled([this](bool on) {
    if (m_onEnableToggled) m_onEnableToggled(on);
  });
  m_header->addSuffix(m_enableSwitch);

  m_chevron = new Icon();
  m_chevron->setIcon(IconId::ChevR);
  m_chevron->setSize(15.0);
  m_chevron->setColorRole(ColorRole::TextMuted);
  m_chevron->setTransformOrigin(QQuickItem::Center);
  m_header->addSuffix(m_chevron);
  addChild(m_header, 0.0);

  m_bodyDivider = new Divider(false);
  m_bodyDivider->setOpacity(0.38);
  m_bodyDivider->setVisible(false);
  addChild(m_bodyDivider, 0.0);

  m_body = new FlexItem(FlexDirection::Column);
  m_body->setBackground(ColorRole::SurfaceLow, 0.0);
  m_body->setClip(true);
  m_body->setVisibleInLayout(false);
  addChild(m_body, 0.0);
}

void ExpanderRow::setTitle(const QString& title) { m_header->setTitle(title); }
void ExpanderRow::setSubtitle(const QString& subtitle) { m_header->setSubtitle(subtitle); }
void ExpanderRow::setIcon(IconId icon, ColorRole role) { m_header->setIcon(icon, role); }
void ExpanderRow::setExpanded(bool expanded) {
  if (m_expanded == expanded) return;
  m_expanded = expanded;
  syncExpanded();
  if (m_onExpandedChanged) m_onExpandedChanged(m_expanded);
}
void ExpanderRow::setShowEnableSwitch(bool show) {
  m_enableSwitch->setVisible(show);
  m_header->markLayoutDirty();
}
void ExpanderRow::setEnableSwitchChecked(bool checked) { m_enableSwitch->setChecked(checked); }
bool ExpanderRow::isEnableSwitchChecked() const noexcept { return m_enableSwitch->isChecked(); }

void ExpanderRow::addRow(QQuickItem* row) {
  if (!row) return;
  if (m_rowCount > 0) {
    auto* divWrap = new FlexItem(FlexDirection::Row);
    divWrap->setPadding(0.0, Tokens::Space::Lg);
    auto* d = new Divider(false);
    d->setOpacity(0.35);
    divWrap->addChild(d, 1.0);
    m_body->addChild(divWrap, 0.0);
  }
  auto* indentWrap = new FlexItem(FlexDirection::Row);
  indentWrap->setPadding(0.0, 8.0);
  indentWrap->addChild(row, 1.0);
  m_body->addChild(indentWrap, 0.0);
  ++m_rowCount;
  syncExpanded();
}

void ExpanderRow::clearRows() {
  m_body->clearChildren();
  m_rowCount = 0;
  m_expanded = false;
  syncExpanded();
}
void ExpanderRow::setOnExpandedChanged(std::function<void(bool)> cb) { m_onExpandedChanged = std::move(cb); }
void ExpanderRow::setOnEnableToggled(std::function<void(bool)> cb) { m_onEnableToggled = std::move(cb); }

void ExpanderRow::syncExpanded() {
  const bool showBody = m_expanded && m_rowCount > 0;
  const qreal targetRot = m_expanded ? 90.0 : 0.0;
  const bool canAnim = isVisible() && window() != nullptr && width() > 0.0;

  if (canAnim) {
    QPointer<Icon> chev(m_chevron);
    detail::animateScalar(this, "exp_chev", m_chevron->rotation(), targetRot, 190, QEasingCurve::OutCubic,
                          [chev](qreal r) { if (chev) chev->setRotation(r); });

    QPointer<ExpanderRow> self(this);
    QPointer<FlexItem> body(m_body);
    QPointer<Divider> div(m_bodyDivider);
    if (showBody) {
      m_bodyDivider->setVisible(true);
      m_body->setFixedHeight(0.0);
      m_body->setVisibleInLayout(true);
      m_body->setWidth(width());
      m_body->relayout(true);
      const qreal fullH = std::max<qreal>(1.0, m_body->implicitHeight());
      const qreal startH = std::clamp(m_body->height(), 0.0, fullH);
      m_body->setFixedHeight(startH);
      detail::animateScalar(
          this, "exp_body", startH, fullH, 200, QEasingCurve::OutCubic,
          [self, body, fullH](qreal h) {
            if (!self || !body) return;
            body->setFixedHeight(h);
            body->setOpacity(std::clamp(h / fullH, 0.0, 1.0));
            self->markLayoutDirty();
          },
          [self, body]() {
            if (!self || !body) return;
            body->setFixedHeight(0.0);
            body->setOpacity(1.0);
            self->markLayoutDirty();
          });
    } else if (m_body->isVisible()) {
      const qreal startH = std::max<qreal>(1.0, m_body->height() > 0.0 ? m_body->height() : m_body->implicitHeight());
      detail::animateScalar(
          this, "exp_body", startH, 0.0, 180, QEasingCurve::OutCubic,
          [self, body, startH](qreal h) {
            if (!self || !body) return;
            body->setFixedHeight(std::max<qreal>(0.01, h));
            body->setOpacity(std::clamp(h / startH, 0.0, 1.0));
            self->markLayoutDirty();
          },
          [self, body, div]() {
            if (!self || !body) return;
            body->setFixedHeight(0.0);
            body->setOpacity(1.0);
            body->setVisibleInLayout(false);
            if (div) div->setVisible(false);
            self->markLayoutDirty();
          });
    } else {
      m_bodyDivider->setVisible(false);
      m_body->setVisibleInLayout(false);
    }
  } else {
    detail::stopTaggedAnim(this, "exp_chev");
    detail::stopTaggedAnim(this, "exp_body");
    m_chevron->setRotation(targetRot);
    m_bodyDivider->setVisible(showBody);
    m_body->setFixedHeight(0.0);
    m_body->setOpacity(1.0);
    m_body->setVisibleInLayout(showBody);
    markLayoutDirty();
  }
}

// ButtonRow
ButtonRow::ButtonRow(QQuickItem* parent)
    : FlexItem(FlexDirection::Row, parent) {
  setAlign(FlexAlign::Center);
  setJustify(FlexJustify::Center);
  setSpacing(Tokens::Space::Sm);
  setPadding(12.0, Tokens::Space::Lg);
  setMinHeight(48.0);
  setBackground(ColorRole::Transparent, 0.0);
  setHoverRole(ColorRole::HoverOverlay);

  m_startIc = new Icon();
  m_startIc->setSize(16.0);
  m_startIc->setVisibleInLayout(false);
  addChild(m_startIc, 0.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::Body);
  m_titleLbl->setFontWeight(QFont::Medium);
  addChild(m_titleLbl, 0.0);

  m_endIc = new Icon();
  m_endIc->setSize(15.0);
  m_endIc->setVisibleInLayout(false);
  addChild(m_endIc, 0.0);

  setOnClick([this]() {
    if (m_enabled && m_onActivated) m_onActivated();
  });
  connect(&Theme::instance(), &Theme::changed, this, &ButtonRow::syncTheme);
  syncTheme();
}

void ButtonRow::setTitle(const QString& title) { m_titleLbl->setText(title); }
void ButtonRow::setStartIcon(IconId icon) { m_startIc->setIcon(icon); m_startIc->setVisibleInLayout(icon != IconId::None); }
void ButtonRow::setEndIcon(IconId icon) { m_endIc->setIcon(icon); m_endIc->setVisibleInLayout(icon != IconId::None); }
void ButtonRow::setTone(RowTone tone) { m_tone = tone; syncTheme(); }
void ButtonRow::setEnabled(bool enabled) {
  m_enabled = enabled;
  setOpacity(enabled ? 1.0 : Tokens::Opacity::Disabled);
  setHoverRole(enabled ? ColorRole::HoverOverlay : ColorRole::Transparent);
}
void ButtonRow::setOnActivated(std::function<void()> cb) { m_onActivated = std::move(cb); }

void ButtonRow::syncTheme() {
  const ColorRole fg = (m_tone == RowTone::Suggested)   ? ColorRole::Accent
                     : (m_tone == RowTone::Destructive) ? ColorRole::Danger
                                                        : ColorRole::Text;
  m_titleLbl->setColorRole(fg);
  m_startIc->setColorRole(fg);
  m_endIc->setColorRole(fg);
}

// PreferencesGroup & PreferencesPage
PreferencesGroup::PreferencesGroup(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  setSpacing(Tokens::Space::Sm);

  m_headerRow = new FlexItem(FlexDirection::Row);
  m_headerRow->setAlign(FlexAlign::Center);
  m_headerRow->setSpacing(Tokens::Space::Md);
  m_headerRow->setPadding(0.0, 4.0);
  m_headerRow->setVisibleInLayout(false);

  m_headerTexts = new FlexItem(FlexDirection::Column);
  m_headerTexts->setSpacing(2.0);
  m_headerRow->addChild(m_headerTexts, 1.0);

  m_titleLbl = new Label();
  m_titleLbl->setFontSize(Tokens::Type::Body);
  m_titleLbl->setFontWeight(QFont::DemiBold);
  m_titleLbl->setColorRole(ColorRole::Text);
  m_titleLbl->setVisibleInLayout(false);
  m_headerTexts->addChild(m_titleLbl, 0.0);

  m_descLbl = new Label();
  m_descLbl->setFontSize(Tokens::Type::Label);
  m_descLbl->setColorRole(ColorRole::TextMuted);
  m_descLbl->setElide(TextElide::Right);
  m_descLbl->setVisibleInLayout(false);
  m_headerTexts->addChild(m_descLbl, 0.0);
  addChild(m_headerRow, 0.0);

  m_card = new FlexItem(FlexDirection::Column);
  m_card->setBackground(ColorRole::Surface, Tokens::Radius::Card);
  m_card->setClip(true);
  addChild(m_card, 0.0);
}

void PreferencesGroup::setTitle(const QString& title) {
  const bool want = !title.isEmpty();
  m_titleLbl->setProperty("_lerpWantVis", want);
  m_titleLbl->setText(title);
  m_titleLbl->setVisibleInLayout(want);
  syncHeaderVisibility();
}

void PreferencesGroup::setDescription(const QString& desc) {
  const bool want = !desc.isEmpty();
  m_descLbl->setProperty("_lerpWantVis", want);
  m_descLbl->setText(desc);
  m_descLbl->setVisibleInLayout(want);
  syncHeaderVisibility();
}

void PreferencesGroup::setHeaderSuffix(QQuickItem* suffix) {
  if (m_headerSuffix == suffix) return;
  if (m_headerSuffix) {
    m_headerRow->removeChild(m_headerSuffix);
    m_headerSuffix->deleteLater();
  }
  m_headerSuffix = suffix;
  if (m_headerSuffix) m_headerRow->addChild(m_headerSuffix, 0.0);
  syncHeaderVisibility();
}

void PreferencesGroup::addRow(QQuickItem* row) {
  if (!row) return;
  if (m_rowCount > 0) {
    auto* d = new Divider(false);
    d->setOpacity(Tokens::Opacity::MutedSep);
    m_card->addChild(d, 0.0);
  }
  m_card->addChild(row, 0.0);
  if (auto* fl = qobject_cast<FlexItem*>(row)) {
    m_rowItems.emplace_back(fl);
  }
  ++m_rowCount;
  syncRowRadii();
  markLayoutDirty();
}

void PreferencesGroup::clearRows() {
  m_card->clearChildren();
  m_rowItems.clear();
  m_rowCount = 0;
  markLayoutDirty();
}

void PreferencesGroup::syncRowRadii() {
  std::vector<FlexItem*> live;
  live.reserve(m_rowItems.size());
  for (const auto& r : m_rowItems) {
    if (r) live.push_back(r.data());
  }
  const std::size_t n = live.size();
  constexpr qreal kR = Tokens::Radius::Card;
  for (std::size_t i = 0; i < n; ++i) {
    const qreal top = (i == 0) ? kR : 0.0;
    const qreal bot = (i + 1 == n) ? kR : 0.0;
    live[i]->setCornerRadii(top, top, bot, bot);
  }
}

void PreferencesGroup::syncHeaderVisibility() {
  const bool any = m_titleLbl->property("_lerpWantVis").toBool()
                || m_descLbl->property("_lerpWantVis").toBool()
                || m_headerSuffix != nullptr;
  m_headerRow->setVisibleInLayout(any);
  markLayoutDirty();
}

PreferencesPage::PreferencesPage(QQuickItem* parent)
    : FlexItem(FlexDirection::Column, parent) {
  m_scroll = new ScrollView();
  m_scroll->setContentPadding(Tokens::Space::Xl, 0.0);
  m_scroll->setContentSpacing(0.0);
  addChild(m_scroll, 1.0);

  m_clamp = new Clamp();
  m_clamp->setMaximumSize(660.0);
  m_clamp->setTighteningThreshold(440.0);
  m_clamp->setPadding(0.0, Tokens::Space::Xl);

  m_stack = new FlexItem(FlexDirection::Column);
  m_stack->setSpacing(Tokens::Space::Xl);
  m_clamp->setChild(m_stack);
  m_scroll->content()->addChild(m_clamp, 0.0);
}

void PreferencesPage::setMaximumWidth(qreal maxPx) { m_clamp->setMaximumSize(maxPx); }
void PreferencesPage::addGroup(PreferencesGroup* group) { if (group) m_stack->addChild(group, 0.0); }
void PreferencesPage::addWidget(QQuickItem* item) { if (item) m_stack->addChild(item, 0.0); }
void PreferencesPage::scrollToTop() { m_scroll->scrollToTop(); }


} // namespace lerp::kit
