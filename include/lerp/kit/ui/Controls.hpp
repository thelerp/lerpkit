#pragma once

#include "lerp/kit/ui/Core.hpp"

namespace lerp::kit::ui {

// Leaf & control builders

class Text final : public NodeBuilder<Text, Label> {
public:
  explicit Text(const QString& value = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Text, Label>(new Label(parent)) {
    if (!value.isEmpty()) m_item->setText(value);
  }

  template <SignalOf<QString> S>
  explicit Text(const S& sig, QQuickItem* parent = nullptr)
      : NodeBuilder<Text, Label>(new Label(parent)) {
    text(sig);
  }

  Text& text(const QString& value) { m_item->setText(value); return *this; }

  template <SignalOf<QString> S>
  Text& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](Label* raw, const QString& v) { raw->setText(v); });
    return *this;
  }

  Text& font(int px, QFont::Weight w = QFont::Normal) {
    m_item->setFontSize(px);
    m_item->setFontWeight(w);
    return *this;
  }
  Text& fontSize(int px) { m_item->setFontSize(px); return *this; }
  Text& weight(QFont::Weight w) { m_item->setFontWeight(w); return *this; }
  Text& letterSpacing(qreal px) { m_item->setLetterSpacing(px); return *this; }
  Text& italic(bool on = true) { m_item->setItalic(on); return *this; }
  Text& mono(bool on = true) { m_item->setMonospace(on); return *this; }
  Text& color(ColorRole role) { m_item->setColorRole(role); return *this; }
  Text& color(const QColor& c) { m_item->setCustomColor(c); return *this; }

  template <SignalOf<QColor> S>
  Text& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](Label* raw, const QColor& c) { raw->setCustomColor(c); });
    return *this;
  }

  template <SignalOf<ColorRole> S>
  Text& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](Label* raw, ColorRole role) { raw->setColorRole(role); });
    return *this;
  }

  Text& align(TextAlign a) { m_item->setTextAlign(a); return *this; }
  Text& elide(TextElide e) { m_item->setElide(e); return *this; }
  Text& maxLines(int n) { m_item->setMaxLines(n); return *this; }
  Text& wrap(bool on = true) { m_item->setWrap(on); return *this; }
  Text& fixedWidth(qreal w) { m_item->setFixedWidth(w); return *this; }
};

class Icon final : public NodeBuilder<Icon, kit::Icon> {
public:
  explicit Icon(IconId id = IconId::None, QQuickItem* parent = nullptr)
      : NodeBuilder<Icon, kit::Icon>(new kit::Icon(parent)) {
    if (id != IconId::None) m_item->setIcon(id);
  }

  template <SignalOf<IconId> S>
  explicit Icon(const S& idSig, QQuickItem* parent = nullptr)
      : NodeBuilder<Icon, kit::Icon>(new kit::Icon(parent)) {
    icon(idSig);
  }

  Icon& icon(IconId id) { m_item->setIcon(id); return *this; }

  template <SignalOf<IconId> S>
  Icon& icon(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Icon* raw, IconId id) { raw->setIcon(id); });
    return *this;
  }

  Icon& iconSize(qreal px) { m_item->setSize(px); return *this; }
  Icon& stroke(qreal w) { m_item->setStrokeWidth(w); return *this; }
  Icon& color(ColorRole role) { m_item->setColorRole(role); return *this; }
  Icon& color(const QColor& c) { m_item->setCustomColor(c); return *this; }

  template <SignalOf<QColor> S>
  Icon& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Icon* raw, const QColor& c) { raw->setCustomColor(c); });
    return *this;
  }

  template <SignalOf<ColorRole> S>
  Icon& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Icon* raw, ColorRole role) { raw->setColorRole(role); });
    return *this;
  }
};

class Glyph final : public NodeBuilder<Glyph, SystemGlyph> {
public:
  explicit Glyph(const QString& kindVal = {}, qreal px = 16.0, QQuickItem* parent = nullptr)
      : NodeBuilder<Glyph, SystemGlyph>(new SystemGlyph(parent)) {
    if (!kindVal.isEmpty()) m_item->setKind(kindVal);
    size(px, px);
  }

  template <SignalOf<QString> S>
  explicit Glyph(const S& kindSig, qreal px = 16.0, QQuickItem* parent = nullptr)
      : NodeBuilder<Glyph, SystemGlyph>(new SystemGlyph(parent)) {
    size(px, px);
    kind(kindSig);
  }

