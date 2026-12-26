# LerpKit Declarative & Reactive C++23 UI Guide

Build composable, reactive, GPU-accelerated desktop UIs in **pure C++23** with **LerpKit `1.0.0`** — zero QML, zero V4 JS, zero virtual DOM diffing, and zero graphics limitations.

Every declarative builder (`ui::VStack`, `ui::SwitchRow`, `ui::ForEach`, ...) compiles directly to native `QQuickItem*` scene-graph nodes and `liblerpkit` controls.

---

## 1. Setup & Golden Rules

Include the single umbrella header:

```cpp
#include <lerp/kit/UI.hpp> // pulls in Reactive.hpp, Declarative.hpp, DeclarativeWidgets.hpp
```

Use this standard namespace preamble in `.cpp` files:

```cpp
using namespace lerp::kit;
namespace T = lerp::kit::Tokens;
```

> **CRITICAL — Always qualify `ui::...`:**
> **Never** write `using namespace lerp::kit::ui;` alongside `using namespace lerp::kit;`.
> Both namespaces use the exact widget names (`SwitchRow*` is the underlying `QQuickItem`, while `ui::SwitchRow()` is its declarative builder). Qualifying `ui::...` guarantees zero symbol collisions and makes UI trees instantly readable.

Mount any declarative tree onto a parent `QQuickItem*` (such as `window->contentItem()`, a `Panel` host, or a `FlexItem`) with `.mount(parent)`:

```cpp
QQuickItem* root =
    ui::VStack()
        .spacing(T::Space::Md)
        .padding(T::Space::Lg)
        .children(
            ui::Text(QStringLiteral("Hello LerpKit"))
                .font(T::Type::Title, QFont::DemiBold),
            ui::Btn(QStringLiteral("Continue"))
                .variant(ButtonVariant::Primary)
                .onClick([]() { /* ... */ }))
        .mount(parent);
```

---

## 2. Reactive Core (`Reactive.hpp`)

LerpKit ships an auto-tracking, lazy, glitch-free reactive graph (SolidJS / SwiftUI style) with automatic `QObject` lifetime scoping.

| Primitive | Purpose | Key Operations |
| :--- | :--- | :--- |
| `State<T>` | Cheaply copyable reactive state handle (shared graph storage). Satisfies `SignalOf<T>` and `WritableSignalOf<T>`. | `.get()` (tracked), `.peek()` (untracked), `.set(v)`, `.update([](T& v){...})`, `.binding()`, `.field(&S::m)`, `.map(fn)`, `.map(to, from)`, `.observe(owner, fn)` |
| `Computed<T>` | Lazy, memoized, glitch-free derived signal. Recomputes only when read and upstream dependencies actually changed. | `computed(owner, [&]{ return a.get() + b.get(); })`, `computed(fn)`, `.get()`, `.peek()`, `.map(fn)`, `.observe(owner, fn)` |
| `Binding<T>` | Two-way writable handle (`WritableSignalOf<T>`) for passing mutable slices/lenses to controls (`bindChecked`, `bindText`, `bindValue`, `bindIndex`). | `state.binding()`, `state.field(&Config::dark)`, `state.map(toU, fromU)`, `Binding<T>::make(get, set, obs)` |
| `effect(owner, fn)` | Auto-tracked side effect scoped to `owner`. Runs immediately, re-runs glitch-free on tracked changes, and invokes optional returned cleanup before re-runs and on `owner` destruction. | `effect(this, [s = m_count]{ ...; return []{ /* cleanup */ }; });` |
| `derive(owner, fn, deps...)` | Creates a reactive `State<R>` kept in sync with explicit upstream signals. | `auto sum = derive(this, [](int a, int b){ return a + b; }, m_a, m_b);` |
| `BatchScope` | RAII scope that coalesces multiple `.set(...)` calls so downstream `Computed`s, `effect`s, and UI bindings flush once on scope exit. | `{ BatchScope batch; a.set(1); b.set(2); }` |
| `untrack(fn)` | Evaluates `fn()` without recording dependencies in an enclosing `computed` or `effect`. | `auto snap = untrack([&]{ return s.get(); });` |
| `onTheme(owner, fn)` | Runs `fn(const Palette&)` or `fn()` immediately and on every `Theme::changed`, auto-disconnected when `owner` dies. | `onTheme(this, [this](const Palette& pal){ ... });` |

