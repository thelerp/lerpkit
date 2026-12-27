#pragma once

#include "lerp/kit/AbiTag.hpp"
#include "lerp/kit/Layout.hpp"
#include "lerp/kit/LiquidGlass.hpp"
#include "lerp/kit/LucideIcons.hpp"
#include "lerp/kit/ShellSurface.hpp"

#include <QColor>
#include <QEasingCurve>
#include <QFont>
#include <QImage>
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QUrl>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class QTimer;

namespace lerp::kit {

class Window;

// Semantic Design Tokens
namespace Tokens {

namespace Space {
inline constexpr qreal None = 0.0;
inline constexpr qreal Xxs  = 2.0;
inline constexpr qreal Xs   = 4.0;
inline constexpr qreal Sm   = 8.0;
inline constexpr qreal Md   = 12.0;
inline constexpr qreal Lg   = 16.0;
inline constexpr qreal Xl   = 20.0;
inline constexpr qreal Xxl  = 24.0;
inline constexpr qreal Hero = 32.0;
} // namespace Space

namespace Radius {
inline constexpr qreal None          = 0.0;
inline constexpr qreal Xs            = 4.0;
inline constexpr qreal Sm            = 6.0;
inline constexpr qreal Md            = 8.0;
inline constexpr qreal Lg            = 10.0;
inline constexpr qreal Xl            = 12.0;
inline constexpr qreal Card          = 14.0;
inline constexpr qreal Window        = 22.0; // Matches hyprlerp decoration.rounding = 22 (rounding_power = 4)
inline constexpr qreal WindowCompact = 20.0;
inline constexpr qreal Pill          = 999.0;

// Concentric corner radius formula: innerRadius = max(minRadius, outerRadius - inset)
// so nested containers (Window -> Sheet/Sidebar -> Card -> Row/Button/Tile) share
// the exact same optical corner center without inverting or flattening.
[[nodiscard]] inline constexpr qreal concentric(qreal outerRadius, qreal inset,
                                                qreal minRadius = Xs) noexcept {
  if (outerRadius <= 0.0) return 0.0;
  if (outerRadius >= Pill * 0.5) return Pill;
  const qreal r = outerRadius - inset;
  return r > minRadius ? r : minRadius;
}
} // namespace Radius

namespace Type {
inline constexpr int Micro     = 10;
inline constexpr int Caption   = 11;
inline constexpr int Label     = 12;
inline constexpr int BodySm    = 13;
inline constexpr int Body      = 14;
inline constexpr int TitleSm   = 15;
inline constexpr int Title     = 16;
inline constexpr int TitleLg   = 18;
inline constexpr int Metric    = 20;
inline constexpr int Headline  = 26;
inline constexpr int Display   = 34;
inline constexpr int DisplayLg = 44;
} // namespace Type

namespace ControlSize {
inline constexpr qreal Xs          = 24.0;
inline constexpr qreal Sm          = 28.0;
inline constexpr qreal Md          = 32.0;
inline constexpr qreal Lg          = 36.0;
inline constexpr qreal WindowBtn   = 24.0; // Fixed canonical window control button diameter (-, □, ×) across all Lerp apps
inline constexpr qreal ToolbarBtn  = 44.0; // Fixed canonical circular/pill Liquid Glass toolbar button size (macOS 26 parity)
inline constexpr qreal ToolbarIcon = 20.0; // Fixed canonical icon glyph size inside ToolbarBtn
inline constexpr qreal HeroBtn     = 40.0;
inline constexpr qreal Header      = 46.0;
inline constexpr qreal HeaderSlim  = 42.0;
inline constexpr qreal HeaderTall  = 56.0;
inline constexpr qreal Footer      = 28.0;
inline constexpr qreal RowCompact  = 34.0;
inline constexpr qreal RowDefault  = 36.0;
inline constexpr qreal RowSpacious = 52.0;
} // namespace ControlSize

namespace Border {
inline constexpr qreal Hairline = 1.0;
inline constexpr qreal Focus    = 1.5;
inline constexpr qreal Ring     = 2.0;
} // namespace Border

namespace Opacity {
inline constexpr qreal Disabled            = 0.42;
inline constexpr qreal MutedSep            = 0.55;
inline constexpr int SidebarGlassAlphaDark = 184; // ~72% opacity over compositor Kawase blur
inline constexpr int SidebarGlassAlphaLight = 204; // ~80% opacity over compositor Kawase blur
} // namespace Opacity

namespace Scrollbar {
inline constexpr qreal Width    = 4.0;
inline constexpr qreal Radius   = 2.0;
inline constexpr qreal Margin   = 3.0;
inline constexpr qreal MinThumb = 24.0;
} // namespace Scrollbar

} // namespace Tokens

// Lerp Design Tokens (Synced Live via org.lerp.Settings & $XDG_CACHE_HOME/lerp/theme.json)
struct Palette {
  QColor windowBg;
  QColor sidebarBg;
  QColor popoverBg;
  QColor surface;
  QColor surfaceLow;
  QColor surfaceHigh;
  QColor surfaceHighest;
  QColor surfaceActive;
  QColor surfaceSunken;
  QColor border;
  QColor borderStrong;
  QColor keyRim;
  QColor text;
  QColor textSecondary;
  QColor textMuted;
  QColor textSubtle;
  QColor accent;
  QColor accentSubtle;
  QColor accentText;
  QColor danger;
  QColor dangerSoft;
  QColor success;
  QColor warning;
  QColor controlTrack;
  QColor controlThumb;
  QColor hoverOverlay;
  QColor scrollThumb;
  QColor scrim;
  QColor focusRing;
  QColor chromeButtonBg;
  QColor chromeButtonFg;
};

class Theme final : public QObject {
  Q_OBJECT
public:
  static Theme& instance();

  [[nodiscard]] bool isDark() const noexcept { return m_dark; }
  void setDark(bool dark);
  void toggle() { setDark(!m_dark); }

