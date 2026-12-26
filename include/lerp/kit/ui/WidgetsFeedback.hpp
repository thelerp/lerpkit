#pragma once

#include "lerp/kit/Widgets.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QColor>
#include <QImage>
#include <QQuickItem>
#include <QString>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace lerp::kit::ui {

// StatusPage, Messaging & Feedback

class Banner final : public NodeBuilder<Banner, kit::Banner> {
public:
  explicit Banner(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Banner, kit::Banner>(new kit::Banner(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit Banner(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<Banner, kit::Banner>(new kit::Banner(parent)) {
    title(titleSig);
  }

  Banner& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  Banner& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Banner* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  Banner& icon(IconId id) { m_item->setIcon(id); return *this; }
  template <SignalOf<IconId> S>
  Banner& icon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Banner* w, IconId id) { w->setIcon(id); });
    return *this;
  }

  Banner& tone(MessageTone t) { m_item->setTone(t); return *this; }
  template <SignalOf<MessageTone> S>
  Banner& tone(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Banner* w, MessageTone v) { w->setTone(v); });
    return *this;
  }

  Banner& buttonLabel(const QString& label) { m_item->setButtonLabel(label); return *this; }
  template <SignalOf<QString> S>
  Banner& buttonLabel(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Banner* w, const QString& v) { w->setButtonLabel(v); });
    return *this;
  }

  Banner& dismissible(bool on = true) { m_item->setDismissible(on); return *this; }

  Banner& revealed(bool on) { m_item->setRevealed(on); return *this; }
  template <SignalOf<bool> S>
  Banner& revealed(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Banner* w, bool v) { w->setRevealed(v); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  Banner& bindRevealed(S state) {
    m_item->setDismissible(true);
    detail::bindTwoWay(
        m_item, std::move(state), m_onDismissed,
        [](kit::Banner* w, auto cb) { w->setOnDismissed(std::move(cb)); },
        [](kit::Banner* w, bool v) { w->setRevealed(v); },
        []() { return false; });
    return *this;
  }

  Banner& onButtonClicked(std::function<void()> cb) {
    m_item->setOnButtonClicked(std::move(cb));
    return *this;
  }

  Banner& onDismissed(std::function<void()> cb) {
    m_onDismissed.add(std::move(cb));
    m_item->setOnDismissed(m_onDismissed);
    return *this;
  }

private:
  detail::CallbackSlot<> m_onDismissed;
};

class InlineMessage final : public NodeBuilder<InlineMessage, kit::InlineMessage> {
public:
  explicit InlineMessage(const QString& textVal = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<InlineMessage, kit::InlineMessage>(new kit::InlineMessage(parent)) {
    if (!textVal.isEmpty()) m_item->setText(textVal);
  }

  template <SignalOf<QString> S>
  explicit InlineMessage(const S& textSig, QQuickItem* parent = nullptr)
      : NodeBuilder<InlineMessage, kit::InlineMessage>(new kit::InlineMessage(parent)) {
    text(textSig);
  }

  InlineMessage& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  InlineMessage& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::InlineMessage* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  InlineMessage& text(const QString& t) { m_item->setText(t); return *this; }
  template <SignalOf<QString> S>
  InlineMessage& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::InlineMessage* w, const QString& v) { w->setText(v); });
    return *this;
  }

  InlineMessage& tone(MessageTone t) { m_item->setTone(t); return *this; }
  template <SignalOf<MessageTone> S>
  InlineMessage& tone(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::InlineMessage* w, MessageTone v) { w->setTone(v); });
    return *this;
  }

  InlineMessage& icon(IconId id) { m_item->setIcon(id); return *this; }
  template <SignalOf<IconId> S>
  InlineMessage& icon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::InlineMessage* w, IconId id) { w->setIcon(id); });
    return *this;
  }

  InlineMessage& dismissible(bool on = true) { m_item->setDismissible(on); return *this; }

  InlineMessage& revealed(bool on) { m_item->setRevealed(on); return *this; }
  template <SignalOf<bool> S>
  InlineMessage& revealed(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::InlineMessage* w, bool v) { w->setRevealed(v); });
    return *this;
  }

  InlineMessage& action(const QString& label, std::function<void()> cb) {
    m_item->addAction(label, std::move(cb));
    return *this;
  }
};

class Avatar final : public NodeBuilder<Avatar, kit::Avatar> {
public:
  explicit Avatar(const QString& name = {}, qreal diameterPx = 40.0, QQuickItem* parent = nullptr)
      : NodeBuilder<Avatar, kit::Avatar>(new kit::Avatar(parent)) {
    if (!name.isEmpty()) m_item->setText(name);
    m_item->setSize(diameterPx);
  }

  template <SignalOf<QString> S>
  explicit Avatar(const S& nameSig, qreal diameterPx = 40.0, QQuickItem* parent = nullptr)
      : NodeBuilder<Avatar, kit::Avatar>(new kit::Avatar(parent)) {
    m_item->setSize(diameterPx);
    text(nameSig);
  }

  Avatar& text(const QString& name) { m_item->setText(name); return *this; }
  template <SignalOf<QString> S>
  Avatar& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Avatar* w, const QString& v) { w->setText(v); });
    return *this;
  }

  Avatar& image(const QImage& img) { m_item->setImage(img); return *this; }
  template <SignalOf<QImage> S>
  Avatar& image(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Avatar* w, const QImage& img) { w->setImage(img); });
    return *this;
  }

  Avatar& diameter(qreal px) { m_item->setSize(px); return *this; }
  Avatar& showInitials(bool show = true) { m_item->setShowInitials(show); return *this; }

  Avatar& customColor(const QColor& c) { m_item->setCustomColor(c); return *this; }
  template <SignalOf<QColor> S>
  Avatar& customColor(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Avatar* w, const QColor& c) { w->setCustomColor(c); });
    return *this;
  }
};

