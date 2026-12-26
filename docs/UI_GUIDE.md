# LerpKit UI Design & Engineering Guide

Reference guide for building native desktop applications for Lerp with `liblerpkit` (`1.0.0`, pure C++23 on QtQuick's scene graph, without `QQmlEngine`, V4 JS, or `Qt6::Svg`).

For the declarative & reactive C++23 API (`#include <lerp/kit/UI.hpp>`, `State<T>`, `Computed<T>`, `Binding<T>`, `ui::VStack`, `ui::ForEach`, `ui::Show`, `ui::Anim`, and all 38 declarative desktop widgets), see **[DECLARATIVE_GUIDE.md](./DECLARATIVE_GUIDE.md)**.

---

## 1. Visual Language & Design Principles

Lerp's desktop visual system uses neutral achromatic surfaces, restrained accent usage, and vsync-locked spring/easing motion:

- **Pure Achromatic Neutrals (No Blue/Purple Tint)**
  - Dark mode: `#141414` window canvas (`WindowBg`), `#1A1A1A` full-height sidebar (`SidebarBg`), `#1E1E1E` elevated cards (`Surface`), `#202020` popovers/dialogs (`PopoverBg`), `#282828` elevated pill controls (`SurfaceHigh`), `#333333` pressed/track fills (`SurfaceHighest`). Separate surfaces strictly by tonal elevation; avoid outline borders around cards, dialogs, banners, chips, popovers, or containers (reserve borders for keyboard focus rings, drop targets, unchecked checkboxes, and active color/wallpaper rings).
  - Light mode: `#FFFFFF` canvas & cards, `#FAFAFA` sidebar, `#F5F5F5` elevated pills, subtle tonal elevation.
  - All colors sync live from `~/.config/lerp/theme/colors.json` and `config.json`.
- **Restrained Accent Usage**
  - `ColorRole::Accent` is reserved strictly for:
    1. Checked `Switch` & `CheckBox`
    2. Active `Slider` & `ProgressBar` fills
    3. Active color swatch ring (`ColorRow`)
    4. Primary call-to-action buttons (`ButtonVariant::Primary`)
  - Sidebar icons, row icons, tab icons, section headers, and toolbars stay monochrome (`ColorRole::TextMuted` / `ColorRole::Text`).
- **Sans-Serif Typography Everywhere**
  - UI labels, numbers, metrics, tables, and filenames use the system sans-serif font (`Geist`). Reserve `setMonospace(true)` strictly for source code buffers or terminal/hex literals.
- **Full-Height Sidebars & Active/Inactive Window States**
  - Any app with a sidebar sets `WindowConfig::showHeader = false`, puts a full-height `Sidebar` on the left from `y = 0` to the bottom edge, attaches a `HeaderBar` at the top of the right-hand main pane (`headerBar->attachToWindow(win, true)`), and drags from both `Sidebar::setTitleHeader(...)` and `HeaderBar`.
  - Use `SidebarSelectionStyle::Accent` (default) for navigators (`Settings`, `Activity Monitor`) and `SidebarSelectionStyle::Neutral` for workspace/file/media apps (`Files`, `FileChooser`, `Photos`).
  - `liblerpkit` automatically switches unfocused windows from frosted glass to solid opaque `SidebarBg`, desaturates sidebar selections and accent controls (`Switch`, `CheckBox`, `Slider`, `ButtonVariant::Primary`), and dims header chrome and window controls.
- **Continuous Squircle + Capsule + Concentric Corner System**
  - Rectangular containers (`FlexItem`, `Button`, `TextField`, `ComboBox`, `Segmented`, `CheckBox`, `Card`, `PreferencesGroup`, `ContextMenu`, `Toast`, dialogs, sheets, `Sidebar` rows, `TabBar`, `ImageView`) render with GPU-accelerated continuous corners (`CornerCurve::Continuous`, ~60% corner smoothing with exact $G^2$ ease-in and 1-physical-pixel analytic AA), matching `hyprlerp`'s `decoration.rounding = 22, rounding_power = 4`.
  - Pill & circular controls (`Switch` track/thumb, `SearchField`, floating pill toolbars/HUDs, `Chip`, `ProgressBar`, circular icon buttons, `Avatar`, badges) use true circular capsules (`Tokens::Radius::Pill` / `CornerCurve::Circular`, automatically selected whenever `radius >= min(w, h) / 2`).
  - Nested containers use `Tokens::Radius::concentric(outerRadius, inset)` so inner and outer curves share the same visual center (`Window 22 -> Sheet 14 / Sidebar Row 10`, `ContextMenu 12 -> Row 6`, `Segmented 10 -> Pill 7`).
- **Built-In Motion**
  - `Switch`, `CheckBox`, `Slider`, `Button`, `ExpanderRow`, `ViewStack`, `NavigationView`, `OverlaySplitView`, `Carousel`, `Banner`, `InlineMessage`, and `showBottomSheet` ship with analytical damped spring and cubic easing transitions inside `liblerpkit`.

---

## 2. Hard Rules (Enforced Across Every `lerp-*` App)

1. **Prefer Declarative & Reactive UI (`#include <lerp/kit/UI.hpp>`):** compose new views and refactors with `ui::*` builders and `State<T>`/`Computed<T>`/`Binding<T>`. Always qualify `ui::...` (never write `using namespace lerp::kit::ui;` alongside `using namespace lerp::kit;`).
2. **Always use `lerp::kit::Tokens::*`:** never write raw literals in `setSpacing(...)`, `setPadding(...)`, `setRadius(...)`, `setFontSize(...)`, `setControlHeight(...)`, `setMinHeight(...)`, or border widths.
   - `Tokens::Space::{None, Xxs, Xs, Sm, Md, Lg, Xl, Xxl, Hero}` (`0, 2, 4, 8, 12, 16, 20, 24, 32`)
   - `Tokens::Radius::{None, Xs, Sm, Md, Lg, Xl, Card, Window, WindowCompact, Pill}` (`0, 4, 6, 8, 10, 12, 14, 22, 20, 999`) + `Tokens::Radius::concentric(outerRadius, inset)`
   - `Tokens::Type::{Micro, Caption, Label, BodySm, Body, TitleSm, Title, TitleLg, Metric, Headline, Display, DisplayLg}` (`10..44`)
   - `Tokens::ControlSize::{Xs, Sm, Md, Lg, HeroBtn, HeaderSlim, Header, HeaderTall, Footer, RowCompact, RowDefault, RowSpacious}`
   - `Tokens::Border::{Hairline, Focus, Ring}` and `Tokens::Opacity::{Disabled, MutedSep}`
3. **Always use `ColorRole::*` for UI chrome:** never hardcode `QColor("#...")` or `setCustomBackground` for panels, buttons, cards, dividers, badges, or text. Only use custom colors for domain content (color pickers, wallpaper swatches, media black stage, annotation inks, chart series, syntax highlighting).
4. **Never re-invent a `Widgets.hpp` or `Components.hpp` widget:** check the table below before building a custom `FlexItem` tree.
5. **Always virtualize large collections:** any list or grid that can exceed ~50 rows/cells must use `VirtualList` or `VirtualGrid`.
6. **Always dispatch background work via `UiDispatcher<Owner>`** and cancel thumbnails via `ThumbnailPool::instance().cancelFor(this)`.
7. **Always use native LerpKit naming:** no third-party toolkit names in headers, classes, or comments.

---

## 3. Choosing the Right Component

### Window & Layout Skeleton
- **Full-height sidebar app:** `WindowConfig{.showHeader = false}` + `OverlaySplitView` (or `SplitView`) + `Sidebar` + `HeaderBar`
- **Single-pane utility app:** `WindowConfig{.showHeader = true}` + `headerLeft()` / `headerCenter()` / `headerActions()`
- **Constrained reading / settings column:** `Clamp` (`640px` default)
- **Settings page:** `PreferencesPage` -> `PreferencesGroup` -> `ActionRow` / `SwitchRow` / `CheckRow` / `ComboRow` / `EntryRow` / `SpinRow` / `SliderRow` / `ColorRow` / `ExpanderRow` / `ButtonRow`
- **Two-column metadata / form:** `FormLayout`
- **Elevated content panel:** `Card`
- **Flowing tags / filters:** `WrapBox` + `Chip`

### Navigation & Bars
- **Section switcher:** `ViewStack` + `ViewSwitcher` (centered in `HeaderBar::center()`)
- **Multi-document tabs:** `TabBar`: full-width capsule track (`Tokens::Radius::Pill`, `CornerCurve::Circular`) with a spring-gliding active pill, centered labels, optional modified accent dot, per-tab context menus/drop targets, circular `+` button, and `setAutoHide(true)` (collapses to `0` height with 1 tab and slides open when `2+` tabs are open). Shared by both `lerp-files` and `lerp-editor`.
- **Hierarchical drill-down:** `NavigationView`
- **Directory / archive path:** `BreadcrumbBar`
- **Paged slides / onboarding:** `Carousel`
- **Find / filter with match count:** `SearchField`
- **Joined action group:** `ButtonGroup`, `ToggleGroup`, `SplitButton`

### Status, Feedback & Dialogs
- **Empty / welcome / error page:** `StatusPage` (or `makeEmptyState` for compact slots)
- **Dismissible top notice:** `Banner`
- **In-page contextual alert:** `InlineMessage`
- **Transient feedback (+ Undo):** `win->showToast(...)`
- **Progress & activity:** `ProgressBar`, `Spinner`, `UsageBar`, `Sparkline`
- **Badges & shortcuts:** `makeBadge(...)`, `Chip`, `ShortcutLabel`, `Avatar`
- **Dialogs:** `showAlertDialog`, `showConfirmDialog`, `showInputDialog`, `showAboutDialog`, `showBottomSheet`, `showFileChooser`, `showContextMenu`, `win->showShortcutsSheet(...)`

---

## 4. Quick Code Recipes

### Declarative Preferences Group (`#include <lerp/kit/UI.hpp>`)
```cpp
using namespace lerp::kit;

State<bool> darkMode(Theme::instance().isDark());
State<double> cornerRadius(12.0);
State<int> scaleIdx(2);

auto* page =
    ui::PreferencesPage()
        .groups(
            ui::PreferencesGroup(QStringLiteral("Appearance"))
                .rows(
                    ui::SwitchRow(QStringLiteral("Dark Style"))
                        .icon(IconId::Moon)
                        .bindChecked(darkMode)
                        .onToggled([](bool on) { Theme::instance().setDark(on); }),
                    ui::SpinRow(QStringLiteral("Corner Radius"))
                        .icon(IconId::Sliders)
                        .range(0, 24)
                        .unitSuffix(QStringLiteral(" px"))
                        .bindValue(cornerRadius),
                    ui::ComboRow(QStringLiteral("Scale"))
                        .icon(IconId::Monitor)
                        .options({QStringLiteral("100%"),
                                  QStringLiteral("125%"),
                                  QStringLiteral("150%")})
                        .bindIndex(scaleIdx)))
        .mount(parent);
```

### Empty State with `ui::StatusPage`
```cpp
auto* empty =
    ui::StatusPage(QStringLiteral("No Files Open"),
                   QStringLiteral("Open a file or drag one into the window to begin."))
        .icon(IconId::Folder)
        .primaryAction(QStringLiteral("Open File"), [this]() { openFileDialog(); })
        .mount(parent);
```

### Alert & Bottom Sheet
```cpp
showAlertDialog(m_window.get(), {
    .icon = IconId::Trash,
    .heading = QStringLiteral("Delete Permanently?"),
    .body = QStringLiteral("This action cannot be undone."),
    .responses = {
        {QStringLiteral("cancel"), QStringLiteral("Cancel"), RowTone::Default, false},
        {QStringLiteral("delete"), QStringLiteral("Delete"), RowTone::Destructive, true},
    },
    .onResponse = [this](const QString& id) {
      if (id == QStringLiteral("delete")) performDelete();
    },
});
```

See [DECLARATIVE_GUIDE.md](./DECLARATIVE_GUIDE.md) for `ui::ForEach`, `ui::Show`, `ui::Anim`, lenses (`Binding<T>`), and embedding custom `QQuickItem`/`QSGNode` shaders via `ui::Child`.

---

## 5. Native GPU Liquid Glass (`LiquidGlass.hpp`)

`liblerpkit` includes a built-in Qt6 RHI (`QSGMaterial` + precompiled `.qsb` GLSL 440 shaders) **Liquid Glass** surface ported directly from `hyprlerp`'s optical model (`IOR = 1.52` Snell's-law curved bezel refraction, RGB chromatic dispersion, continuous squircle / capsule SDF, and dual-lobe directional Fresnel specular rim + interactive pointer glow).