  [[nodiscard]] QColor accentOverride() const noexcept { return m_accentOverride; }
  void setAccent(const QColor& accent);
  void clearAccentOverride();

  // Reloads $XDG_CACHE_HOME/lerp/theme.json if present.
  void reloadFromSystemConfig();

  [[nodiscard]] const QString& fontFamily() const noexcept { return m_fontFamily; }
  void setFontFamily(const QString& family);
  [[nodiscard]] const QString& serifFontFamily() const noexcept { return m_serifFontFamily; }
  void setSerifFontFamily(const QString& family);
  [[nodiscard]] const QString& monoFontFamily() const noexcept { return m_monoFontFamily; }
  void setMonoFontFamily(const QString& family);
  static void configureUiFont(QFont& font);
  [[nodiscard]] QFont uiFont(int pixelSize = Tokens::Type::Body,
                             QFont::Weight weight = QFont::Normal) const;
  [[nodiscard]] QFont monoFont(int pixelSize = Tokens::Type::Label,
                               QFont::Weight weight = QFont::Normal) const;
  [[nodiscard]] const QString& iconTheme() const noexcept { return m_iconTheme; }
  void setIconTheme(const QString& theme);
  [[nodiscard]] bool reduceMotion() const noexcept { return m_reduceMotion; }
  void setReduceMotion(bool reduce);
  [[nodiscard]] bool highContrast() const noexcept { return m_highContrast; }
  void setHighContrast(bool enabled);
  [[nodiscard]] bool reduceTransparency() const noexcept { return m_reduceTransparency; }
  void setReduceTransparency(bool reduce);
  [[nodiscard]] bool glassEnabled() const noexcept { return m_glassEnabled; }
  [[nodiscard]] const QString& glassStyle() const noexcept { return m_glassStyle; }
  [[nodiscard]] double glassBlurPx() const noexcept { return m_glassBlurPx; }
  [[nodiscard]] double uiScale() const noexcept { return m_uiScale; }
  [[nodiscard]] const Palette& palette() const noexcept { return m_palette; }
  [[nodiscard]] static Palette paletteFor(bool dark, const QColor& accent = {});
  [[nodiscard]] static QColor readableOn(const QColor& bg) noexcept;

signals:
  void changed();

private slots:
  void onDBusAppearanceChanged(const QVariantMap& delta);

private:
  Theme();
  void rebuildPalette();
  void connectSettingsDBus();
  void hydrateFromDaemonAsync();
  void applyAppearanceMap(const QVariantMap& map, bool emitSignal);

  bool m_dark = true;
  bool m_reduceMotion = false;
  bool m_highContrast = false;
  bool m_reduceTransparency = false;
  bool m_glassEnabled = true;
  QString m_glassStyle = QStringLiteral("liquid");
  double m_glassBlurPx = 5.0;
  bool m_uiScaleAuto = true;
  double m_uiScaleManual = 1.0;
  double m_uiScale = 1.0;
  QColor m_accentOverride;
  QString m_fontFamily = QStringLiteral("Inter");
  QString m_serifFontFamily = QStringLiteral("Noto Serif");
  QString m_monoFontFamily = QStringLiteral("JetBrains Mono");
  QString m_iconTheme;
  bool m_iconThemeExplicit = false;
  QString m_themeCachePath;
  Palette m_palette{};
};

enum class ColorRole {
  WindowBg,
  SidebarBg,
  PopoverBg,
  Surface,
  SurfaceLow,
  SurfaceHigh,
  SurfaceHighest,
  SurfaceActive,
  SurfaceSunken,
  Border,
  BorderStrong,
  KeyRim,
  Text,
  TextSecondary,
  TextMuted,
  TextSubtle,
  Accent,
  AccentSubtle,
  AccentText,
  Danger,
  DangerSoft,
  Success,
  Warning,
  ControlTrack,
  ControlThumb,
  HoverOverlay,
  ScrollThumb,
  Scrim,
  FocusRing,
  ChromeButtonBg,
  ChromeButtonFg,
  Transparent,
};

QColor resolveColor(ColorRole role);
QColor sidebarGlassColor();

class FlexItem;

// Public Native C++23 Motion Engine (automatically honors bar.reduceMotion)
namespace Motion {
void stop(QObject* owner, const char* tag);
void animateScalar(QObject* owner, const char* tag, qreal from, qreal to, int durationMs,
                   QEasingCurve::Type easing, std::function<void(qreal)> onStep,
                   std::function<void()> onDone = {});
void animateSpring(QObject* owner, const char* tag, int durationMs, qreal dampingRatio, qreal stiffness,
                   std::function<void(qreal)> onStep, std::function<void()> onDone = {});
void animateColor(QObject* owner, const char* tag, const QColor& from, const QColor& to, int durationMs,
                  std::function<void(const QColor&)> onStep);

void revealHeight(FlexItem* item, bool show, qreal targetHeight, int durationMs = 190,
                  std::function<void()> onDone = {});
void revealWidth(FlexItem* item, bool show, qreal targetWidth, QQuickItem* divider = nullptr,
                 int durationMs = 200, std::function<void()> onDone = {});
void fadeVisible(QQuickItem* item, bool show, int durationMs = 155, qreal scaleFrom = 1.0,
                 std::function<void()> onDone = {});
void fadeIn(QQuickItem* item, int durationMs = 150, qreal scaleFrom = 0.992);

// Typed, lifetime-safe scalar animation helpers (no manual QPointer / Motion::stop boilerplate).
template <typename ObjT, typename Fn>
  requires std::derived_from<ObjT, QObject> && std::invocable<Fn&, ObjT*, qreal>
inline void to(ObjT* target, const char* tag, qreal from, qreal toVal, int durationMs,
               QEasingCurve::Type easing, Fn&& onStep, std::function<void()> onDone = {}) {
  if (!target) return;
  QPointer<ObjT> guard(target);
  animateScalar(
      target, tag ? tag : "motion_to", from, toVal, durationMs, easing,
      [guard, step = std::forward<Fn>(onStep)](qreal v) mutable {
        if (auto* raw = guard.data()) std::invoke(step, raw, v);
      },
      std::move(onDone));
}

template <typename ObjT>
  requires std::derived_from<ObjT, QObject>
inline void to(ObjT* target, qreal (ObjT::*getter)() const, void (ObjT::*setter)(qreal),
               qreal toVal, int durationMs = 180,
               QEasingCurve::Type easing = QEasingCurve::OutCubic,
               const char* tag = "motion_to", std::function<void()> onDone = {}) {
  if (!target || !getter || !setter) return;
  const qreal fromVal = (target->*getter)();
  to(target, tag, fromVal, toVal, durationMs, easing,
     [setter](ObjT* raw, qreal v) { (raw->*setter)(v); }, std::move(onDone));
}

template <typename ObjT>
  requires std::derived_from<ObjT, QObject>
inline void to(ObjT* target, void (ObjT::*setter)(qreal), qreal fromVal, qreal toVal,
               int durationMs = 180, QEasingCurve::Type easing = QEasingCurve::OutCubic,
               const char* tag = "motion_to", std::function<void()> onDone = {}) {
  if (!target || !setter) return;
  to(target, tag, fromVal, toVal, durationMs, easing,
     [setter](ObjT* raw, qreal v) { (raw->*setter)(v); }, std::move(onDone));
}

inline void toOpacity(QQuickItem* item, qreal toVal, int durationMs = 160,
                      QEasingCurve::Type easing = QEasingCurve::OutCubic,
                      std::function<void()> onDone = {}) {
  to(item, &QQuickItem::opacity, &QQuickItem::setOpacity, toVal, durationMs, easing,
     "motion_opacity", std::move(onDone));
}

inline void toScale(QQuickItem* item, qreal toVal, int durationMs = 180,
                    QEasingCurve::Type easing = QEasingCurve::OutCubic,
                    std::function<void()> onDone = {}) {
  to(item, &QQuickItem::scale, &QQuickItem::setScale, toVal, durationMs, easing,
     "motion_scale", std::move(onDone));
}

inline void toX(QQuickItem* item, qreal toVal, int durationMs = 180,
                QEasingCurve::Type easing = QEasingCurve::OutCubic,
                std::function<void()> onDone = {}) {
  to(item, &QQuickItem::x, &QQuickItem::setX, toVal, durationMs, easing,
     "motion_x", std::move(onDone));
}

inline void toY(QQuickItem* item, qreal toVal, int durationMs = 180,
                QEasingCurve::Type easing = QEasingCurve::OutCubic,
                std::function<void()> onDone = {}) {
  to(item, &QQuickItem::y, &QQuickItem::setY, toVal, durationMs, easing,
     "motion_y", std::move(onDone));
}
} // namespace Motion

// HiDPI GPU-Atlased Lucide Vector Icon
class Icon final : public QQuickItem {
  Q_OBJECT
public:
  explicit Icon(QQuickItem* parent = nullptr);