class StatusPage final : public NodeBuilder<StatusPage, kit::StatusPage> {
public:
  explicit StatusPage(const QString& titleText = {},
                  const QString& descText = {},
                  QQuickItem* parent = nullptr)
      : NodeBuilder<StatusPage, kit::StatusPage>(new kit::StatusPage(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
    if (!descText.isEmpty()) m_item->setDescription(descText);
  }

  template <SignalOf<QString> S>
  explicit StatusPage(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<StatusPage, kit::StatusPage>(new kit::StatusPage(parent)) {
    title(titleSig);
  }

  StatusPage& icon(IconId id, ColorRole role = ColorRole::TextMuted) {
    m_item->setIcon(id, role);
    return *this;
  }
  template <SignalOf<IconId> S>
  StatusPage& icon(const S& sig, ColorRole role = ColorRole::TextMuted) {
    detail::bindSignal(m_item, sig, [role](kit::StatusPage* w, IconId id) { w->setIcon(id, role); });
    return *this;
  }

  StatusPage& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  StatusPage& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::StatusPage* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  StatusPage& description(const QString& d) { m_item->setDescription(d); return *this; }
  template <SignalOf<QString> S>
  StatusPage& description(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::StatusPage* w, const QString& v) { w->setDescription(v); });
    return *this;
  }

  StatusPage& compact(bool on = true) { m_item->setCompact(on); return *this; }
  StatusPage& primaryAction(const QString& label, std::function<void()> cb) {
    m_item->setPrimaryAction(label, std::move(cb));
    return *this;
  }
  StatusPage& secondaryAction(const QString& label, std::function<void()> cb) {
    m_item->setSecondaryAction(label, std::move(cb));
    return *this;
  }
  StatusPage& extraChild(const Child& c) { m_item->setExtraChild(c.item); return *this; }
};

class ProgressBar final : public NodeBuilder<ProgressBar, kit::ProgressBar> {
public:
  explicit ProgressBar(QQuickItem* parent = nullptr)
      : NodeBuilder<ProgressBar, kit::ProgressBar>(new kit::ProgressBar(parent)) {}

  explicit ProgressBar(double ratio01, QQuickItem* parent = nullptr)
      : NodeBuilder<ProgressBar, kit::ProgressBar>(new kit::ProgressBar(parent)) {
    m_item->setFraction(ratio01);
  }

  template <SignalOf<double> S>
  explicit ProgressBar(const S& ratioSig, QQuickItem* parent = nullptr)
      : NodeBuilder<ProgressBar, kit::ProgressBar>(new kit::ProgressBar(parent)) {
    fraction(ratioSig);
  }

  ProgressBar& fraction(double ratio01) {
    m_item->setFraction(std::isfinite(ratio01) ? std::clamp(ratio01, 0.0, 1.0) : 0.0);
    return *this;
  }
  template <SignalOf<double> S>
  ProgressBar& fraction(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ProgressBar* w, double v) {
      w->setFraction(std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0);
    });
    return *this;
  }
  template <SignalOf<double> S>
  ProgressBar& fraction(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_progress_fraction", sig, anim,
        [](kit::ProgressBar* w) { return w->fraction(); },
        [](kit::ProgressBar* w, double v) { w->setFraction(v); },
        [](qreal v) noexcept { return std::isfinite(v) ? std::clamp<qreal>(v, 0.0, 1.0) : 0.0; });
    return *this;
  }

  ProgressBar& indeterminate(bool on = true) { m_item->setIndeterminate(on); return *this; }
  template <SignalOf<bool> S>
  ProgressBar& indeterminate(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ProgressBar* w, bool v) { w->setIndeterminate(v); });
    return *this;
  }

  ProgressBar& color(ColorRole role) { m_item->setColorRole(role); return *this; }
  template <SignalOf<ColorRole> S>
  ProgressBar& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ProgressBar* w, ColorRole role) { w->setColorRole(role); });
    return *this;
  }

  ProgressBar& barHeight(qreal h) { m_item->setBarHeight(h); return *this; }
  ProgressBar& showText(bool show = true) { m_item->setShowText(show); return *this; }

  ProgressBar& text(const QString& t) { m_item->setText(t); return *this; }
  template <SignalOf<QString> S>
  ProgressBar& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::ProgressBar* w, const QString& v) { w->setText(v); });
    return *this;
  }
};

class Spinner final : public NodeBuilder<Spinner, kit::Spinner> {
public:
  explicit Spinner(QQuickItem* parent = nullptr)
      : NodeBuilder<Spinner, kit::Spinner>(new kit::Spinner(parent)) {}

  explicit Spinner(qreal diameterPx, QQuickItem* parent = nullptr)
      : NodeBuilder<Spinner, kit::Spinner>(new kit::Spinner(parent)) {
    m_item->setSize(diameterPx);
  }

  Spinner& diameter(qreal px) { m_item->setSize(px); return *this; }
  Spinner& stroke(qreal px) { m_item->setStrokeWidth(px); return *this; }

  Spinner& color(ColorRole role) { m_item->setColorRole(role); return *this; }
  template <SignalOf<ColorRole> S>
  Spinner& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Spinner* w, ColorRole role) { w->setColorRole(role); });
    return *this;
  }

  Spinner& spinning(bool on) { m_item->setSpinning(on); return *this; }
  template <SignalOf<bool> S>
  Spinner& spinning(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Spinner* w, bool v) { w->setSpinning(v); });
    return *this;
  }
};

using InlineMsg = InlineMessage;
using Status = StatusPage;
using Progress = ProgressBar;

} // namespace lerp::kit::ui