### Lenses & Struct Fields

Bind directly to fields of a struct or transform units two-way without manual glue:

```cpp
struct Appearance {
  bool darkMode = true;
  double radiusPx = 14.0;
  bool operator==(const Appearance&) const = default;
};

State<Appearance> prefs(Appearance{});

// Two-way field binding: mutating either updates the other (equality-deduplicated).
Binding<bool> darkBinding = prefs.field(&Appearance::darkMode);

// Two-way transforming lens (0.0..1.0 <-> 0..100%).
State<double> opacity01(0.85);
Binding<double> opacityPct = opacity01.map(
    [](double v) { return v * 100.0; },
    [](double pct) { return std::clamp(pct / 100.0, 0.0, 1.0); });
```

---

## 3. Copy-Paste Recipes

### 3.1 Preferences / Settings Page

```cpp
#include <lerp/kit/UI.hpp>

using namespace lerp::kit;
namespace T = lerp::kit::Tokens;

QQuickItem* buildAppearancePage(QQuickItem* parent) {
  State<bool> darkMode(Theme::instance().isDark());
  State<double> cornerRadius(14.0);
  State<int> scaleIdx(2);
  State<QString> profileName(QStringLiteral("Default"));

  auto profileError = computed(parent, [profileName]() {
    return profileName.get().trimmed().isEmpty()
        ? QStringLiteral("Profile name cannot be empty")
        : QString{};
  });

  return ui::PreferencesPage()
      .groups(
          ui::PreferencesGroup(QStringLiteral("Appearance"))
              .description(QStringLiteral("All changes apply live across Lerp."))
              .rows(
                  ui::SwitchRow(QStringLiteral("Dark Style"))
                      .subtitle(QStringLiteral("Neutral achromatic dark surfaces"))
                      .icon(IconId::Moon)
                      .bindChecked(darkMode)
                      .onToggled([](bool on) { Theme::instance().setDark(on); }),
                  ui::SpinRow(QStringLiteral("Corner Radius"))
                      .icon(IconId::Sliders)
                      .range(0.0, 24.0)
                      .step(1.0)
                      .decimals(0)
                      .unitSuffix(QStringLiteral(" px"))
                      .bindValue(cornerRadius),
                  ui::ComboRow(QStringLiteral("Display Scale"))
                      .icon(IconId::Monitor)
                      .options({QStringLiteral("100%"),
                                QStringLiteral("125%"),
                                QStringLiteral("150%")})
                      .bindIndex(scaleIdx)),
          ui::PreferencesGroup(QStringLiteral("Profile"))
              .rows(
                  ui::EntryRow(QStringLiteral("Name"))
                      .placeholder(QStringLiteral("Enter profile name"))
                      .bindText(profileName)
                      .errorText(profileError),
                  ui::ButtonRow(QStringLiteral("Reset Defaults"))
                      .startIcon(IconId::RotateCcw)
                      .tone(RowTone::Destructive)
                      .onActivated([=]() {
                        BatchScope batch;
                        darkMode.set(true);
                        cornerRadius.set(14.0);
                        scaleIdx.set(2);
                        profileName.set(QStringLiteral("Default"));
                      })))
      .mount(parent);
}
```

### 3.2 Reactive List with `ui::ForEach`, `ui::Show`, and `ui::When`

`ui::ForEach` performs keyed reconciliation in-place:
- Pass a lambda taking `(const State<Item>& item, const State<int>& idx)` (or `(const State<Item>&)`) to **keep each row mounted and reactively update its fields in place** when data changes without recreating `QQuickItem`s.
- Pass `(const Item& item)` or `(const Item& item, int idx)` for simpler value-rebuilt rows.
- Chain `.empty([]() { ... })` to render an automatic empty state whenever the list is empty.
- For large datasets (`> 50` rows/cells), use `VirtualList` / `VirtualGrid` instead of `ui::ForEach`.