  Glyph& kind(const QString& k) { m_item->setKind(k); return *this; }

  template <SignalOf<QString> S>
  Glyph& kind(const S& sig) {
    detail::bindSignal(m_item, sig, [](SystemGlyph* raw, const QString& k) { raw->setKind(k); });
    return *this;
  }

  Glyph& glyphSize(qreal px) { return size(px, px); }
  Glyph& color(const QColor& c) { m_item->setColor(c); return *this; }
  Glyph& color(ColorRole role) {
    return onTheme([role](SystemGlyph* g) { g->setColor(resolveColor(role)); });
  }

  template <SignalOf<QColor> S>
  Glyph& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](SystemGlyph* raw, const QColor& c) { raw->setColor(c); });
    return *this;
  }

  template <SignalOf<ColorRole> S>
  Glyph& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](SystemGlyph* raw, ColorRole role) {
      raw->setColor(resolveColor(role));
    });
    QPointer<SystemGlyph> safe(m_item);
    lerp::kit::onTheme(detail::reactiveScope(m_item), [safe, sig]() {
      if (SystemGlyph* raw = safe.data()) raw->setColor(resolveColor(sig.peek()));
    }, /*fireImmediately=*/false);
    return *this;
  }

  Glyph& level(qreal v) { m_item->setLevel(v); return *this; }

  template <SignalOf<qreal> S>
  Glyph& level(const S& sig) {
    detail::bindSignal(m_item, sig, [](SystemGlyph* raw, qreal v) { raw->setLevel(v); });
    return *this;
  }

  Glyph& flag(bool f) { m_item->setFlag(f); return *this; }

  template <SignalOf<bool> S>
  Glyph& flag(const S& sig) {
    detail::bindSignal(m_item, sig, [](SystemGlyph* raw, bool f) { raw->setFlag(f); });
    return *this;
  }
};

class Img final : public NodeBuilder<Img, ImageItem> {
public:
  explicit Img(QQuickItem* parent = nullptr)
      : NodeBuilder<Img, ImageItem>(new ImageItem(parent)) {}

  Img& image(const QImage& img, bool mipmap = false) { m_item->setImage(img, mipmap); return *this; }

  template <SignalOf<QImage> S>
  Img& image(const S& sig, bool mipmap = false) {
    detail::bindSignal(m_item, sig, [mipmap](ImageItem* raw, const QImage& img) {
      raw->setImage(img, mipmap);
    });
    return *this;
  }

  Img& fillMode(ImageItem::FillMode mode) { m_item->setFillMode(mode); return *this; }
  Img& radius(qreal r) { m_item->setCornerRadius(r); return *this; }
  Img& onDprChanged(std::function<void()> cb) { m_item->setOnDprChanged(std::move(cb)); return *this; }
};

class Btn final : public NodeBuilder<Btn, Button> {
public:
  explicit Btn(const QString& label = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Btn, Button>(new Button(parent)) {
    if (!label.isEmpty()) m_item->setText(label);
  }

  explicit Btn(IconId iconId, QQuickItem* parent = nullptr)
      : NodeBuilder<Btn, Button>(new Button(parent)) {
    m_item->setIcon(iconId);
  }

  template <SignalOf<QString> S>
  explicit Btn(const S& labelSig, QQuickItem* parent = nullptr)
      : NodeBuilder<Btn, Button>(new Button(parent)) {
    text(labelSig);
  }

  Btn& text(const QString& t) { m_item->setText(t); return *this; }

  template <SignalOf<QString> S>
  Btn& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](Button* raw, const QString& t) { raw->setText(t); });
    return *this;
  }

  Btn& icon(IconId id) { m_item->setIcon(id); return *this; }

  template <SignalOf<IconId> S>
  Btn& icon(const S& sig) {
    detail::bindSignal(m_item, sig, [](Button* raw, IconId id) { raw->setIcon(id); });
    return *this;
  }

  Btn& iconSize(qreal px) { m_item->setIconSize(px); return *this; }
  Btn& font(int px, QFont::Weight w = QFont::Medium) { m_item->setFontSize(px); m_item->setFontWeight(w); return *this; }
  Btn& variant(ButtonVariant v) { m_item->setVariant(v); return *this; }

  template <SignalOf<ButtonVariant> S>
  Btn& variant(const S& sig) {
    detail::bindSignal(m_item, sig, [](Button* raw, ButtonVariant v) { raw->setVariant(v); });
    return *this;
  }

  Btn& radius(qreal r) { m_item->setRadius(r); return *this; }
  Btn& circular(bool c = true) { m_item->setCircular(c); return *this; }
  Btn& controlHeight(qreal h) { m_item->setControlHeight(h); return *this; }
  Btn& fixedWidth(qreal w) { m_item->setFixedWidth(w); return *this; }
  Btn& enabled(bool on) { m_item->setEnabled(on); return *this; }

  template <SignalOf<bool> S>
  Btn& enabled(const S& sig) {
    detail::bindSignal(m_item, sig, [](Button* raw, bool on) { raw->setEnabled(on); });
    return *this;
  }

  Btn& active(bool on) { m_item->setActive(on); return *this; }

  template <SignalOf<bool> S>
  Btn& active(const S& sig) {
    detail::bindSignal(m_item, sig, [](Button* raw, bool on) { raw->setActive(on); });
    return *this;
  }

  Btn& colors(const QColor& bgColor, const QColor& fgColor = {}) { m_item->setCustomColors(bgColor, fgColor); return *this; }
  Btn& onClick(std::function<void()> cb) { m_item->setOnClick(std::move(cb)); return *this; }
};