  void setIcon(IconId id);
  void setIconName(std::string_view name) { setIcon(iconIdFromName(name)); }
  void setSize(qreal px);
  void setStrokeWidth(qreal w);
  void setColorRole(ColorRole role);
  void setCustomColor(const QColor& color);
  void setVisibleInLayout(bool v);

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  void markDirtyVisual();

  IconId m_icon = IconId::None;
  qreal m_size = 16.0;
  qreal m_strokeWidth = 1.8;
  ColorRole m_colorRole = ColorRole::TextMuted;
  QColor m_customColor;
  qreal m_dpr = 1.0;
  bool m_texDirty = true;
};

// Native C++23 Coalesced Flexbox Layout Item
enum class FlexDirection { Column, Row };
enum class FlexAlign { Start, Center, End, Stretch };
enum class FlexJustify { Start, Center, End, SpaceBetween };
enum class CornerCurve { Continuous, Circular };

struct DragPayload {
  QList<QUrl> urls;
  QString badgeText;
  QImage preview;
  bool allowMove = true;
};

class FlexItem : public LayoutContainerBase {
  Q_OBJECT
public:
  explicit FlexItem(FlexDirection dir, QQuickItem* parent = nullptr);
  ~FlexItem() override;

  void setDirection(FlexDirection dir);
  [[nodiscard]] FlexDirection direction() const noexcept { return m_dir; }
  void setSpacing(qreal gap);
  void setAlign(FlexAlign align);
  void setJustify(FlexJustify justify);
  void setBackground(ColorRole role, qreal radius = 0.0);
  void setBackgroundRole(ColorRole role);
  void animateBackgroundRole(ColorRole role, int durationMs = 135);
  void setHoverRole(ColorRole role);
  void setCustomBackground(const QColor& color, qreal radius = -1.0);
  void animateCustomBackground(const QColor& color, int durationMs = 135);
  void setRadius(qreal radius);
  void setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft);
  void setCornerCurve(CornerCurve curve);
  [[nodiscard]] CornerCurve cornerCurve() const noexcept;
  void setGlass(GlassStyle style);
  void setGlassConfig(const LiquidGlassConfig& cfg);
  void setGlassBackdrop(QQuickItem* backdrop);
  void setGlassGroup(bool enabled = true) { setLiquidGlassGroup(this, enabled); }
  [[nodiscard]] bool isGlassGroup() const noexcept { return isLiquidGlassGroup(this); }
  [[nodiscard]] GlassStyle glassStyle() const noexcept { return m_glassStyle; }
  void setBorder(ColorRole role, qreal width = 1.0);
  void setCustomBorder(const QColor& color, qreal width = 1.0);
  void setVisibleInLayout(bool visible);
  void setOnClick(std::function<void()> cb);
  void setOnClickEx(std::function<void(Qt::KeyboardModifiers, Qt::MouseButton)> cb);
  void setOnDoubleClick(std::function<void()> cb);
  void setOnContextMenu(std::function<void(QPointF windowPos)> cb);
  void setOnDragStart(std::function<DragPayload()> cb);
  void setOnDragFinished(std::function<void(Qt::DropAction)> cb);
  void setOnDrop(std::function<void(const QList<QUrl>& urls, Qt::DropAction action)> cb,
                 std::function<bool(const QList<QUrl>&)> canAccept = {});
  void resetHover();