```cpp
#include <lerp/kit/UI.hpp>

#include <algorithm>
#include <vector>

using namespace lerp::kit;
namespace T = lerp::kit::Tokens;

struct Task {
  int id = 0;
  QString title;
  bool done = false;
  bool operator==(const Task&) const = default;
};

QQuickItem* buildTaskList(QQuickItem* parent,
                          State<std::vector<Task>> tasks,
                          State<bool> showCompleted,
                          bool allowAdd) {
  auto visibleTasks = computed(parent, [tasks, showCompleted]() {
    std::vector<Task> out;
    for (const Task& t : tasks.get()) {
      if (showCompleted.get() || !t.done) out.push_back(t);
    }
    return out;
  });

  auto hasCompleted = computed(parent, [tasks]() {
    return std::ranges::any_of(tasks.get(), &Task::done);
  });

  return ui::VStack()
      .spacing(T::Space::Md)
      .padding(T::Space::Lg)
      .children(
          ui::HStack()
              .align(FlexAlign::Center)
              .spacing(T::Space::Sm)
              .children(
                  ui::Text(QStringLiteral("Tasks"))
                      .font(T::Type::Title, QFont::DemiBold)
                      .grow(1.0),
                  // Dynamic conditional mount/unmount (synchronously disposes child bindings).
                  ui::Show(hasCompleted, [showCompleted]() {
                    return ui::Chip(QStringLiteral("Show Completed"))
                        .bindChecked(showCompleted);
                  }),
                  // Static build-time conditional (zero runtime overhead).
                  ui::When(allowAdd, [tasks]() {
                    return ui::Btn(IconId::Plus)
                        .variant(ButtonVariant::Primary)
                        .onClick([tasks]() {
                          tasks.update([](std::vector<Task>& list) {
                            const int nextId = list.empty() ? 1 : list.back().id + 1;
                            list.push_back(Task{nextId, QStringLiteral("Task %1").arg(nextId), false});
                          });
                        });
                  })),
          ui::ForEach(
              visibleTasks,
              [](const Task& t) { return t.id; },
              [tasks](const State<Task>& item) {
                auto titleSig = item.map([](const Task& t) { return t.title; });
                auto doneSig  = item.map([](const Task& t) { return t.done; });
                return ui::HStack()
                    .align(FlexAlign::Center)
                    .spacing(T::Space::Sm)
                    .padding(T::Space::Sm, T::Space::Md)
                    .bg(ColorRole::Surface, T::Radius::Md)
                    .children(
                        ui::Check(titleSig)
                            .checked(doneSig)
                            .onToggled([tasks, item](bool checked) {
                              const int id = item.peek().id;
                              tasks.update([id, checked](std::vector<Task>& list) {
                                for (Task& t : list) {
                                  if (t.id == id) t.done = checked;
                                }
                              });
                            })
                            .grow(1.0));
              })
              .spacing(T::Space::Xs)
              .empty([]() {
                return ui::StatusPage(QStringLiteral("All Caught Up"),
                                      QStringLiteral("No pending tasks right now."))
                    .icon(IconId::Check)
                    .compact(true);
              }))
      .mount(parent);
}
```

### 3.3 Animated Reactive Bindings (`ui::Anim`)

Pass `ui::Anim` as the second argument to scalar modifiers (`opacity`, `scale`, `x`, `y`, `width`, `height`, `rotation`) or value controls (`UsageBar::value`, `ProgressBar::fraction`, `Slider::value`, `Capsule::value`). Animations:
- Skip the initial value (no spurious slide-in from `0` on mount).
- Automatically snap when `Theme::instance().reduceMotion()` is enabled or the window is hidden.
- Interrupt smoothly on rapid updates using `Motion::animateScalar`.

Available presets: `ui::Anim::easeOut(ms)`, `ui::Anim::easeInOut(ms)`, `ui::Anim::spring(ms)`, `ui::Anim::linear(ms)`, `ui::Anim::instant()`, `ui::Anim::custom(ms, QEasingCurve::Type)`.