class Toggle final : public NodeBuilder<Toggle, Switch> {
public:
  explicit Toggle(QQuickItem* parent = nullptr)
      : NodeBuilder<Toggle, Switch>(new Switch(parent)) {}

  Toggle& checked(bool c) { m_item->setChecked(c); return *this; }

  template <SignalOf<bool> S>
  Toggle& checked(const S& sig) {
    detail::bindSignal(m_item, sig, [](Switch* raw, bool c) { raw->setChecked(c); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  Toggle& bindChecked(const S& sig) {
    detail::bindTwoWay(
        m_item, sig, m_onToggled,
        [](Switch* raw, auto cb) { raw->setOnToggled(std::move(cb)); },
        [](Switch* raw, bool c) {
          if (raw->isChecked() != c) raw->setChecked(c);
        });
    return *this;
  }

  Toggle& enabled(bool on) { m_item->setEnabled(on); return *this; }

  template <SignalOf<bool> S>
  Toggle& enabled(const S& sig) {
    detail::bindSignal(m_item, sig, [](Switch* raw, bool on) { raw->setEnabled(on); });
    return *this;
  }

  Toggle& onToggled(std::function<void(bool)> cb) {
    m_onToggled.add(std::move(cb));
    m_item->setOnToggled(m_onToggled);
    return *this;
  }

private:
  detail::CallbackSlot<bool> m_onToggled;
};

class Check final : public NodeBuilder<Check, CheckBox> {
public:
  explicit Check(const QString& label = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Check, CheckBox>(new CheckBox(parent)) {
    if (!label.isEmpty()) m_item->setText(label);
  }

  template <SignalOf<QString> S>
  explicit Check(const S& labelSig, QQuickItem* parent = nullptr)
      : NodeBuilder<Check, CheckBox>(new CheckBox(parent)) {
    text(labelSig);
  }

  Check& text(const QString& label) { m_item->setText(label); return *this; }

  template <SignalOf<QString> S>
  Check& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](CheckBox* raw, const QString& label) { raw->setText(label); });
    return *this;
  }

  Check& checked(bool c) { m_item->setChecked(c); return *this; }

  template <SignalOf<bool> S>
  Check& checked(const S& sig) {
    detail::bindSignal(m_item, sig, [](CheckBox* raw, bool c) { raw->setChecked(c); });
    return *this;
  }

  template <WritableSignalOf<bool> S>
  Check& bindChecked(const S& sig) {
    detail::bindTwoWay(
        m_item, sig, m_onToggled,
        [](CheckBox* raw, auto cb) { raw->setOnToggled(std::move(cb)); },
        [](CheckBox* raw, bool c) {
          if (raw->isChecked() != c) raw->setChecked(c);
        });
    return *this;
  }

  Check& enabled(bool on) { m_item->setEnabled(on); return *this; }

  template <SignalOf<bool> S>
  Check& enabled(const S& sig) {
    detail::bindSignal(m_item, sig, [](CheckBox* raw, bool on) { raw->setEnabled(on); });
    return *this;
  }

  Check& onToggled(std::function<void(bool)> cb) {
    m_onToggled.add(std::move(cb));
    m_item->setOnToggled(m_onToggled);
    return *this;
  }

private:
  detail::CallbackSlot<bool> m_onToggled;
};

class Capsule final : public NodeBuilder<Capsule, CapsuleSlider> {
public:
  explicit Capsule(CapsuleSlider::Style style = CapsuleSlider::Style::SlimHorizontal,
                   QQuickItem* parent = nullptr)
      : NodeBuilder<Capsule, CapsuleSlider>(new CapsuleSlider(style, parent)) {}

