#pragma once

#include "lerp/kit/Widgets.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QColor>
#include <QQuickItem>
#include <QString>

#include <functional>
#include <utility>
#include <vector>

namespace lerp::kit::ui {

namespace detail {

inline void addChildToPrefsPage(kit::PreferencesPage* page, const Child& c) {
  if (!page || !c.item) return;
  if (auto* grp = qobject_cast<kit::PreferencesGroup*>(c.item)) {
    page->addGroup(grp);
  } else {
    page->addWidget(c.item);
  }
}

inline void addRowToPrefsGroup(kit::PreferencesGroup* grp, const Child& c) {
  if (grp && c.item) grp->addRow(c.item);
}

inline void addRowToExpander(kit::ExpanderRow* exp, const Child& c) {
  if (exp && c.item) exp->addRow(c.item);
}

} // namespace detail

// Preferences & Form Rows

template <typename Derived, typename RowT>
class ActionRowBuilderBase : public NodeBuilder<Derived, RowT> {
public:
  using NodeBuilder<Derived, RowT>::NodeBuilder;

  Derived& title(const QString& t) { this->m_item->setTitle(t); return this->self(); }
  template <SignalOf<QString> S>
  Derived& title(const S& sig) {
    detail::bindSignal(this->m_item, sig, [](RowT* w, const QString& v) { w->setTitle(v); });
    return this->self();
  }

  Derived& subtitle(const QString& s) { this->m_item->setSubtitle(s); return this->self(); }
  template <SignalOf<QString> S>
  Derived& subtitle(const S& sig) {
    detail::bindSignal(this->m_item, sig, [](RowT* w, const QString& v) { w->setSubtitle(v); });
    return this->self();
  }

  Derived& icon(IconId id, ColorRole role = ColorRole::TextMuted) {
    this->m_item->setIcon(id, role);
    return this->self();
  }
  template <SignalOf<IconId> S>
  Derived& icon(const S& sig, ColorRole role = ColorRole::TextMuted) {
    detail::bindSignal(this->m_item, sig, [role](RowT* w, IconId id) { w->setIcon(id, role); });
    return this->self();
  }

  Derived& activatable(bool on = true) { this->m_item->setActivatable(on); return this->self(); }
  Derived& chevron(bool show = true) { this->m_item->setShowChevron(show); return this->self(); }

  Derived& enabled(bool on) { this->m_item->setEnabled(on); return this->self(); }
  template <SignalOf<bool> S>
  Derived& enabled(const S& sig) {
    detail::bindSignal(this->m_item, sig, [](RowT* w, bool v) { w->setEnabled(v); });
    return this->self();
  }

  Derived& prefix(const Child& c) {
    if (c.item) this->m_item->addPrefix(c.item);
    return this->self();
  }

  Derived& suffix(const Child& c) {
    if (c.item) this->m_item->addSuffix(c.item);
    return this->self();
  }

  Derived& onActivated(std::function<void()> cb) {
    this->m_item->setOnActivated(std::move(cb));
    return this->self();
  }
};

class PreferencesPage final : public NodeBuilder<PreferencesPage, kit::PreferencesPage> {
public:
  explicit PreferencesPage(QQuickItem* parent = nullptr)
      : NodeBuilder<PreferencesPage, kit::PreferencesPage>(new kit::PreferencesPage(parent)) {}

  PreferencesPage& maxWidth(qreal maxPx) { m_item->setMaximumWidth(maxPx); return *this; }
  PreferencesPage& child(const Child& c) { detail::addChildToPrefsPage(m_item, c); return *this; }

  template <typename... Children>
  PreferencesPage& groups(Children&&... kids) {
    (detail::addChildToPrefsPage(m_item, Child(std::forward<Children>(kids))), ...);
    return *this;
  }