```cpp
// Live pattern used by lerp-shell's OsdWindow (see lerp/shell/src/surfaces/OsdWindow.cpp)
State<QString> glyphKind(QStringLiteral("speaker"));
State<double>  level01(0.65);
State<bool>    muted(false);

auto fgRole = computed(parent, [muted]() {
  return muted.get() ? ColorRole::TextMuted : ColorRole::Text;
});
auto pctText = computed(parent, [level01, muted]() {
  return QStringLiteral("%1%").arg(qRound((muted.get() ? 0.0 : level01.get()) * 100.0));
});
auto targetOpacity = computed(parent, [muted]() -> qreal {
  return muted.get() ? 0.72 : 1.0;
});

auto* osd =
    ui::GlassBox(T::Radius::Pill, QStringLiteral("liquid"))
        .size(236.0, 52.0)
        .opacity(targetOpacity, ui::Anim::easeOut(140))
        .children(
            ui::HStack()
                .align(FlexAlign::Center)
                .spacing(T::Space::Md)
                .padding(T::Space::None, T::Space::Lg)
                .z(2.0)
                .zAlign(ZAlign::Fill)
                .children(
                    ui::Glyph(glyphKind, 20.0)
                        .flag(muted)
                        .color(fgRole),
                    ui::UsageBar()
                        .barHeight(6.0)
                        .track(ColorRole::ControlTrack)
                        .color(fgRole)
                        .value(level01, ui::Anim::easeOut(110))
                        .grow(1.0),
                    ui::Text(pctText)
                        .font(T::Type::Label, QFont::DemiBold)
                        .color(fgRole)))
        .mount(parent);

// Coalesce multi-signal updates into a single reactive pass:
{
  BatchScope batch;
  muted.set(false);
  level01.set(0.80);
}
```

### 3.4 Custom `QQuickItem`, `QSGNode`, and RHI Shaders (Zero Graphics Limitation)

Declarative UI never boxes you out of the QtQuick scene graph. Any custom `QQuickItem*` (custom `updatePaintNode` / `QSGNode`, `QSGMaterial` RHI shader, `QQuickPaintedItem`, video surface, or canvas) embeds cleanly via `ui::Child(rawPtr, grow, zAlign)` inside any `ui::VStack`, `ui::ZStack`, or `ui::Card` — and you can still wrap it in a `ui::Box` for animated container modifiers or attach `onTheme(customItem, ...)` / `signal.observe(customItem, ...)` directly to its lifetime:

```cpp
// Custom QSGNode / RHI shader item subclassing QQuickItem
class AudioSpectrumItem final : public QQuickItem {
public:
  explicit AudioSpectrumItem(QQuickItem* parent = nullptr) : QQuickItem(parent) {
    setFlag(ItemHasContents, true);
  }
  void setAccent(const QColor& c) { m_accent = c; update(); }
  void setGain(qreal g) { m_gain = g; update(); }

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) override {
    // Build or update QSGGeometryNode / custom QSGMaterial shader directly...
    return oldNode;
  }

private:
  QColor m_accent;
  qreal m_gain = 1.0;
};

QQuickItem* buildVisualizerCard(QQuickItem* parent, State<qreal> gain, State<bool> active) {
  auto* spectrum = new AudioSpectrumItem();
  onTheme(spectrum, [spectrum](const Palette& pal) { spectrum->setAccent(pal.accent); });
  gain.observe(spectrum, [spectrum](qreal g) { spectrum->setGain(g); });

  auto targetOpacity = computed(parent, [active]() -> qreal {
    return active.get() ? 1.0 : 0.35;
  });

  return ui::Card(QStringLiteral("Live Spectrum"))
      .subtitle(QStringLiteral("Direct QSGNode / RHI surface inside declarative layout"))
      .body(
          ui::Box()
              .height(140.0)
              .opacity(targetOpacity, ui::Anim::easeOut(160))
              .children(ui::Child(spectrum, /*grow=*/1.0)))
      .mount(parent);
}
```

---

## 4. Imperative Interop & Escape Hatches