  void addChild(QQuickItem* child, qreal flexGrow = 0.0);
  void addChild(QQuickItem* child, qreal flexGrow, FlexAlign alignSelf);
  void removeChild(QQuickItem* child);
  void clearChildren();

  void relayout(bool force = false) override;

protected:
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void updatePolish() override;
  void onChildItemRemoved(QQuickItem* child) override;
  void dragEnterEvent(QDragEnterEvent* ev) override;
  void dragMoveEvent(QDragMoveEvent* ev) override;
  void dragLeaveEvent(QDragLeaveEvent* ev) override;
  void dropEvent(QDropEvent* ev) override;
  void hoverEnterEvent(QHoverEvent* ev) override;
  void hoverMoveEvent(QHoverEvent* ev) override;
  void hoverLeaveEvent(QHoverEvent* ev) override;

private:
  void ensureBgRect();
  void ensureGlassBg();
  void ensureClickArea();
  void syncBackgroundTheme(bool animate = false);
  void measureSubtree();
  void arrangeSubtree();

  FlexDirection m_dir;
  FlexAlign m_align = FlexAlign::Stretch;
  FlexJustify m_justify = FlexJustify::Start;
  qreal m_gap = 0.0;

  QQuickItem* m_bgRect = nullptr;
  LiquidGlassSurface* m_glassBg = nullptr;
  GlassStyle m_glassStyle = GlassStyle::None;
  bool m_glassCustomConfig = false;
  QQuickItem* m_clickArea = nullptr;
  ColorRole m_bgRole = ColorRole::Transparent;
  ColorRole m_hoverRole = ColorRole::Transparent;
  ColorRole m_borderRole = ColorRole::Transparent;
  QColor m_customBg;
  QColor m_customBorder;
  qreal m_bgRadius = 0.0;
  qreal m_borderWidth = 0.0;
  bool m_hovered = false;
  bool m_dropHovered = false;
  bool m_dragPressActive = false;
  bool m_draggedThisPress = false;
  QPointF m_dragPressPos;
  std::function<void()> m_onClick;
  std::function<void(Qt::KeyboardModifiers, Qt::MouseButton)> m_onClickEx;
  std::function<void()> m_onDoubleClick;
  std::function<void(QPointF)> m_onContextMenu;
  std::function<DragPayload()> m_onDragStart;
  std::function<void(Qt::DropAction)> m_onDragFinished;
  std::function<void(const QList<QUrl>&, Qt::DropAction)> m_onDrop;
  std::function<bool(const QList<QUrl>&)> m_canAcceptDrop;

  struct Entry {
    QQuickItem* item = nullptr;
    qreal grow = 0.0;
    bool hasAlignSelf = false;
    FlexAlign alignSelf = FlexAlign::Stretch;
    QMetaObject::Connection visConn;
    QMetaObject::Connection iwConn;
    QMetaObject::Connection ihConn;
  };
  std::vector<Entry> m_entries;
};

// Public Facade Widgets (no QtQuick private headers exposed)
enum class TextAlign { Start, Center, End };
enum class TextElide { None, Left, Middle, Right };
enum class ButtonVariant {
  Digit,
  Utility,
  Secondary = Utility,
  Operator,
  Primary,
  Ghost,
  Subtle,
  Danger,
  Outline,
};

class Label final : public QQuickItem {
  Q_OBJECT
public:
  explicit Label(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  void setText(const std::string& text) { setText(QString::fromStdString(text)); }
  [[nodiscard]] const QString& text() const noexcept { return m_cachedText; }
  void setFontSize(int px);
  void setFontWeight(QFont::Weight weight);
  void setOpticalSize(float opsz);
  void setLetterSpacing(qreal px);
  void setItalic(bool italic);
  void setMonospace(bool mono);
  void setColorRole(ColorRole role);
  void setCustomColor(const QColor& color);
  void setTextAlign(TextAlign align);
  void setElide(TextElide elide);
  void setMaxLines(int lines);
  void setWrap(bool wrap);
  void setFixedWidth(qreal w);
  void setVisibleInLayout(bool v);

private:
  void syncTheme();
  void syncImplicitFromText();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  QQuickItem* m_textItem = nullptr;
  QString m_cachedText;
  ColorRole m_colorRole = ColorRole::Text;
  QColor m_customColor;
  qreal m_fixedWidth = 0.0;
  int m_maxLines = 1;
  bool m_wrap = false;
  bool m_monospace = false;
};

class Button final : public QQuickItem {
  Q_OBJECT
public:
  explicit Button(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  void setText(const std::string& text) { setText(QString::fromStdString(text)); }
  [[nodiscard]] const QString& text() const noexcept { return m_text; }
  void setIcon(IconId id);
  void setIconSize(qreal px);
  void setFontSize(int px);
  void setFontWeight(QFont::Weight weight);
  void setTextAlign(TextAlign align);
  void setVariant(ButtonVariant variant);
  void setRadius(qreal r);
  void setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft);
  void setCornerCurve(CornerCurve curve);
  void setCircular(bool circular);
  void setGlass(GlassStyle style);
  void setGlassConfig(const LiquidGlassConfig& cfg);
  void setGlassBackdrop(QQuickItem* backdrop);
  void setGlassGroup(bool enabled = true) { setLiquidGlassGroup(this, enabled); }
  [[nodiscard]] bool isGlassGroup() const noexcept { return isLiquidGlassGroup(this); }
  [[nodiscard]] GlassStyle glassStyle() const noexcept { return m_glassStyle; }
  void setBorderRole(ColorRole role, qreal width = 1.0);
  void setCustomColors(const QColor& bg, const QColor& fg = QColor());
  void setControlHeight(qreal h);
  void setFixedWidth(qreal w);
  void setEnabled(bool enabled);
  void setActive(bool active);
  void setVisibleInLayout(bool v);
  void setOnClick(std::function<void()> cb);

private:
  void syncVisuals();
  void ensureGlassBg();
  void layoutContent();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void keyPressEvent(QKeyEvent* ev) override;