  template <typename... Children>
  PreferencesPage& children(Children&&... kids) {
    (detail::addChildToPrefsPage(m_item, Child(std::forward<Children>(kids))), ...);
    return *this;
  }
};

class PreferencesGroup final : public NodeBuilder<PreferencesGroup, kit::PreferencesGroup> {
public:
  explicit PreferencesGroup(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<PreferencesGroup, kit::PreferencesGroup>(new kit::PreferencesGroup(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit PreferencesGroup(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<PreferencesGroup, kit::PreferencesGroup>(new kit::PreferencesGroup(parent)) {
    title(titleSig);
  }

  PreferencesGroup& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  PreferencesGroup& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::PreferencesGroup* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  PreferencesGroup& description(const QString& d) { m_item->setDescription(d); return *this; }
  template <SignalOf<QString> S>
  PreferencesGroup& description(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::PreferencesGroup* w, const QString& v) { w->setDescription(v); });
    return *this;
  }

  PreferencesGroup& headerSuffix(const Child& c) { m_item->setHeaderSuffix(c.item); return *this; }
  PreferencesGroup& row(const Child& c) { detail::addRowToPrefsGroup(m_item, c); return *this; }

  template <typename... Rows>
  PreferencesGroup& rows(Rows&&... items) {
    (detail::addRowToPrefsGroup(m_item, Child(std::forward<Rows>(items))), ...);
    return *this;
  }

  template <typename... Rows>
  PreferencesGroup& children(Rows&&... items) {
    (detail::addRowToPrefsGroup(m_item, Child(std::forward<Rows>(items))), ...);
    return *this;
  }
};

class ActionRow final : public ActionRowBuilderBase<ActionRow, kit::ActionRow> {
public:
  explicit ActionRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<ActionRow, kit::ActionRow>(new kit::ActionRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit ActionRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<ActionRow, kit::ActionRow>(new kit::ActionRow(parent)) {
    title(titleSig);
  }
};

class SwitchRow final : public ActionRowBuilderBase<SwitchRow, kit::SwitchRow> {
public:
  explicit SwitchRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<SwitchRow, kit::SwitchRow>(new kit::SwitchRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit SwitchRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<SwitchRow, kit::SwitchRow>(new kit::SwitchRow(parent)) {
    title(titleSig);
  }

  SwitchRow& checked(bool on) { m_item->setChecked(on); return *this; }
  template <SignalOf<bool> S>
  SwitchRow& checked(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SwitchRow* w, bool v) { w->setChecked(v); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  SwitchRow& bindChecked(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onToggled,
        [](kit::SwitchRow* w, auto cb) { w->setOnToggled(std::move(cb)); },
        [](kit::SwitchRow* w, bool v) { w->setChecked(v); });
    return *this;
  }

  SwitchRow& onToggled(std::function<void(bool)> cb) {
    m_onToggled.add(std::move(cb));
    m_item->setOnToggled(m_onToggled);
    return *this;
  }

private:
  detail::CallbackSlot<bool> m_onToggled;
};

class CheckRow final : public ActionRowBuilderBase<CheckRow, kit::CheckRow> {
public:
  explicit CheckRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<CheckRow, kit::CheckRow>(new kit::CheckRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit CheckRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<CheckRow, kit::CheckRow>(new kit::CheckRow(parent)) {
    title(titleSig);
  }

  CheckRow& checked(bool on) { m_item->setChecked(on); return *this; }
  template <SignalOf<bool> S>
  CheckRow& checked(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::CheckRow* w, bool v) { w->setChecked(v); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  CheckRow& bindChecked(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onToggled,
        [](kit::CheckRow* w, auto cb) { w->setOnToggled(std::move(cb)); },
        [](kit::CheckRow* w, bool v) { w->setChecked(v); });
    return *this;
  }

  CheckRow& onToggled(std::function<void(bool)> cb) {
    m_onToggled.add(std::move(cb));
    m_item->setOnToggled(m_onToggled);
    return *this;
  }

private:
  detail::CallbackSlot<bool> m_onToggled;
};

class ComboRow final : public ActionRowBuilderBase<ComboRow, kit::ComboRow> {
public:
  explicit ComboRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<ComboRow, kit::ComboRow>(new kit::ComboRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit ComboRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<ComboRow, kit::ComboRow>(new kit::ComboRow(parent)) {
    title(titleSig);
  }

  ComboRow& options(const std::vector<QString>& opts) { m_item->setOptions(opts); return *this; }
  template <SignalOf<std::vector<QString>> S>
  ComboRow& options(const S& sig) {
    detail::bindSignal(
        m_item, sig, [](kit::ComboRow* w, const std::vector<QString>& opts) { w->setOptions(opts); });
    return *this;
  }

  ComboRow& selectedIndex(int idx) { m_item->setSelectedIndex(idx); return *this; }
  template <SignalOf<int> S>
  ComboRow& selectedIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ComboRow* w, int idx) { w->setSelectedIndex(idx); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  ComboRow& bindIndex(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onChanged,
        [](kit::ComboRow* w, auto cb) { w->setOnChanged(std::move(cb)); },
        [](kit::ComboRow* w, int idx) { w->setSelectedIndex(idx); });
    return *this;
  }

  ComboRow& comboWidth(qreal w) { m_item->setComboWidth(w); return *this; }

  ComboRow& onChanged(std::function<void(int)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->setOnChanged(m_onChanged);
    return *this;
  }

private:
  detail::CallbackSlot<int> m_onChanged;
};

class EntryRow final : public NodeBuilder<EntryRow, kit::EntryRow> {
public:
  explicit EntryRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<EntryRow, kit::EntryRow>(new kit::EntryRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit EntryRow(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<EntryRow, kit::EntryRow>(new kit::EntryRow(parent)) {
    title(titleSig);
  }

  EntryRow& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  EntryRow& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::EntryRow* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  EntryRow& text(const QString& t) { m_item->setText(t); return *this; }
  template <SignalOf<QString> S>
  EntryRow& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::EntryRow* w, const QString& v) {
      if (w->text() != v) w->setText(v);
    });
    return *this;
  }

  template <WritableSignalOf<QString> S>
  EntryRow& bindText(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onTextChanged,
        [](kit::EntryRow* w, auto cb) { w->setOnTextChanged(std::move(cb)); },
        [](kit::EntryRow* w, const QString& v) {
          if (w->text() != v) w->setText(v);
        });
    return *this;
  }

  EntryRow& placeholder(const QString& p) { m_item->setPlaceholder(p); return *this; }
  EntryRow& passwordMode(bool on = true) { m_item->setPasswordMode(on); return *this; }
  EntryRow& showApply(bool show = true) { m_item->setShowApplyButton(show); return *this; }

  EntryRow& errorText(const QString& err) { m_item->setErrorText(err); return *this; }
  template <SignalOf<QString> S>
  EntryRow& errorText(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::EntryRow* w, const QString& v) { w->setErrorText(v); });
    return *this;
  }

  EntryRow& onTextChanged(std::function<void(const QString&)> cb) {
    m_onTextChanged.add(std::move(cb));
    m_item->setOnTextChanged(m_onTextChanged);
    return *this;
  }

  EntryRow& onApply(std::function<void(const QString&)> cb) {
    m_item->setOnApply(std::move(cb));
    return *this;
  }

private:
  detail::CallbackSlot<const QString&> m_onTextChanged;
};

class SpinRow final : public ActionRowBuilderBase<SpinRow, kit::SpinRow> {
public:
  explicit SpinRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<SpinRow, kit::SpinRow>(new kit::SpinRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit SpinRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<SpinRow, kit::SpinRow>(new kit::SpinRow(parent)) {
    title(titleSig);
  }

  SpinRow& range(double minVal, double maxVal) { m_item->setRange(minVal, maxVal); return *this; }
  SpinRow& step(double s) { m_item->setStep(s); return *this; }
  SpinRow& decimals(int d) { m_item->setDecimals(d); return *this; }
  SpinRow& unitSuffix(const QString& s) { m_item->setUnitSuffix(s); return *this; }

  SpinRow& value(double v) { m_item->setValue(v); return *this; }
  template <SignalOf<double> S>
  SpinRow& value(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SpinRow* w, double v) { w->setValue(v); });
    return *this;
  }