Declarative and imperative LerpKit code interop seamlessly because every builder wraps a real `ItemT*`:

- **Capture pointers inline:** `.ref(m_myLabel)` (accepts `ItemT*&` or `QPointer<ItemT>&`).
- **One-off imperative configuration:** `.also([](Button* b) { b->setGlass(GlassStyle::Regular); })`.
- **Ad-hoc reactive binding to any setter:** `.bind(sig, [](Label* l, const QString& v) { ... })`.
- **Theme reaction:** `.onTheme([](ItemT* raw, const Palette& pal) { ... })` (also accepts 1-arg `[](ItemT* raw)`).
- **Extract underlying pointer:** `.get()` or implicit conversion `ItemT* ptr = ui::Text(...);`.
- **Embed existing items:** `ui::Child(rawPtr, grow, zAlign)` (or pass any `QQuickItem*` directly to `.children(...)`).

---

## 5. Lifecycle, Memory Safety & Two-Way Bindings

1. **Automatic lifetime scoping (`ReactiveScope`):** Every reactive binding attaches to an internal child `ReactiveScope` `QObject` on the item. When the item is destroyed, all signal observers disconnect automatically.
2. **Synchronous unmount disposal:** `ui::Show` and `ui::ForEach` synchronously destroy child `ReactiveScope`s before calling `deleteLater()`, so stale bindings never fire during Qt's deferred-delete window.
3. **Composable callbacks (`CallbackSlot`):** Two-way bindings (`bindChecked`, `bindText`, `bindValue`, `bindIndex`, etc.) compose cleanly with user callbacks (`onToggled`, `onTextChanged`, `onChanged`, ...) in **either order** — `.bindChecked(s).onToggled(fn)` and `.onToggled(fn).bindChecked(s)` both invoke both handlers.
4. **Loop-free validation:** Two-way bindings guard only the `signal -> widget` direction so programmatic updates do not echo back, while `widget -> signal` stays unguarded so reactive validators/clamping can immediately normalize and bounce values back to the control.

---

## 6. Complete Builder Reference (`namespace lerp::kit::ui`)

### 6.1 Common `NodeBuilder` Modifiers (Available on Every Builder)

- **Mounting & refs:** `.mount(parent)`, `.get()`, `.ref(ptr)`
- **Geometry:** `.pos(x, y)`, `.x(v|sig[, anim])`, `.y(v|sig[, anim])`, `.size(w, h)`, `.width(v|sig[, anim])`, `.height(v|sig[, anim])`, `.rect(x, y, w, h)`, `.z(v)`
- **Transforms & visibility:** `.opacity(v|sig[, anim])`, `.scale(v|sig[, anim][, origin])`, `.rotation(deg|sig[, anim])`, `.clip(bool)`, `.visible(bool|sig)`, `.cursor(Qt::CursorShape)`
- **Parent layout hints:** `.grow(qreal = 1.0)`, `.alignSelf(FlexAlign)`, `.zAlign(ZAlign)`, `.centerInParent()`, `.margin(all | v,h | t,r,b,l)`
- **Shrink-wrap auto-sizing (containers):** `.fitContent(bool = true)` on `VStack`/`HStack`/`Box`/`ZStack`/`GlassBox`/`Grid`, plus `item->fitContentNow()` for synchronous initial sizing before `window->show()`
- **Typed one-shot animations (`Motion::`):** `Motion::toOpacity(item, to, ms)`, `Motion::toScale(item, to, ms)`, `Motion::toX(item, to, ms)`, `Motion::toY(item, to, ms)`, `Motion::to(target, getter, setter, to, ms, easing, tag)`, and `Motion::to(target, tag, from, to, ms, easing, [](Target* self, qreal v){ ... })` (auto-guarded, auto-stops previous tag, zero `QPointer` boilerplate)
- **Reactive & escape hatches:** `.bind(sig, fn)`, `.onTheme(fn)`, `.also(fn)`

### 6.2 Core Builders (`Declarative.hpp`)