  QQuickItem* m_bgRect = nullptr;
  LiquidGlassSurface* m_glassBg = nullptr;
  GlassStyle m_glassStyle = GlassStyle::None;
  bool m_glassCustomConfig = false;
  QQuickItem* m_textItem = nullptr;
  Icon* m_iconItem = nullptr;
  QQuickItem* m_mouseArea = nullptr;
  QString m_text;
  IconId m_icon = IconId::None;
  qreal m_iconSize = 15.0;
  ButtonVariant m_variant = ButtonVariant::Digit;
  TextAlign m_textAlign = TextAlign::Center;
  ColorRole m_borderRole = ColorRole::Transparent;
  qreal m_borderWidth = 0.0;
  QColor m_customBg;
  QColor m_customFg;
  qreal m_fixedWidth = 0.0;
  bool m_circular = false;
  bool m_enabled = true;
  bool m_active = false;
  bool m_hovered = false;
  bool m_pressed = false;
  bool m_focused = false;
  std::function<void()> m_onClick;
};

class Segmented final : public QQuickItem {
  Q_OBJECT
public:
  explicit Segmented(QQuickItem* parent = nullptr);

  void setOptions(const std::vector<QString>& labels);
  void setSelectedIndex(int index);
  [[nodiscard]] int selectedIndex() const noexcept { return m_selected; }
  void setControlHeight(qreal h);
  void setOnChanged(std::function<void(int)> cb);

private:
  void syncVisuals();
  void layoutSegments();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  QQuickItem* m_track = nullptr;
  QQuickItem* m_pill = nullptr;
  struct SegBtn {
    QQuickItem* label = nullptr;
    QQuickItem* mouse = nullptr;
  };
  std::vector<SegBtn> m_segs;
  int m_selected = 0;
  std::function<void(int)> m_onChanged;
};

class TextField final : public QQuickItem {
  Q_OBJECT
public:
  explicit TextField(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  [[nodiscard]] QString text() const;
  void setPlaceholder(const QString& placeholder);
  void setPasswordMode(bool password);
  void setLeadingIcon(IconId id);
  void setRadius(qreal r);
  void setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft);
  void setCornerCurve(CornerCurve curve);
  void setControlHeight(qreal h);
  void setFixedWidth(qreal w);
  void setBorderless(bool borderless);
  void setFontSize(int px);
  void setCustomTextColor(const QColor& color);
  void setCustomPlaceholderColor(const QColor& color);
  void focusInput();
  void clearFocus();
  [[nodiscard]] bool isFocused() const noexcept { return m_focused; }
  void selectRange(int start, int end);
  void selectAll();
  void setCursorPosition(int pos);
  void clear();
  void setOnTextChanged(std::function<void(const QString&)> cb);
  void setOnAccepted(std::function<void()> cb);
  void setOnKeyPressed(std::function<bool(int key, Qt::KeyboardModifiers mods)> cb);
  [[nodiscard]] bool dispatchKeyPress(int key, Qt::KeyboardModifiers mods);

private:
  void syncVisuals();
  void layoutParts();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  QQuickItem* m_bgRect = nullptr;
  Icon* m_leadingIcon = nullptr;
  QQuickItem* m_input = nullptr;
  QQuickItem* m_placeholder = nullptr;
  Button* m_clearBtn = nullptr;
  QQuickItem* m_clickFocus = nullptr;
  bool m_focused = false;
  bool m_borderless = false;
  QColor m_customTextColor;
  QColor m_customPlaceholderColor;
  std::function<void(const QString&)> m_onTextChanged;
  std::function<void()> m_onAccepted;
  std::function<bool(int, Qt::KeyboardModifiers)> m_onKeyPressed;
};

class UsageBar final : public QQuickItem {
  Q_OBJECT
public:
  explicit UsageBar(QQuickItem* parent = nullptr);

  void setValue(double ratio01);
  [[nodiscard]] double value() const noexcept { return m_value; }
  void setColorRole(ColorRole role);
  void setTrackRole(ColorRole role);
  void setBarHeight(qreal h);
  void setFixedWidth(qreal w);

private:
  void syncVisuals();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  QQuickItem* m_track = nullptr;
  QQuickItem* m_fill = nullptr;
  double m_value = 0.0;
  ColorRole m_colorRole = ColorRole::Accent;
  ColorRole m_trackRole = ColorRole::SurfaceHighest;
};

class Sparkline final : public QQuickItem {
  Q_OBJECT
public:
  explicit Sparkline(QQuickItem* parent = nullptr);

  void setSamples(const std::vector<double>& samples);
  void setMaxValue(double maxVal);
  void setColorRole(ColorRole role);
  void setControlHeight(qreal h);

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  std::vector<double> m_samples;
  double m_maxValue = 100.0;
  ColorRole m_colorRole = ColorRole::Accent;
  qreal m_dpr = 1.0;
  bool m_dirty = true;
};

class Divider final : public QQuickItem {
  Q_OBJECT
public:
  explicit Divider(bool vertical = false, QQuickItem* parent = nullptr);

  void setColorRole(ColorRole role);

private:
  void syncTheme();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  QQuickItem* m_rect = nullptr;
  ColorRole m_role = ColorRole::Border;
  bool m_vertical = false;
};

class Spacer final : public QQuickItem {
  Q_OBJECT
public:
  explicit Spacer(QQuickItem* parent = nullptr)
      : QQuickItem(parent) {
    setImplicitWidth(0.0);
    setImplicitHeight(0.0);
  }
};

// Core Desktop Controls (Settings / FileChooser / Files / Media / Calc)
class ScrollView final : public QQuickItem {
  Q_OBJECT
public:
  explicit ScrollView(QQuickItem* parent = nullptr);