  template <WritableSignalOf<double> S>
  SpinRow& bindValue(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onValueChanged,
        [](kit::SpinRow* w, auto cb) { w->setOnValueChanged(std::move(cb)); },
        [](kit::SpinRow* w, double v) { w->setValue(v); });
    return *this;
  }

  SpinRow& onValueChanged(std::function<void(double)> cb) {
    m_onValueChanged.add(std::move(cb));
    m_item->setOnValueChanged(m_onValueChanged);
    return *this;
  }

private:
  detail::CallbackSlot<double> m_onValueChanged;
};

class SliderRow final : public ActionRowBuilderBase<SliderRow, kit::SliderRow> {
public:
  explicit SliderRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<SliderRow, kit::SliderRow>(new kit::SliderRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit SliderRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<SliderRow, kit::SliderRow>(new kit::SliderRow(parent)) {
    title(titleSig);
  }

  SliderRow& range(double minVal, double maxVal) { m_item->setRange(minVal, maxVal); return *this; }
  SliderRow& step(double s) { m_item->setStep(s); return *this; }
  SliderRow& decimals(int d) { m_item->setDecimals(d); return *this; }
  SliderRow& unitSuffix(const QString& s) { m_item->setUnitSuffix(s); return *this; }
  SliderRow& sliderWidth(qreal w) { m_item->setSliderWidth(w); return *this; }

  SliderRow& value(double v) { m_item->setValue(v); return *this; }
  template <SignalOf<double> S>
  SliderRow& value(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SliderRow* w, double v) { w->setValue(v); });
    return *this;
  }

  template <WritableSignalOf<double> S>
  SliderRow& bindValue(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onValueChanged,
        [](kit::SliderRow* w, auto cb) { w->setOnValueChanged(std::move(cb)); },
        [](kit::SliderRow* w, double v) { w->setValue(v); });
    return *this;
  }

  SliderRow& onValueChanged(std::function<void(double)> cb) {
    m_onValueChanged.add(std::move(cb));
    m_item->setOnValueChanged(m_onValueChanged);
    return *this;
  }