  Capsule& value(double v01) { m_item->setValue(v01); return *this; }

  template <SignalOf<double> S>
  Capsule& value(const S& sig) {
    detail::bindSignal(m_item, sig, [](CapsuleSlider* raw, double v) { raw->setValue(v); });
    return *this;
  }

  template <SignalOf<double> S>
  Capsule& value(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_capsule_val", sig, anim,
        [](CapsuleSlider* raw) { return raw->value(); },
        [](CapsuleSlider* raw, qreal v) { raw->setValue(static_cast<double>(v)); });
    return *this;
  }

  template <WritableSignalOf<double> S>
  Capsule& bindValue(const S& sig) {
    detail::bindTwoWay(
        m_item, sig, m_onChanged,
        [](CapsuleSlider* raw, auto cb) { raw->onChanged = std::move(cb); },
        [](CapsuleSlider* raw, double v) {
          if (raw->value() != v) raw->setValue(v);
        });
    return *this;
  }

  Capsule& colors(const QColor& track, const QColor& fill, const QColor& borderColor = {}) {
    m_item->setColors(track, fill, borderColor);
    return *this;
  }
  Capsule& radius(qreal r) { m_item->setCornerRadius(r); return *this; }

  Capsule& onChanged(std::function<void(double)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->onChanged = m_onChanged;
    return *this;
  }

  Capsule& onDragChanged(std::function<void(bool)> cb) { m_item->onDragChanged = std::move(cb); return *this; }

private:
  detail::CallbackSlot<double> m_onChanged;
};

class Slider final : public NodeBuilder<Slider, kit::Slider> {
public:
  explicit Slider(QQuickItem* parent = nullptr)
      : NodeBuilder<Slider, kit::Slider>(new kit::Slider(parent)) {}

  Slider& range(double minVal, double maxVal) { m_item->setRange(minVal, maxVal); return *this; }
  Slider& step(double s) { m_item->setStep(s); return *this; }
  Slider& value(double v) { m_item->setValue(v); return *this; }

  template <SignalOf<double> S>
  Slider& value(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Slider* raw, double v) { raw->setValue(v); });
    return *this;
  }

  template <SignalOf<double> S>
  Slider& value(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_slider_val", sig, anim,
        [](kit::Slider* raw) { return raw->value(); },
        [](kit::Slider* raw, qreal v) { raw->setValue(static_cast<double>(v)); });
    return *this;
  }

  template <WritableSignalOf<double> S>
  Slider& bindValue(const S& sig) {
    detail::bindTwoWay(
        m_item, sig, m_onChanged,
        [](kit::Slider* raw, auto cb) { raw->setOnValueChanged(std::move(cb)); },
        [](kit::Slider* raw, double v) {
          if (raw->value() != v) raw->setValue(v);
        });
    return *this;
  }

  Slider& enabled(bool on) { m_item->setEnabled(on); return *this; }

  template <SignalOf<bool> S>
  Slider& enabled(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::Slider* raw, bool on) { raw->setEnabled(on); });
    return *this;
  }

  Slider& onChanged(std::function<void(double)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->setOnValueChanged(m_onChanged);
    return *this;
  }

private:
  detail::CallbackSlot<double> m_onChanged;
};

class UsageBar final : public NodeBuilder<UsageBar, kit::UsageBar> {
public:
  explicit UsageBar(QQuickItem* parent = nullptr)
      : NodeBuilder<UsageBar, kit::UsageBar>(new kit::UsageBar(parent)) {}

  UsageBar& value(double ratio01) { m_item->setValue(ratio01); return *this; }