  [[nodiscard]] FlexItem* content() const noexcept { return m_content; }
  void setContentPadding(qreal vertical, qreal horizontal);
  void setContentSpacing(qreal gap);
  void scrollToTop();
  [[nodiscard]] qreal contentY() const;
  void setContentY(qreal y);
  void ensureRangeVisible(qreal top, qreal bottom, qreal margin = 0.0);
  void syncContentGeometry();

private:
  void syncScrollbar();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  QQuickItem* m_flick = nullptr;
  FlexItem* m_content = nullptr;
  QQuickItem* m_scrollThumb = nullptr;
  bool m_syncing = false;
};

class Switch final : public QQuickItem {
  Q_OBJECT
public:
  explicit Switch(QQuickItem* parent = nullptr);

  void setChecked(bool checked);
  [[nodiscard]] bool isChecked() const noexcept { return m_checked; }
  void setEnabled(bool enabled);
  void setOnToggled(std::function<void(bool)> cb);

private:
  void syncVisuals();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void keyPressEvent(QKeyEvent* ev) override;

  QQuickItem* m_track = nullptr;
  QQuickItem* m_knob = nullptr;
  QQuickItem* m_mouseArea = nullptr;
  bool m_checked = false;
  bool m_enabled = true;
  bool m_hovered = false;
  bool m_focused = false;
  std::function<void(bool)> m_onToggled;
};

class CheckBox final : public QQuickItem {
  Q_OBJECT
public:
  explicit CheckBox(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  void setChecked(bool checked);
  [[nodiscard]] bool isChecked() const noexcept { return m_checked; }
  void setEnabled(bool enabled);
  void setOnToggled(std::function<void(bool)> cb);

private:
  void syncVisuals();
  void layoutParts();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void keyPressEvent(QKeyEvent* ev) override;

  QQuickItem* m_box = nullptr;
  Icon* m_checkIcon = nullptr;
  QQuickItem* m_label = nullptr;
  QQuickItem* m_mouseArea = nullptr;
  QString m_text;
  bool m_checked = false;
  bool m_enabled = true;
  bool m_hovered = false;
  bool m_focused = false;
  std::function<void(bool)> m_onToggled;
};

class Slider final : public QQuickItem {
  Q_OBJECT
public:
  explicit Slider(QQuickItem* parent = nullptr);

  void setRange(double minVal, double maxVal);
  void setValue(double val);
  [[nodiscard]] double value() const noexcept { return m_value; }
  void setStep(double step);
  void setEnabled(bool enabled);
  void setOnValueChanged(std::function<void(double)> cb);

private:
  void updateFromX(qreal x);
  void syncVisuals();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void keyPressEvent(QKeyEvent* ev) override;

  QQuickItem* m_track = nullptr;
  QQuickItem* m_fill = nullptr;
  QQuickItem* m_knob = nullptr;
  QQuickItem* m_mouseArea = nullptr;
  double m_min = 0.0;
  double m_max = 100.0;
  double m_value = 50.0;
  double m_step = 0.0;
  bool m_enabled = true;
  bool m_hovered = false;
  bool m_dragging = false;
  bool m_focused = false;
  std::function<void(double)> m_onValueChanged;
};

struct MenuItem {
  QString label;
  QString shortcut;
  IconId icon = IconId::None;
  bool checked = false;
  bool danger = false;
  bool enabled = true;
  bool separator = false;
  std::function<void()> onTriggered;

  static MenuItem makeSeparator() {
    MenuItem m;
    m.separator = true;
    return m;
  }
};

// Shows a clean Lerp popover/context menu inside Window's OverlayLayer (auto-clamped + Escape/outside dismiss).
void showContextMenu(Window* win, QPointF windowPos, const std::vector<MenuItem>& items, qreal minWidth = 190.0);

class ComboBox final : public QQuickItem {
  Q_OBJECT
public:
  explicit ComboBox(QQuickItem* parent = nullptr);

  void setOptions(const std::vector<QString>& options);
  void setSelectedIndex(int index);
  [[nodiscard]] int selectedIndex() const noexcept { return m_selected; }
  [[nodiscard]] QString currentText() const;
  void setControlHeight(qreal h);
  void setFixedWidth(qreal w);
  void setFlat(bool flat);
  void setEnabled(bool enabled);
  void setOnChanged(std::function<void(int)> cb);

private:
  void openPopup();
  void syncVisuals();
  void layoutParts();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void keyPressEvent(QKeyEvent* ev) override;

  QQuickItem* m_bgRect = nullptr;
  QQuickItem* m_label = nullptr;
  Icon* m_chevron = nullptr;
  QQuickItem* m_mouseArea = nullptr;
  std::vector<QString> m_options;
  int m_selected = 0;
  qreal m_fixedWidth = 0.0;
  bool m_flat = true;
  bool m_enabled = true;
  bool m_hovered = false;
  bool m_focused = false;
  std::function<void(int)> m_onChanged;
};

// SplitView (Resizable Sidebar + Main Pane, Collapsible)
class SplitView final : public QQuickItem {
  Q_OBJECT
public:
  explicit SplitView(FlexDirection dir = FlexDirection::Row, QQuickItem* parent = nullptr);

  void setFirstPane(QQuickItem* item, qreal initialSize = 240.0, qreal minSize = 140.0, qreal maxSize = 460.0);
  void setSecondPane(QQuickItem* item);
  void setFirstVisible(bool visible);
  [[nodiscard]] bool isFirstVisible() const noexcept { return m_firstVisible; }
  void setFirstSize(qreal px);
  [[nodiscard]] qreal firstSize() const noexcept { return m_firstSize; }

private:
  void layoutPanes();
  void syncHandleTheme();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

