#pragma once

#include "lerp/kit/Widgets.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QImage>
#include <QQuickItem>
#include <QString>

#include <functional>
#include <utility>

namespace lerp::kit::ui {

namespace detail {

inline void addChildToWrap(kit::WrapBox* box, const Child& c) {
  if (box && c.item) box->addChild(c.item);
}

} // namespace detail

// Chrome & Responsive Layout

class WindowTitle final : public NodeBuilder<WindowTitle, kit::WindowTitle> {
public:
  explicit WindowTitle(const QString& titleText = {},
                 const QString& subtitleText = {},
                 QQuickItem* parent = nullptr)
      : NodeBuilder<WindowTitle, kit::WindowTitle>(new kit::WindowTitle(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
    if (!subtitleText.isEmpty()) m_item->setSubtitle(subtitleText);
  }

  template <SignalOf<QString> S>
  explicit WindowTitle(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<WindowTitle, kit::WindowTitle>(new kit::WindowTitle(parent)) {
    title(titleSig);
  }

  WindowTitle& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  WindowTitle& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::WindowTitle* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  WindowTitle& subtitle(const QString& s) { m_item->setSubtitle(s); return *this; }
  template <SignalOf<QString> S>
  WindowTitle& subtitle(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::WindowTitle* w, const QString& v) { w->setSubtitle(v); });
    return *this;
  }

  WindowTitle& subtitleElide(TextElide e) { m_item->setSubtitleElide(e); return *this; }

  WindowTitle& modified(bool on) { m_item->setModified(on); return *this; }
  template <SignalOf<bool> S>
  WindowTitle& modified(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::WindowTitle* w, bool v) { w->setModified(v); });
    return *this;
  }

  WindowTitle& align(FlexAlign a) { m_item->setAlign(a); return *this; }
};

class HeaderBar final : public NodeBuilder<HeaderBar, kit::HeaderBar> {
public:
  explicit HeaderBar(QQuickItem* parent = nullptr)
      : NodeBuilder<HeaderBar, kit::HeaderBar>(new kit::HeaderBar(parent)) {}

  HeaderBar& heightPx(qreal h) { m_item->setHeightPx(h); return *this; }
  HeaderBar& attachTo(Window* win, bool showControls = false) {
    m_item->attachToWindow(win, showControls);
    return *this;
  }

  template <typename... Children>
  HeaderBar& left(Children&&... kids) {
    (detail::addChildToFlex(m_item->left(), Child(std::forward<Children>(kids))), ...);
    return *this;
  }

  template <typename... Children>
  HeaderBar& center(Children&&... kids) {
    (detail::addChildToFlex(m_item->center(), Child(std::forward<Children>(kids))), ...);
    return *this;
  }

  template <typename... Children>
  HeaderBar& right(Children&&... kids) {
    (detail::addChildToFlex(m_item->right(), Child(std::forward<Children>(kids))), ...);
    return *this;
  }
};

class Clamp final : public NodeBuilder<Clamp, kit::Clamp> {
public:
  explicit Clamp(QQuickItem* parent = nullptr)
      : NodeBuilder<Clamp, kit::Clamp>(new kit::Clamp(parent)) {}

  explicit Clamp(qreal maxPx, QQuickItem* parent = nullptr)
      : NodeBuilder<Clamp, kit::Clamp>(new kit::Clamp(parent)) {
    m_item->setMaximumSize(maxPx);
  }

  Clamp& maxWidth(qreal maxPx) { m_item->setMaximumSize(maxPx); return *this; }
  Clamp& tighteningThreshold(qreal px) { m_item->setTighteningThreshold(px); return *this; }
  Clamp& padding(qreal v, qreal h) { m_item->setPadding(v, h); return *this; }
  Clamp& padding(qreal all) { m_item->setPadding(all, all); return *this; }
  Clamp& child(const Child& c) {
    if (c.item) m_item->setChild(c.item);
    return *this;
  }
};