private:
  detail::CallbackSlot<double> m_onValueChanged;
};

class ColorRow final : public ActionRowBuilderBase<ColorRow, kit::ColorRow> {
public:
  explicit ColorRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<ColorRow, kit::ColorRow>(new kit::ColorRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit ColorRow(const S& titleSig, QQuickItem* parent = nullptr)
      : ActionRowBuilderBase<ColorRow, kit::ColorRow>(new kit::ColorRow(parent)) {
    title(titleSig);
  }

  ColorRow& colors(const std::vector<QColor>& list) { m_item->setColors(list); return *this; }
  template <SignalOf<std::vector<QColor>> S>
  ColorRow& colors(const S& sig) {
    detail::bindSignal(
        m_item, sig, [](kit::ColorRow* w, const std::vector<QColor>& list) { w->setColors(list); });
    return *this;
  }

  ColorRow& selectedIndex(int idx) { m_item->setSelectedIndex(idx); return *this; }
  template <SignalOf<int> S>
  ColorRow& selectedIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ColorRow* w, int idx) { w->setSelectedIndex(idx); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  ColorRow& bindIndex(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onSelected,
        [](kit::ColorRow* w, auto cb) { w->setOnSelected(std::move(cb)); },
        [](kit::ColorRow* w, int idx) { w->setSelectedIndex(idx); },
        [](int idx, const QColor&) { return idx; });
    return *this;
  }

  ColorRow& onSelected(std::function<void(int, const QColor&)> cb) {
    m_onSelected.add(std::move(cb));
    m_item->setOnSelected(m_onSelected);
    return *this;
  }

private:
  detail::CallbackSlot<int, const QColor&> m_onSelected;
};

class ExpanderRow final : public NodeBuilder<ExpanderRow, kit::ExpanderRow> {
public:
  explicit ExpanderRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<ExpanderRow, kit::ExpanderRow>(new kit::ExpanderRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit ExpanderRow(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<ExpanderRow, kit::ExpanderRow>(new kit::ExpanderRow(parent)) {
    title(titleSig);
  }

  ExpanderRow& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  ExpanderRow& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ExpanderRow* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  ExpanderRow& subtitle(const QString& s) { m_item->setSubtitle(s); return *this; }
  template <SignalOf<QString> S>
  ExpanderRow& subtitle(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ExpanderRow* w, const QString& v) { w->setSubtitle(v); });
    return *this;
  }

  ExpanderRow& icon(IconId id, ColorRole role = ColorRole::TextMuted) {
    m_item->setIcon(id, role);
    return *this;
  }
  template <SignalOf<IconId> S>
  ExpanderRow& icon(const S& sig, ColorRole role = ColorRole::TextMuted) {
    detail::bindSignal(m_item, sig, [role](kit::ExpanderRow* w, IconId id) { w->setIcon(id, role); });
    return *this;
  }

