#pragma once

#include "lerp/kit/Widgets.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QPointer>
#include <QQuickItem>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace lerp::kit::ui {

namespace detail {

inline void addSegmentToButtonGroup(kit::ButtonGroup* grp, const Child& c) {
  if (grp && c.item) grp->addSegment(c.item, c.flexGrow);
}

} // namespace detail

// Interactive Controls

class Chip final : public NodeBuilder<Chip, kit::Chip> {
public:
  explicit Chip(const QString& label = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Chip, kit::Chip>(new kit::Chip(parent)) {
    if (!label.isEmpty()) m_item->setText(label);
  }

  template <SignalOf<QString> S>
  explicit Chip(const S& labelSig, QQuickItem* parent = nullptr)
      : NodeBuilder<Chip, kit::Chip>(new kit::Chip(parent)) {
    text(labelSig);
  }

  Chip& text(const QString& t) { m_item->setText(t); return *this; }
  template <SignalOf<QString> S>
  Chip& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Chip* w, const QString& v) { w->setText(v); });
    return *this;
  }

  Chip& icon(IconId id) { m_item->setIcon(id); return *this; }
  template <SignalOf<IconId> S>
  Chip& icon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Chip* w, IconId id) { w->setIcon(id); });
    return *this;
  }

  Chip& checkable(bool on = true) { m_item->setCheckable(on); return *this; }

  Chip& checked(bool on) { m_item->setChecked(on); return *this; }
  template <SignalOf<bool> S>
  Chip& checked(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Chip* w, bool v) { w->setChecked(v); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  Chip& bindChecked(S state) {
    m_item->setCheckable(true);
    detail::bindTwoWay(
        m_item, std::move(state), m_onToggled,
        [](kit::Chip* w, auto cb) { w->setOnToggled(std::move(cb)); },
        [](kit::Chip* w, bool v) { w->setChecked(v); });
    return *this;
  }

  Chip& closable(bool on = true) { m_item->setClosable(on); return *this; }
  Chip& onClicked(std::function<void()> cb) { m_item->setOnClicked(std::move(cb)); return *this; }

  Chip& onToggled(std::function<void(bool)> cb) {
    m_onToggled.add(std::move(cb));
    m_item->setOnToggled(m_onToggled);
    return *this;
  }

  Chip& onClosed(std::function<void()> cb) { m_item->setOnClosed(std::move(cb)); return *this; }

private:
  detail::CallbackSlot<bool> m_onToggled;
};

class ShortcutLabel final : public NodeBuilder<ShortcutLabel, kit::ShortcutLabel> {
public:
  explicit ShortcutLabel(const QString& sequence = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<ShortcutLabel, kit::ShortcutLabel>(new kit::ShortcutLabel(parent)) {
    if (!sequence.isEmpty()) m_item->setShortcut(sequence);
  }

  explicit ShortcutLabel(const QStringList& keyList, QQuickItem* parent = nullptr)
      : NodeBuilder<ShortcutLabel, kit::ShortcutLabel>(new kit::ShortcutLabel(parent)) {
    m_item->setKeys(keyList);
  }

  ShortcutLabel& shortcut(const QString& seq) { m_item->setShortcut(seq); return *this; }
  template <SignalOf<QString> S>
  ShortcutLabel& shortcut(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ShortcutLabel* w, const QString& v) { w->setShortcut(v); });
    return *this;
  }

  ShortcutLabel& keys(const QStringList& list) { m_item->setKeys(list); return *this; }
  template <SignalOf<QStringList> S>
  ShortcutLabel& keys(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ShortcutLabel* w, const QStringList& v) { w->setKeys(v); });
    return *this;
  }
};