class WrapBox final : public NodeBuilder<WrapBox, kit::WrapBox> {
public:
  explicit WrapBox(QQuickItem* parent = nullptr)
      : NodeBuilder<WrapBox, kit::WrapBox>(new kit::WrapBox(parent)) {}

  WrapBox& spacing(qreal h, qreal v = -1.0) { m_item->setSpacing(h, v); return *this; }
  WrapBox& padding(qreal v, qreal h) { m_item->setPadding(v, h); return *this; }
  WrapBox& padding(qreal all) { m_item->setPadding(all, all); return *this; }
  WrapBox& child(const Child& c) { detail::addChildToWrap(m_item, c); return *this; }

  template <typename... Children>
  WrapBox& children(Children&&... kids) {
    (detail::addChildToWrap(m_item, Child(std::forward<Children>(kids))), ...);
    return *this;
  }
};

class FormLayout final : public NodeBuilder<FormLayout, kit::FormLayout> {
public:
  explicit FormLayout(QQuickItem* parent = nullptr)
      : NodeBuilder<FormLayout, kit::FormLayout>(new kit::FormLayout(parent)) {}

  FormLayout& labelWidth(qreal px) { m_item->setLabelWidth(px); return *this; }
  FormLayout& section(const QString& titleText) { m_item->addSection(titleText); return *this; }

  FormLayout& row(const QString& label, const Child& field, qreal fieldGrow = 1.0) {
    if (field.item) m_item->addRow(label, field.item, fieldGrow);
    return *this;
  }

  FormLayout& separator() { m_item->addSeparator(); return *this; }
};

class Card final : public NodeBuilder<Card, kit::Card> {
public:
  explicit Card(const QString& titleText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Card, kit::Card>(new kit::Card(parent)) {
    if (!titleText.isEmpty()) m_item->setTitle(titleText);
  }

  template <SignalOf<QString> S>
  explicit Card(const S& titleSig, QQuickItem* parent = nullptr)
      : NodeBuilder<Card, kit::Card>(new kit::Card(parent)) {
    title(titleSig);
  }

  Card& title(const QString& t) { m_item->setTitle(t); return *this; }
  template <SignalOf<QString> S>
  Card& title(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Card* w, const QString& v) { w->setTitle(v); });
    return *this;
  }

  Card& subtitle(const QString& s) { m_item->setSubtitle(s); return *this; }
  template <SignalOf<QString> S>
  Card& subtitle(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Card* w, const QString& v) { w->setSubtitle(v); });
    return *this;
  }

  Card& icon(IconId id, ColorRole role = ColorRole::TextMuted) {
    m_item->setIcon(id, role);
    return *this;
  }
  template <SignalOf<IconId> S>
  Card& icon(const S& sig, ColorRole role = ColorRole::TextMuted) {
    detail::bindSignal(m_item, sig, [role](kit::Card* w, IconId id) { w->setIcon(id, role); });
    return *this;
  }

  Card& banner(const QImage& img, qreal heightPx = 128.0) {
    m_item->setBannerImage(img, heightPx);
    return *this;
  }
  template <SignalOf<QImage> S>
  Card& banner(const S& sig, qreal heightPx = 128.0) {
    detail::bindSignal(m_item, sig, [heightPx](kit::Card* w, const QImage& img) {
      w->setBannerImage(img, heightPx);
    });
    return *this;
  }

  Card& body(const Child& c) { m_item->setBody(c.item); return *this; }

  Card& footerAction(const QString& label, ButtonVariant variant, std::function<void()> cb) {
    m_item->addFooterAction(label, variant, std::move(cb));
    return *this;
  }
  Card& footerAction(const QString& label, std::function<void()> cb) {
    m_item->addFooterAction(label, ButtonVariant::Subtle, std::move(cb));
    return *this;
  }

  Card& onClick(std::function<void()> cb) { m_item->setClickable(std::move(cb)); return *this; }
};

using Header = HeaderBar;
using Title = WindowTitle;
using Wrap = WrapBox;

} // namespace lerp::kit::ui