| Canonical Name | Short Alias | Underlying Item | Key Modifiers |
| :--- | :--- | :--- | :--- |
| `ui::VStack` | — | `FlexItem` (Column) | `.spacing`, `.padding`, `.align`, `.justify`, `.fitContent`, `.bg`, `.radius`, `.cornerRadii`, `.curve`, `.border`, `.glass`, `.hover`, `.onClick`, `.children(...)` |
| `ui::HStack` | — | `FlexItem` (Row) | Same as `VStack` |
| `ui::Box` | — | `FlexItem` (Column, 0 gap) | Same as `VStack` |
| `ui::ZStack` | — | `ZStackItem` | `.padding`, `.fixedSize`, `.fitContent`, `.children(...)` (use `.zAlign(ZAlign::...)` or `.centerInParent()` on kids) |
| `ui::GlassBox` | — | `GlassContainer` | `.radius`, `.variant`, `.hovered`, `.fitContent`, `.children(...)` |
| `ui::Grid` | — | `GridItem` | `.columns`, `.minCellWidth`, `.cellSize`, `.spacing`, `.columnSpacing`, `.rowSpacing`, `.padding`, `.fitContent`, `.children(...)` |
| `ui::ScrollView` | `ui::Scroll` | `ScrollView` | `.contentPadding`, `.contentSpacing`, `.children(...)` |
| `ui::Label` | `ui::Text` | `Label` | `.text`, `.font`, `.fontSize`, `.weight`, `.color`, `.align`, `.elide`, `.maxLines`, `.wrap`, `.mono`, `.fixedWidth` |
| `ui::Icon` | — | `Icon` | `.icon`, `.iconSize`, `.stroke`, `.color` |
| `ui::SystemGlyph` | `ui::Glyph` | `SystemGlyph` | `.kind`, `.glyphSize`, `.color`, `.level`, `.flag` |
| `ui::Image` | `ui::Img` | `ImageItem` | `.image`, `.fillMode`, `.radius`, `.onDprChanged` |
| `ui::Button` | `ui::Btn` | `Button` | `.text`, `.icon`, `.iconSize`, `.font`, `.variant`, `.radius`, `.circular`, `.controlHeight`, `.enabled`, `.active`, `.onClick` |
| `ui::Switch` | `ui::Toggle` | `Switch` | `.checked`, `.bindChecked`, `.enabled`, `.onToggled` |
| `ui::CheckBox` | `ui::Check` | `CheckBox` | `.text`, `.checked`, `.bindChecked`, `.enabled`, `.onToggled` |
| `ui::CapsuleSlider` | `ui::Capsule` | `CapsuleSlider` | `.value(v\|sig[, anim])`, `.bindValue`, `.colors`, `.radius`, `.onChanged`, `.onDragChanged` |
| `ui::Slider` | — | `Slider` | `.range`, `.step`, `.value(v\|sig[, anim])`, `.bindValue`, `.enabled`, `.onChanged` |
| `ui::UsageBar` | — | `UsageBar` | `.value(v\|sig[, anim])`, `.barHeight`, `.fixedWidth`, `.color`, `.track` |
| `ui::Badge` | — | `FlexItem` + `Label` | `.text`, `.color`, `.bg` |
| `ui::ComboBox` | `ui::Combo` | `ComboBox` | `.options`, `.selectedIndex`, `.bindIndex`, `.controlHeight`, `.fixedWidth`, `.flat`, `.enabled`, `.onChanged` |
| `ui::TextField` | `ui::Input` | `TextField` | `.text`, `.bindText`, `.placeholder`, `.leadingIcon`, `.borderless`, `.fontSize`, `.controlHeight`, `.onTextChanged`, `.onAccepted`, `.onKeyPressed` |
| `ui::HitArea` | — | `InteractiveArea` | `.onClick`, `.onRightClick`, `.onHover`, `.onWheel` |
| `ui::Divider` | — | `Divider` | `ui::Divider(vertical)`, `.color` |
| `ui::Spacer` | — | `Spacer` | `ui::Spacer(growVal = 1.0)` |
| `ui::Child` | — | `QQuickItem*` | Embed any raw or custom `QQuickItem*` (`ui::Child(ptr, grow, zAlign)`) |
| `ui::When` / `ui::Show` / `ui::ForEach` | — | Control flow | Static conditional, reactive branch mount/unmount, keyed list reconciler (`.horizontal()`, `.empty(fn)`) |