Enable it directly on any `Button` or `FlexItem` (or mount `LiquidGlassSurface` standalone):

```cpp
// Enable glass on any button (Calculator circular keys, primary pills, toolbar icon buttons)
btn->setGlass(GlassStyle::Tinted);   // Tinted glass + diagonal Fresnel specular rim
btn->setGlass(GlassStyle::Subtle);   // Subtle rim & sheen (dark toolbar pills)
btn->setGlass(GlassStyle::Regular);  // Balanced floating HUD / toolbar / card glass
btn->setGlass(GlassStyle::Clear);    // High-translucency specular glass (Control Center tiles)

// Optional live backdrop refraction through any QQuickItem behind the control:
tile->setGlass(GlassStyle::Clear);
tile->setGlassBackdrop(backdropItem);

// Optical neighbor coupling: nearby glass buttons/pills bleed light into adjacent rims.
keypadRow->setGlassGroup(true);

// Custom optical tuning:
auto cfg = glassPreset(GlassStyle::Regular);
cfg.dispersion = 0.08;
cfg.rim = 0.85;
tile->setGlassConfig(cfg);
```

- **Fixed header & toolbar button sizes:** always use `Tokens::ControlSize::ToolbarBtn` (`44 dp`, icon `Tokens::ControlSize::ToolbarIcon` `20 dp`, inside `HeaderTall = 56 dp`) for header/toolbar circular or pill Liquid Glass icon buttons, and keep `makeWindowControlButton(...)` at its canonical `Tokens::ControlSize::WindowBtn` (`24 dp`, icon `14 dp`) so every Lerp app shares the same chrome proportions.
- **No external runtime shader files:** shaders are compiled via Qt `qsb` at build time and embedded directly into `liblerpkit.so` (Landlock-sandbox safe).
- **Interactive optics:** hovering or pressing a glass `Button` or `FlexItem` animates hover/press sheen and steers the directional specular highlight toward the pointer.