  FlexDirection m_dir;
  QPointer<QQuickItem> m_first;
  QPointer<QQuickItem> m_second;
  QQuickItem* m_handleLine = nullptr;
  QQuickItem* m_handleDrag = nullptr;
  qreal m_firstSize = 240.0;
  qreal m_minFirst = 140.0;
  qreal m_maxFirst = 460.0;
  qreal m_animProgress = 1.0;
  bool m_firstVisible = true;
  bool m_handleHovered = false;
  qreal m_dragStartPos = 0.0;
  qreal m_dragStartSize = 240.0;
};

// ImageView (HiDPI GPU QSGImageNode)
enum class ImageFit { Contain, Cover, Stretch };

class ImageView final : public QQuickItem {
  Q_OBJECT
public:
  explicit ImageView(QQuickItem* parent = nullptr);

  void setImage(const QImage& image);
  void setFilePath(const QString& path);
  void clear();
  void setFit(ImageFit fit);
  void setRadius(qreal r);
  void setFixedSize(qreal w, qreal h);

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  QImage m_image;
  qint64 m_sourceCacheKey = 0;
  ImageFit m_fit = ImageFit::Contain;
  qreal m_radius = 0.0;
  QSize m_lastRenderPx;
  bool m_lastMipmapped = false;
  bool m_texDirty = true;
};

// Recycled C++23 VirtualList & VirtualGrid (O(1) Viewport Pool)
struct VirtualRow {
  virtual ~VirtualRow() = default;
  virtual QQuickItem* rootItem() const noexcept = 0;
  virtual void bind(int index) = 0;
  int boundIndex = -1;
};

class VirtualList final : public QQuickItem {
  Q_OBJECT
public:
  explicit VirtualList(QQuickItem* parent = nullptr);
  ~VirtualList() override;

  void setRowHeight(qreal px);
  void setSpacing(qreal px);
  void setOverscan(int rows);
  void setRowFactory(std::function<std::unique_ptr<VirtualRow>(QQuickItem* contentParent)> factory);
  void setCount(int count);
  void refreshVisible();
  void scrollToIndex(int index);
  [[nodiscard]] int visibleRows() const noexcept;
  void setOnBackgroundClick(std::function<void()> cb);
  void setOnBackgroundContextMenu(std::function<void(QPointF)> cb);

private:
  void clearRows(bool synchronous = false);
  void syncViewport(bool forceRebind);
  void syncScrollbar();
  void ensureBgMouseArea();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

  QQuickItem* m_flick = nullptr;
  QQuickItem* m_bgMouse = nullptr;
  QQuickItem* m_scrollThumb = nullptr;
  std::function<std::unique_ptr<VirtualRow>(QQuickItem*)> m_factory;
  std::function<void()> m_onBgClick;
  std::function<void(QPointF)> m_onBgContextMenu;
  qreal m_rowHeight = 32.0;
  qreal m_spacing = 0.0;
  int m_overscan = 3;
  int m_count = 0;
  std::unordered_map<int, std::unique_ptr<VirtualRow>> m_active;
  std::vector<std::unique_ptr<VirtualRow>> m_freePool;
};

class VirtualGrid final : public QQuickItem {
  Q_OBJECT
public:
  explicit VirtualGrid(QQuickItem* parent = nullptr);
  ~VirtualGrid() override;

  void setCellSize(qreal width, qreal height);
  void setSpacing(qreal px);
  void setPadding(qreal px);
  void setOverscanRows(int rows);
  void setCellFactory(std::function<std::unique_ptr<VirtualRow>(QQuickItem* contentParent)> factory);
  void setCount(int count);
  void refreshVisible();
  void scrollToIndex(int index);
  [[nodiscard]] int columns() const noexcept { return computeColumns(); }
  [[nodiscard]] int visibleRows() const noexcept;
  void setOnBackgroundClick(std::function<void()> cb);
  void setOnBackgroundContextMenu(std::function<void(QPointF)> cb);

private:
  void clearCells(bool synchronous = false);
  int computeColumns() const noexcept;
  void updateContentHeight();
  void syncViewport(bool forceRebind);
  void syncScrollbar();
  void ensureBgMouseArea();
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

  QQuickItem* m_flick = nullptr;
  QQuickItem* m_bgMouse = nullptr;
  QQuickItem* m_scrollThumb = nullptr;
  std::function<std::unique_ptr<VirtualRow>(QQuickItem*)> m_factory;
  std::function<void()> m_onBgClick;
  std::function<void(QPointF)> m_onBgContextMenu;
  qreal m_cellW = 128.0;
  qreal m_cellH = 128.0;
  qreal m_spacing = 10.0;
  qreal m_padding = 10.0;
  int m_overscanRows = 2;
  int m_count = 0;
  std::unordered_map<int, std::unique_ptr<VirtualRow>> m_active;
  std::vector<std::unique_ptr<VirtualRow>> m_freePool;
};

// Native Wayland Layer-Shell Overlay Config (canonical definition in ShellSurface.hpp)
using LayerShellConfig = LayerSurfaceConfig;

inline LayerShellConfig defaultWindowLayerShell() noexcept {
  LayerShellConfig c;
  c.keyboard = LayerKeyboard::Exclusive;
  return c;
}

// Native Lerp CSD Window (8-Edge Resize, OverlayLayer, Modal Result)
struct WindowConfig {
  QString title = QStringLiteral("Lerp");
  QString appId = QStringLiteral("org.lerp.App");
  int width = 390;
  int height = 580;
  int minWidth = 340;
  int minHeight = 460;
  qreal headerHeight = Tokens::ControlSize::Header;
  qreal windowRadius = Tokens::Radius::Window;
  bool frameless = true;
  bool showHeader = true;
  bool showMinimize = true;
  bool showMaximize = true;
  ColorRole frameBgRole = ColorRole::WindowBg;
  LayerShellConfig layerShell = defaultWindowLayerShell();
};

enum class ToastTone { Neutral, Success, Warning, Danger };

struct ShortcutHint {
  QString keys;
  QString description;
};

struct ShortcutGroup {
  QString title;
  std::vector<ShortcutHint> items;
};

class Window final : public QQuickWindow {
  Q_OBJECT
public:
  explicit Window(const WindowConfig& cfg);
  ~Window() override = default;