### 6.3 Desktop Widget Builders (`DeclarativeWidgets.hpp`, 38/38)

| Category | Canonical Name (Short Alias) | Key Modifiers & Two-Way Bindings |
| :--- | :--- | :--- |
| **Chrome & Layout** | `ui::HeaderBar` (`ui::Header`) | `.heightPx`, `.attachTo(win, controls)`, `.left(...)`, `.center(...)`, `.right(...)` |
| | `ui::WindowTitle` (`ui::Title`) | `.title`, `.subtitle`, `.subtitleElide`, `.modified`, `.align` |
| | `ui::Clamp` | `.maxWidth`, `.tighteningThreshold`, `.padding`, `.child` |
| | `ui::WrapBox` (`ui::Wrap`) | `.spacing`, `.padding`, `.children(...)` |
| | `ui::FormLayout` | `.labelWidth`, `.section`, `.row(label, field)`, `.separator` |
| | `ui::Card` | `.title`, `.subtitle`, `.icon`, `.banner`, `.body`, `.footerAction`, `.onClick` |
| **Preferences & Rows** | `ui::PreferencesPage` (`ui::PrefsPage`) | `.maxWidth`, `.groups(...)` / `.children(...)` |
| | `ui::PreferencesGroup` (`ui::PrefsGroup`) | `.title`, `.description`, `.headerSuffix`, `.rows(...)` |
| | `ui::ActionRow` (`ui::Row`) | `.title`, `.subtitle`, `.icon`, `.activatable`, `.chevron`, `.enabled`, `.prefix`, `.suffix`, `.onActivated` |
| | `ui::SwitchRow` | ActionRow modifiers + `.checked`, `.bindChecked`, `.onToggled` |
| | `ui::CheckRow` | ActionRow modifiers + `.checked`, `.bindChecked`, `.onToggled` |
| | `ui::ComboRow` | ActionRow modifiers + `.options`, `.selectedIndex`, `.bindIndex`, `.comboWidth`, `.onChanged` |
| | `ui::EntryRow` | `.title`, `.text`, `.bindText`, `.placeholder`, `.passwordMode`, `.showApply`, `.errorText`, `.onTextChanged`, `.onApply` |
| | `ui::SpinRow` | ActionRow modifiers + `.range`, `.step`, `.decimals`, `.unitSuffix`, `.value`, `.bindValue`, `.onValueChanged` |
| | `ui::SliderRow` | ActionRow modifiers + `.range`, `.step`, `.decimals`, `.unitSuffix`, `.sliderWidth`, `.value`, `.bindValue`, `.onValueChanged` |
| | `ui::ColorRow` | ActionRow modifiers + `.colors`, `.selectedIndex`, `.bindIndex`, `.onSelected` |
| | `ui::ExpanderRow` | `.title`, `.subtitle`, `.icon`, `.expanded`, `.bindExpanded`, `.showEnableSwitch`, `.enableChecked`, `.bindEnableChecked`, `.rows(...)`, `.onExpandedChanged`, `.onEnableToggled` |
| | `ui::ButtonRow` | `.title`, `.startIcon`, `.endIcon`, `.tone`, `.enabled`, `.onActivated` |
| **Controls** | `ui::Chip` | `.text`, `.icon`, `.checkable`, `.checked`, `.bindChecked`, `.closable`, `.onClicked`, `.onToggled`, `.onClosed` |
| | `ui::ShortcutLabel` | `.shortcut`, `.keys` |
| | `ui::SearchField` (`ui::Search`) | `.placeholder`, `.text`, `.bindText`, `.matchCount(cur, total)`, `.showNavigation`, `.showZeroMatches`, `.onTextChanged`, `.onAccepted`, `.onNext`, `.onPrev` |
| | `ui::SplitButton` (`ui::SplitBtn`) | `.text`, `.icon`, `.variant`, `.controlHeight`, `.menuItems`, `.onClick` |
| | `ui::ButtonGroup` | `.controlHeight`, `.segments(...)` |
| | `ui::ToggleGroup` | `.options(std::vector<ToggleGroup::Option>` or `std::vector<QString>)`, `.multiSelect`, `.selectedIndex`, `.bindIndex`, `.bindIndices`, `.onChanged` |
| **Navigation** | `ui::Sidebar` | `.header`, `.titleHeader`, `.frosted`, `.selectionStyle`, `.section`, `.item`, `.selectedId`, `.bindSelectedId`, `.itemBadge`, `.onSelected` |
| | `ui::OverlaySplitView` (`ui::OverlaySplit`) | `.sidebar(c, w)`, `.content(c)`, `.collapseBreakpoint`, `.sidebarOnRight`, `.frostedSidebar`, `.showSidebar`, `.onCollapsedChanged` |
| | `ui::BreadcrumbBar` | `.crumbs`, `.onCrumbClicked` |
| | `ui::ViewStack` | `.page(id, title, [icon,] c)`, `.current`, `.bindCurrent`, `.currentIndex`, `.bindCurrentIndex`, `.badge`, `.needsAttention`, `.onChanged` |
| | `ui::ViewSwitcher` | `.stack(ptr)`, `.style` |
| | `ui::TabBar` | `.tab`, `.tabs`, `.activeIndex`, `.bindActiveIndex`, `.showAddButton`, `.autoHide`, `.externalModel`, `.onTabSelected`, `.onTabClosed`, `.onAddRequested` |
| | `ui::NavigationView` | `.showHeader`, `.push(id, title, c)`, `.onDepthChanged` |
| | `ui::Carousel` | `.pages(...)`, `.showControls`, `.currentIndex`, `.bindIndex`, `.onChanged` |
| **Status & Feedback** | `ui::Banner` | `.title`, `.icon`, `.tone(MessageTone)`, `.buttonLabel`, `.dismissible`, `.revealed`, `.bindRevealed`, `.onButtonClicked`, `.onDismissed` |
| | `ui::InlineMessage` (`ui::InlineMsg`) | `.title`, `.text`, `.tone(MessageTone)`, `.icon`, `.dismissible`, `.revealed`, `.action` |
| | `ui::Avatar` | `.text`, `.image`, `.diameter`, `.showInitials`, `.customColor` |
| | `ui::StatusPage` (`ui::Status`) | `.icon`, `.title`, `.description`, `.compact`, `.primaryAction`, `.secondaryAction`, `.extraChild` |
| | `ui::ProgressBar` (`ui::Progress`) | `.fraction(v\|sig[, anim])`, `.indeterminate`, `.color`, `.barHeight`, `.showText`, `.text` |
| | `ui::Spinner` | `.diameter`, `.stroke`, `.color`, `.spinning` |

---

## 7. Do / Don't Checklist

- **DO** `#include <lerp/kit/UI.hpp>` and qualify builders as `ui::VStack()`, `ui::SwitchRow()`, etc.
- **DO** capture `State<T>` / `Computed<T>` / `Binding<T>` **by value** in lambdas — they are lightweight `std::shared_ptr`-backed handles, so copying them is cheap and eliminates dangling references.
- **DO** wrap multi-signal mutations in `BatchScope` to prevent intermediate recomputations.
- **DO** pass `owner` (`this` or `parent`) to `computed(owner, ...)` and `effect(owner, ...)` so reactive nodes detach automatically when the owning `QObject` dies.
- **DO** use `VirtualList` / `VirtualGrid` (not `ui::ForEach`) for lists exceeding ~50 items.
- **DON'T** write `using namespace lerp::kit::ui;` alongside `using namespace lerp::kit;`.
- **DON'T** capture raw `State<T>&` by reference inside async/UI callbacks when the `State` lives on the stack.
- **DON'T** hardcode `#hex` chrome colors or raw spacing/font/radius numbers — always use `ColorRole::*` and `Tokens::*`.