---

## 6. Checklist Before Shipping a UI Change

- [ ] Every spacing, padding, radius, font size, control height, and border uses `Tokens::*`.
- [ ] Every UI chrome color uses `ColorRole::*` (no hardcoded `#hex` or `QColor(...)` on surfaces/text/borders).
- [ ] Declarative UI uses `#include <lerp/kit/UI.hpp>` and qualifies all builders with `ui::...`.
- [ ] Sidebar apps use `cfg.showHeader = false` + full-height `Sidebar` + `HeaderBar`.
- [ ] Native `Widgets.hpp` components used instead of hand-rolled equivalents.
- [ ] Built with `-Wall -Wextra`, `ctest` passes, installed to `~/.local`, and `lerpkit-pool.service` restarted.
- [ ] Visually verified on Wayland at `1.5x` scaling.

---

## 7. Key Source Files

- [DECLARATIVE_GUIDE.md](./DECLARATIVE_GUIDE.md): Complete Declarative & Reactive C++23 UI guide and builder reference
- [UI.hpp](../include/lerp/kit/UI.hpp): Single umbrella header (`Reactive.hpp` + `Declarative.hpp` + `DeclarativeWidgets.hpp`)
- [Reactive.hpp](../include/lerp/kit/Reactive.hpp): `State<T>`, `Computed<T>`, `Binding<T>`, `effect`, `derive`, `BatchScope`, `untrack`, `onTheme`
- [Declarative.hpp](../include/lerp/kit/Declarative.hpp): Core `ui::*` builders, `ui::Anim`, `ui::Child`, `ui::When`, `ui::Show`, `ui::ForEach`
- [DeclarativeWidgets.hpp](../include/lerp/kit/DeclarativeWidgets.hpp): Declarative `ui::*` builders for all 38 desktop widgets
- [LerpKit.hpp](../include/lerp/kit/LerpKit.hpp): Tokens, `Theme`, `ColorRole`, `Window`, core primitives & controls
- [LiquidGlass.hpp](../include/lerp/kit/LiquidGlass.hpp): GPU RHI Liquid Glass (`GlassStyle`, `LiquidGlassConfig`, `LiquidGlassSurface`)
- [Components.hpp](../include/lerp/kit/Components.hpp): `UiDispatcher`, `ThumbnailPool`, icon/badge/dialog/file-chooser builders
- [Widgets.hpp](../include/lerp/kit/Widgets.hpp): Complete desktop widget library
- [AppEntry.hpp](../include/lerp/kit/AppEntry.hpp): Dual-mode standalone / standby-pool entry macro