class SearchField final : public NodeBuilder<SearchField, kit::SearchField> {
public:
  explicit SearchField(const QString& placeholderText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<SearchField, kit::SearchField>(new kit::SearchField(parent)) {
    if (!placeholderText.isEmpty()) m_item->setPlaceholder(placeholderText);
  }

  SearchField& placeholder(const QString& p) { m_item->setPlaceholder(p); return *this; }
  template <SignalOf<QString> S>
  SearchField& placeholder(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SearchField* w, const QString& v) { w->setPlaceholder(v); });
    return *this;
  }

  SearchField& text(const QString& t) { m_item->setText(t); return *this; }
  template <SignalOf<QString> S>
  SearchField& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SearchField* w, const QString& v) {
      if (w->text() != v) w->setText(v);
    });
    return *this;
  }

  template <WritableSignalOf<QString> S>
  SearchField& bindText(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onTextChanged,
        [](kit::SearchField* w, auto cb) { w->setOnTextChanged(std::move(cb)); },
        [](kit::SearchField* w, const QString& v) {
          if (w->text() != v) w->setText(v);
        });
    return *this;
  }

  SearchField& matchCount(int cur, int total) {
    m_item->setMatchCount(cur, total);
    return *this;
  }

  template <SignalOf<int> S1, SignalOf<int> S2>
  SearchField& matchCount(const S1& curSig, const S2& totalSig) {
    auto counts = std::make_shared<std::pair<int, int>>(
        static_cast<int>(curSig.peek()), static_cast<int>(totalSig.peek()));
    QPointer<kit::SearchField> safe(m_item);
    QObject* scope = detail::reactiveScope(m_item);
    if (auto* w = safe.data()) {
      w->setMatchCount(counts->first, counts->second);
    }
    curSig.observe(
        scope,
        [safe, counts](int cur) {
          counts->first = cur;
          if (auto* w = safe.data()) w->setMatchCount(counts->first, counts->second);
        },
        false);
    totalSig.observe(
        scope,
        [safe, counts](int total) {
          counts->second = total;
          if (auto* w = safe.data()) w->setMatchCount(counts->first, counts->second);
        },
        false);
    return *this;
  }

  SearchField& showNavigation(bool show = true) { m_item->setShowNavigation(show); return *this; }
  SearchField& showZeroMatches(bool show = true) { m_item->setShowZeroMatches(show); return *this; }

  SearchField& onTextChanged(std::function<void(const QString&)> cb) {
    m_onTextChanged.add(std::move(cb));
    m_item->setOnTextChanged(m_onTextChanged);
    return *this;
  }

  SearchField& onAccepted(std::function<void()> cb) { m_item->setOnAccepted(std::move(cb)); return *this; }
  SearchField& onKeyPressed(std::function<bool(int, Qt::KeyboardModifiers)> cb) {
    m_item->setOnKeyPressed(std::move(cb));
    return *this;
  }
  SearchField& onNext(std::function<void()> cb) { m_item->setOnNext(std::move(cb)); return *this; }
  SearchField& onPrev(std::function<void()> cb) { m_item->setOnPrev(std::move(cb)); return *this; }

private:
  detail::CallbackSlot<const QString&> m_onTextChanged;
};

class SplitButton final : public NodeBuilder<SplitButton, kit::SplitButton> {
public:
  explicit SplitButton(const QString& label = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<SplitButton, kit::SplitButton>(new kit::SplitButton(parent)) {
    if (!label.isEmpty()) m_item->setText(label);
  }

  template <SignalOf<QString> S>
  explicit SplitButton(const S& labelSig, QQuickItem* parent = nullptr)
      : NodeBuilder<SplitButton, kit::SplitButton>(new kit::SplitButton(parent)) {
    text(labelSig);
  }

  SplitButton& text(const QString& t) { m_item->setText(t); return *this; }
  template <SignalOf<QString> S>
  SplitButton& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SplitButton* w, const QString& v) { w->setText(v); });
    return *this;
  }

  SplitButton& icon(IconId id) { m_item->setIcon(id); return *this; }
  template <SignalOf<IconId> S>
  SplitButton& icon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SplitButton* w, IconId id) { w->setIcon(id); });
    return *this;
  }

  SplitButton& variant(ButtonVariant v) { m_item->setVariant(v); return *this; }
  SplitButton& controlHeight(qreal h) { m_item->setControlHeight(h); return *this; }

  SplitButton& menuItems(std::vector<MenuItem> items) {
    m_item->setMenuItems(std::move(items));
    return *this;
  }
  template <SignalOf<std::vector<MenuItem>> S>
  SplitButton& menuItems(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::SplitButton* w, const std::vector<MenuItem>& items) {
      w->setMenuItems(items);
    });
    return *this;
  }

  SplitButton& onClick(std::function<void()> cb) { m_item->setOnClick(std::move(cb)); return *this; }
};