  [[nodiscard]] FlexItem* headerBar() const noexcept { return m_headerBar; }
  [[nodiscard]] FlexItem* headerLeft() const noexcept { return m_headerLeft; }
  [[nodiscard]] FlexItem* headerCenter() const noexcept { return m_headerCenter; }
  [[nodiscard]] FlexItem* headerActions() const noexcept { return m_headerActions; }
  void setHeaderCenterLeftInset(qreal px);
  [[nodiscard]] FlexItem* contentRoot() const noexcept { return m_content; }
  [[nodiscard]] const QString& appId() const noexcept { return m_appId; }

  // OverlayLayer: hosts Popovers and Modal Dialogs.
  // Takes QObject ownership of `content`; automatically dismisses on Escape or outside click.
  void showOverlay(QQuickItem* content, QPointF pos, bool modalBackdrop = false, std::function<void()> onDismiss = {});
  void hideOverlay();
  [[nodiscard]] bool hasOverlay() const noexcept { return m_overlayContent != nullptr; }

  // 2nd-tier PopupMenu slot above OverlayLayer so ContextMenus & ComboBox dropdowns
  // opened inside a popover/modal never destroy their parent overlay.
  void showPopupMenu(QQuickItem* content, QPointF pos, std::function<void()> onDismiss = {});
  void hidePopupMenu();
  [[nodiscard]] bool hasPopupMenu() const noexcept { return m_popupContent != nullptr; }

  // Modal result completion (for --wait portals such as FileChooser).
  void finishModal(const QString& result);
  [[nodiscard]] bool hasModalResult() const noexcept { return m_hasModalResult; }
  [[nodiscard]] const QString& modalResult() const noexcept { return m_modalResult; }

  // Non-blocking bottom-center toast banner with optional action button (e.g. Undo).
  void showToast(const QString& text, ToastTone tone = ToastTone::Neutral, int durationMs = 2600,
                 const QString& actionLabel = {}, std::function<void()> onAction = {});
  void hideToast();

  // Standard GNOME-style keyboard shortcuts sheet (bound to Ctrl+? / F1).
  void showShortcutsSheet(const QString& appTitle, const std::vector<ShortcutGroup>& groups);

  void addShortcut(const QKeySequence& seq, std::function<void()> cb);
  void setKeyHandler(std::function<bool(int key, Qt::KeyboardModifiers mods, const QString& text)> fn) {
    m_keyHandler = std::move(fn);
  }
  void setKeyReleaseHandler(std::function<bool(int key, Qt::KeyboardModifiers mods)> fn) {
    m_keyReleaseHandler = std::move(fn);
  }
  void setWheelHandler(std::function<bool(const QPoint& angleDelta, Qt::KeyboardModifiers mods, const QPointF& pos)> fn) {
    m_wheelHandler = std::move(fn);
  }
  void setCloseHandler(std::function<bool()> fn) { m_closeHandler = std::move(fn); }
  void relayoutIfDirty(bool force = false);
  void toggleMaximize();
  void attachDragArea(QQuickItem* target);
  FlexItem* createWindowControls();
  void setLayerShell(const LayerShellConfig& cfg);
  [[nodiscard]] bool isLayerShell() const noexcept { return m_layerShell.enabled; }

signals:
  void closed();
  void modalFinished(const QString& result);

protected:
  bool event(QEvent* ev) override;
  void closeEvent(QCloseEvent* ev) override;
  void resizeEvent(QResizeEvent* ev) override;
  void keyPressEvent(QKeyEvent* ev) override;
  void keyReleaseEvent(QKeyEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseMoveEvent(QMouseEvent* ev) override;

private:
  Qt::Edges resizeEdgesAt(const QPointF& pos) const noexcept;
  void syncChromeTheme();
  void positionHeaderCenter();
  bool isTextInputFocused() const;
  TextField* focusedTextField() const;
  void positionToast();

  QString m_appId;
  qreal m_windowRadius = 16.0;
  bool m_frameless = true;
  bool m_showHeader = true;
  bool m_showMinimize = true;
  bool m_showMaximize = true;
  bool m_resizeCursorActive = false;
  ColorRole m_frameBgRole = ColorRole::WindowBg;
  LayerShellConfig m_layerShell;
  QQuickItem* m_frameBg = nullptr;
  QQuickItem* m_headerDrag = nullptr;
  FlexItem* m_rootCol = nullptr;
  FlexItem* m_headerBar = nullptr;
  FlexItem* m_headerLeft = nullptr;
  FlexItem* m_headerCenter = nullptr;
  FlexItem* m_headerActions = nullptr;
  qreal m_headerCenterLeftInset = 0.0;
  FlexItem* m_content = nullptr;

  QQuickItem* m_overlayScrim = nullptr;
  QQuickItem* m_overlayClickCatcher = nullptr;
  QPointer<QQuickItem> m_overlayContent;
  std::function<void()> m_onOverlayDismiss;

  QQuickItem* m_popupClickCatcher = nullptr;
  QPointer<QQuickItem> m_popupContent;
  std::function<void()> m_onPopupDismiss;

  QPointer<FlexItem> m_toastItem;
  QTimer* m_toastTimer = nullptr;

  bool m_hasModalResult = false;
  QString m_modalResult;

  struct ShortcutEntry {
    QKeyCombination combo;
    std::function<void()> cb;
  };
  std::vector<ShortcutEntry> m_shortcuts;
  std::function<bool(int, Qt::KeyboardModifiers, const QString&)> m_keyHandler;
  std::function<bool(int, Qt::KeyboardModifiers)> m_keyReleaseHandler;
  std::function<bool(const QPoint&, Qt::KeyboardModifiers, const QPointF&)> m_wheelHandler;
  std::function<bool()> m_closeHandler;
};

// Runtime Helpers (SharedRhiRenderLoop QRhi prewarm)
void configureProcessDefaults();
void installAndPrewarmSharedRhi();
bool tryLaunchViaPool(const char* appName, int argc, char* argv[]);

} // namespace lerp::kit

#include "lerp/kit/Components.hpp"
#include "lerp/kit/Widgets.hpp"