  ExpanderRow& expanded(bool on) { m_item->setExpanded(on); return *this; }
  template <SignalOf<bool> S>
  ExpanderRow& expanded(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ExpanderRow* w, bool v) { w->setExpanded(v); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  ExpanderRow& bindExpanded(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onExpanded,
        [](kit::ExpanderRow* w, auto cb) { w->setOnExpandedChanged(std::move(cb)); },
        [](kit::ExpanderRow* w, bool v) { w->setExpanded(v); });
    return *this;
  }

  ExpanderRow& showEnableSwitch(bool show = true) { m_item->setShowEnableSwitch(show); return *this; }

  ExpanderRow& enableChecked(bool on) { m_item->setEnableSwitchChecked(on); return *this; }
  template <SignalOf<bool> S>
  ExpanderRow& enableChecked(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ExpanderRow* w, bool v) { w->setEnableSwitchChecked(v); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  ExpanderRow& bindEnableChecked(S state) {
    m_item->setShowEnableSwitch(true);
    detail::bindTwoWay(
        m_item, std::move(state), m_onEnable,
        [](kit::ExpanderRow* w, auto cb) { w->setOnEnableToggled(std::move(cb)); },
        [](kit::ExpanderRow* w, bool v) { w->setEnableSwitchChecked(v); });
    return *this;
  }

  ExpanderRow& row(const Child& c) { detail::addRowToExpander(m_item, c); return *this; }

  template <typename... Rows>
  ExpanderRow& rows(Rows&&... items) {
    (detail::addRowToExpander(m_item, Child(std::forward<Rows>(items))), ...);
    return *this;
  }

  template <typename... Children>
  ExpanderRow& children(Children&&... items) {
    (detail::addRowToExpander(m_item, Child(std::forward<Children>(items))), ...);
    return *this;
  }

  ExpanderRow& onExpandedChanged(std::function<void(bool)> cb) {
    m_onExpanded.add(std::move(cb));
    m_item->setOnExpandedChanged(m_onExpanded);
    return *this;
  }

  ExpanderRow& onEnableToggled(std::function<void(bool)> cb) {
    m_onEnable.add(std::move(cb));
    m_item->setOnEnableToggled(m_onEnable);
    return *this;
  }

private:
  detail::CallbackSlot<bool> m_onExpanded;
  detail::CallbackSlot<bool> m_onEnable;
};

class ButtonRow final : public NodeBuilder<ButtonRow, kit::ButtonRow> {
public:
  explicit ButtonRow(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<ButtonRow, kit::ButtonRow>(new kit::ButtonRow(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit ButtonRow(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<ButtonRow, kit::ButtonRow>(new kit::ButtonRow(parent)) {
    title(titleSig);
  }

  ButtonRow& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  ButtonRow& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ButtonRow* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  ButtonRow& startIcon(IconId id) { m_item->setStartIcon(id); return *this; }
  template <SignalOf<IconId> S>
  ButtonRow& startIcon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ButtonRow* w, IconId id) { w->setStartIcon(id); });
    return *this;
  }

  ButtonRow& endIcon(IconId id) { m_item->setEndIcon(id); return *this; }
  template <SignalOf<IconId> S>
  ButtonRow& endIcon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ButtonRow* w, IconId id) { w->setEndIcon(id); });
    return *this;
  }

  ButtonRow& tone(RowTone t) { m_item->setTone(t); return *this; }
  template <SignalOf<RowTone> S>
  ButtonRow& tone(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ButtonRow* w, RowTone t) { w->setTone(t); });
    return *this;
  }

  ButtonRow& enabled(bool on) { m_item->setEnabled(on); return *this; }
  template <SignalOf<bool> S>
  ButtonRow& enabled(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ButtonRow* w, bool v) { w->setEnabled(v); });
    return *this;
  }

  ButtonRow& onActivated(std::function<void()> cb) {
    m_item->setOnActivated(std::move(cb));
    return *this;
  }
};

using PrefsPage = PreferencesPage;
using PrefsGroup = PreferencesGroup;
using Row = ActionRow;

} // namespace lerp::kit::ui