class ButtonGroup final : public NodeBuilder<ButtonGroup, kit::ButtonGroup> {
public:
  explicit ButtonGroup(QQuickItem* parent = nullptr)
      : NodeBuilder<ButtonGroup, kit::ButtonGroup>(new kit::ButtonGroup(parent)) {}

  ButtonGroup& controlHeight(qreal h) { m_item->setControlHeight(h); return *this; }
  ButtonGroup& segment(const Child& c) { detail::addSegmentToButtonGroup(m_item, c); return *this; }

  template <typename... Items>
  ButtonGroup& segments(Items&&... items) {
    (detail::addSegmentToButtonGroup(m_item, Child(std::forward<Items>(items))), ...);
    return *this;
  }

  template <typename... Items>
  ButtonGroup& children(Items&&... items) {
    (detail::addSegmentToButtonGroup(m_item, Child(std::forward<Items>(items))), ...);
    return *this;
  }
};

class ToggleGroup final : public NodeBuilder<ToggleGroup, kit::ToggleGroup> {
public:
  explicit ToggleGroup(QQuickItem* parent = nullptr)
      : NodeBuilder<ToggleGroup, kit::ToggleGroup>(new kit::ToggleGroup(parent)) {}

  ToggleGroup& options(const std::vector<kit::ToggleGroup::Option>& opts) {
    m_item->setOptions(opts);
    return *this;
  }
  ToggleGroup& options(const std::vector<QString>& labels) {
    std::vector<kit::ToggleGroup::Option> opts;
    opts.reserve(labels.size());
    for (const QString& label : labels) {
      opts.push_back(kit::ToggleGroup::Option{label, label, IconId::None});
    }
    m_item->setOptions(opts);
    return *this;
  }
  template <SignalOf<std::vector<kit::ToggleGroup::Option>> S>
  ToggleGroup& options(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ToggleGroup* w, const std::vector<kit::ToggleGroup::Option>& opts) {
      w->setOptions(opts);
    });
    return *this;
  }

  ToggleGroup& multiSelect(bool multi = true) { m_item->setMultiSelect(multi); return *this; }

  ToggleGroup& selectedIndex(int idx, bool selected = true) {
    m_item->setSelectedIndex(idx, selected);
    return *this;
  }
  template <SignalOf<int> S>
  ToggleGroup& selectedIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ToggleGroup* w, int idx) { w->setSelectedIndex(idx, true); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  ToggleGroup& bindIndex(S state) {
    detail::bindTwoWay(
        m_item, std::move(state), m_onChanged,
        [](kit::ToggleGroup* w, auto cb) { w->setOnChanged(std::move(cb)); },
        [](kit::ToggleGroup* w, int idx) { w->setSelectedIndex(idx, true); },
        [](const std::vector<int>& indices) {
          return indices.empty() ? -1 : indices.front();
        });
    return *this;
  }

  template <WritableSignalOf<std::vector<int>> S>
  ToggleGroup& bindIndices(S state) {
    m_item->setMultiSelect(true);
    detail::bindTwoWay(
        m_item, std::move(state), m_onChanged,
        [](kit::ToggleGroup* w, auto cb) { w->setOnChanged(std::move(cb)); },
        [](kit::ToggleGroup* w, const std::vector<int>& desired) {
          const auto current = w->selectedIndices();
          for (int idx : current) {
            if (std::find(desired.begin(), desired.end(), idx) == desired.end()) {
              w->setSelectedIndex(idx, false);
            }
          }
          for (int idx : desired) {
            if (std::find(current.begin(), current.end(), idx) == current.end()) {
              w->setSelectedIndex(idx, true);
            }
          }
        });
    return *this;
  }

  ToggleGroup& onChanged(std::function<void(const std::vector<int>&)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->setOnChanged(m_onChanged);
    return *this;
  }

private:
  detail::CallbackSlot<const std::vector<int>&> m_onChanged;
};

using Search = SearchField;
using SplitBtn = SplitButton;

} // namespace lerp::kit::ui