  template <SignalOf<double> S>
  UsageBar& value(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::UsageBar* raw, double v) {
      const double clean = std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0;
      raw->setValue(clean);
    });
    return *this;
  }

  template <SignalOf<double> S>
  UsageBar& value(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_usage_val", sig, anim,
        [](kit::UsageBar* raw) { return raw->value(); },
        [](kit::UsageBar* raw, qreal v) { raw->setValue(static_cast<double>(v)); },
        [](qreal v) noexcept -> qreal {
          return std::isfinite(v) ? std::clamp(v, qreal{0.0}, qreal{1.0}) : qreal{0.0};
        });
    return *this;
  }

  UsageBar& barHeight(qreal h) { m_item->setBarHeight(h); return *this; }
  UsageBar& fixedWidth(qreal w) { m_item->setFixedWidth(w); return *this; }
  UsageBar& color(ColorRole role) { m_item->setColorRole(role); return *this; }

  template <SignalOf<ColorRole> S>
  UsageBar& color(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::UsageBar* raw, ColorRole role) { raw->setColorRole(role); });
    return *this;
  }

  UsageBar& track(ColorRole role) { m_item->setTrackRole(role); return *this; }

  template <SignalOf<ColorRole> S>
  UsageBar& track(const S& sig) {
    detail::bindSignal(m_item, sig, [](kit::UsageBar* raw, ColorRole role) { raw->setTrackRole(role); });
    return *this;
  }
};

class Badge final : public NodeBuilder<Badge, FlexItem> {
public:
  explicit Badge(const QString& labelText = {},
                 ColorRole bgRole = ColorRole::SurfaceHigh,
                 ColorRole fgRole = ColorRole::TextMuted,
                 qreal cornerRadius = Tokens::Radius::Pill,
                 QQuickItem* parent = nullptr)
      : NodeBuilder<Badge, FlexItem>(nullptr) {
    const BadgeHandles handles = makeBadge(labelText, bgRole, fgRole, cornerRadius);
    m_item = handles.root;
    m_label = handles.label;
    if (parent) detail::attachToParent(m_item, parent);
  }

  template <SignalOf<QString> S>
  explicit Badge(const S& labelSig,
                 ColorRole bgRole = ColorRole::SurfaceHigh,
                 ColorRole fgRole = ColorRole::TextMuted,
                 qreal cornerRadius = Tokens::Radius::Pill,
                 QQuickItem* parent = nullptr)
      : Badge(QString{}, bgRole, fgRole, cornerRadius, parent) {
    text(labelSig);
  }

  [[nodiscard]] kit::Label* label() const noexcept { return m_label; }

  Badge& text(const QString& value) {
    if (m_label) m_label->setText(value);
    return *this;
  }

  template <SignalOf<QString> S>
  Badge& text(const S& sig) {
    detail::bindSignal(m_label, sig, [](kit::Label* raw, const QString& value) { raw->setText(value); });
    return *this;
  }

  Badge& color(ColorRole fgRole) {
    if (m_label) m_label->setColorRole(fgRole);
    return *this;
  }

  Badge& color(ColorRole bgRole, ColorRole fgRole) {
    m_item->setBackgroundRole(bgRole);
    if (m_label) m_label->setColorRole(fgRole);
    return *this;
  }

  template <SignalOf<ColorRole> S>
  Badge& color(const S& sig) {
    detail::bindSignal(m_label, sig, [](kit::Label* raw, ColorRole role) { raw->setColorRole(role); });
    return *this;
  }

  Badge& bg(ColorRole role, qreal r = Tokens::Radius::Pill) {
    m_item->setBackground(role, r);
    return *this;
  }

  template <SignalOf<ColorRole> S>
  Badge& bg(const S& sig, qreal r = Tokens::Radius::Pill) {
    detail::bindSignal(m_item, sig, [r](FlexItem* raw, ColorRole role) { raw->setBackground(role, r); });
    return *this;
  }

private:
  kit::Label* m_label = nullptr;
};

class Combo final : public NodeBuilder<Combo, ComboBox> {
public:
  explicit Combo(QQuickItem* parent = nullptr)
      : NodeBuilder<Combo, ComboBox>(new ComboBox(parent)) {}

  explicit Combo(const std::vector<QString>& opts, QQuickItem* parent = nullptr)
      : NodeBuilder<Combo, ComboBox>(new ComboBox(parent)) {
    m_item->setOptions(opts);
  }

  Combo& options(const std::vector<QString>& opts) { m_item->setOptions(opts); return *this; }

  template <SignalOf<std::vector<QString>> S>
  Combo& options(const S& sig) {
    detail::bindSignal(m_item, sig, [](ComboBox* raw, const std::vector<QString>& opts) {
      raw->setOptions(opts);
    });
    return *this;
  }

  Combo& selectedIndex(int idx) { m_item->setSelectedIndex(idx); return *this; }

  template <SignalOf<int> S>
  Combo& selectedIndex(const S& sig) {
    detail::bindSignal(m_item, sig, [](ComboBox* raw, int idx) { raw->setSelectedIndex(idx); });
    return *this;
  }

  template <WritableSignalOf<int> S>
  Combo& bindIndex(const S& sig) {
    detail::bindTwoWay(
        m_item, sig, m_onChanged,
        [](ComboBox* raw, auto cb) { raw->setOnChanged(std::move(cb)); },
        [](ComboBox* raw, int idx) {
          if (raw->selectedIndex() != idx) raw->setSelectedIndex(idx);
        });
    return *this;
  }

  Combo& controlHeight(qreal h) { m_item->setControlHeight(h); return *this; }
  Combo& fixedWidth(qreal w) { m_item->setFixedWidth(w); return *this; }
  Combo& flat(bool on = true) { m_item->setFlat(on); return *this; }
  Combo& enabled(bool on) { m_item->setEnabled(on); return *this; }

  template <SignalOf<bool> S>
  Combo& enabled(const S& sig) {
    detail::bindSignal(m_item, sig, [](ComboBox* raw, bool on) { raw->setEnabled(on); });
    return *this;
  }

  Combo& onChanged(std::function<void(int)> cb) {
    m_onChanged.add(std::move(cb));
    m_item->setOnChanged(m_onChanged);
    return *this;
  }

private:
  detail::CallbackSlot<int> m_onChanged;
};

class Input final : public NodeBuilder<Input, TextField> {
public:
  explicit Input(const QString& placeholderText = {}, QQuickItem* parent = nullptr)
      : NodeBuilder<Input, TextField>(new TextField(parent)) {
    if (!placeholderText.isEmpty()) m_item->setPlaceholder(placeholderText);
  }

  Input& text(const QString& t) { m_item->setText(t); return *this; }

  template <SignalOf<QString> S>
  Input& text(const S& sig) {
    detail::bindSignal(m_item, sig, [](TextField* raw, const QString& t) {
      if (raw->text() != t) raw->setText(t);
    });
    return *this;
  }

  template <WritableSignalOf<QString> S>
  Input& bindText(const S& sig) {
    detail::bindTwoWay(
        m_item, sig, m_onTextChanged,
        [](TextField* raw, auto cb) { raw->setOnTextChanged(std::move(cb)); },
        [](TextField* raw, const QString& v) {
          if (raw->text() != v) raw->setText(v);
        });
    return *this;
  }

  Input& placeholder(const QString& p) { m_item->setPlaceholder(p); return *this; }

  template <SignalOf<QString> S>
  Input& placeholder(const S& sig) {
    detail::bindSignal(m_item, sig, [](TextField* raw, const QString& p) { raw->setPlaceholder(p); });
    return *this;
  }

  Input& leadingIcon(IconId id) { m_item->setLeadingIcon(id); return *this; }
  Input& borderless(bool b = true) { m_item->setBorderless(b); return *this; }
  Input& fontSize(int px) { m_item->setFontSize(px); return *this; }
  Input& controlHeight(qreal h) { m_item->setControlHeight(h); return *this; }

  Input& onTextChanged(std::function<void(const QString&)> cb) {
    m_onTextChanged.add(std::move(cb));
    m_item->setOnTextChanged(m_onTextChanged);
    return *this;
  }

  Input& onAccepted(std::function<void()> cb) { m_item->setOnAccepted(std::move(cb)); return *this; }
  Input& onKeyPressed(std::function<bool(int, Qt::KeyboardModifiers)> cb) { m_item->setOnKeyPressed(std::move(cb)); return *this; }

private:
  detail::CallbackSlot<const QString&> m_onTextChanged;
};

// Exact LerpKit class-name aliases for builders with shorter primary names.
using Label = Text;
using SystemGlyph = Glyph;
using Image = Img;
using Button = Btn;
using Switch = Toggle;
using CheckBox = Check;
using CapsuleSlider = Capsule;
using ComboBox = Combo;
using TextField = Input;

} // namespace lerp::kit::ui
