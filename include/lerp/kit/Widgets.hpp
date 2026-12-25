#pragma once

// LerpKit Desktop Widget Library (C++23, direct QtQuick scene graph).
// Covers the full desktop UI vocabulary: layouts, preferences/form rows, navigation,
// sidebars, tabs, view switchers, chips, cards, banners, avatars, spinners, and dialogs.

#include "lerp/kit/LerpKit.hpp"

#include <QColor>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

class QTimer;

namespace lerp::kit {

// Header & Title
class WindowTitle final : public FlexItem {
  Q_OBJECT
public:
  explicit WindowTitle(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setSubtitle(const QString& subtitle);
  void setSubtitleElide(TextElide elide);
  void setModified(bool modified);
  void setAlign(FlexAlign align);

  [[nodiscard]] QString title() const noexcept { return m_title; }
  [[nodiscard]] QString subtitle() const noexcept { return m_subtitle; }
  [[nodiscard]] bool isModified() const noexcept { return m_modified; }

private:
  QString m_title;
  QString m_subtitle;
  bool m_modified = false;
  FlexItem* m_titleRow = nullptr;
  FlexItem* m_modDot = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_subLbl = nullptr;
};

// Reusable CSD HeaderBar for full-height split-sidebar windows (left / mathematically centered / right + window controls).
class HeaderBar final : public FlexItem {
  Q_OBJECT
public:
  explicit HeaderBar(QQuickItem* parent = nullptr);

  [[nodiscard]] FlexItem* left() const noexcept { return m_left; }
  [[nodiscard]] FlexItem* center() const noexcept { return m_center; }
  [[nodiscard]] FlexItem* right() const noexcept { return m_right; }

  void attachToWindow(Window* win, bool showWindowControls = false);
  void setHeightPx(qreal h);

protected:
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  void positionCenter();

  FlexItem* m_left = nullptr;
  FlexItem* m_center = nullptr;
  FlexItem* m_right = nullptr;
  QPointer<QQuickItem> m_winControls;
  bool m_positioning = false;
};

// Responsive Layouts (Clamp, WrapBox, FormLayout, Card)
class Clamp final : public QQuickItem {
  Q_OBJECT
public:
  explicit Clamp(QQuickItem* parent = nullptr);
  ~Clamp() override;

  void setMaximumSize(qreal maxPx);
  void setTighteningThreshold(qreal thresholdPx);
  void setPadding(qreal vertical, qreal horizontal);
  void setChild(QQuickItem* child);
  [[nodiscard]] QQuickItem* child() const noexcept { return m_child; }
  [[nodiscard]] qreal maximumSize() const noexcept { return m_maxSize; }

protected:
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void updatePolish() override;

private:
  void layoutChild();

  QPointer<QQuickItem> m_child;
  qreal m_maxSize = 640.0;
  qreal m_tightening = 420.0;
  qreal m_padV = 0.0;
  qreal m_padH = 16.0;
};

class WrapBox final : public QQuickItem {
  Q_OBJECT
public:
  explicit WrapBox(QQuickItem* parent = nullptr);
  ~WrapBox() override;

  void setSpacing(qreal horizontalGap, qreal verticalGap = -1.0);
  void setPadding(qreal vertical, qreal horizontal);
  void addChild(QQuickItem* child);
  void clearChildren();

protected:
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void updatePolish() override;

private:
  void relayout();

  std::vector<QPointer<QQuickItem>> m_children;
  qreal m_hGap = 8.0;
  qreal m_vGap = 8.0;
  qreal m_padV = 0.0;
  qreal m_padH = 0.0;
};

// Classic two-column desktop form layout (aligned labels + controls + sections).
class FormLayout final : public FlexItem {
  Q_OBJECT
public:
  explicit FormLayout(QQuickItem* parent = nullptr);

  void setLabelWidth(qreal px);
  void addSection(const QString& title);
  void addRow(const QString& label, QQuickItem* field, qreal fieldGrow = 1.0);
  void addSeparator();

private:
  qreal m_labelWidth = 148.0;
};

// Elevated content card with optional banner image/icon, title, subtitle, body, and actions.
class Card final : public FlexItem {
  Q_OBJECT
public:
  explicit Card(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setSubtitle(const QString& subtitle);
  void setIcon(IconId icon, ColorRole role = ColorRole::TextMuted);
  void setBannerImage(const QImage& image, qreal height = 128.0);
  void setBody(QQuickItem* body);
  void addFooterAction(const QString& label, ButtonVariant variant, std::function<void()> onClick);
  void setClickable(std::function<void()> onClick);

private:
  ImageView* m_banner = nullptr;
  FlexItem* m_inner = nullptr;
  FlexItem* m_hdrRow = nullptr;
  FlexItem* m_iconWrap = nullptr;
  Icon* m_icon = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_subLbl = nullptr;
  FlexItem* m_bodySlot = nullptr;
  FlexItem* m_footerRow = nullptr;
};

// Preferences & Form Rows
class ActionRow : public FlexItem {
  Q_OBJECT
public:
  explicit ActionRow(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setSubtitle(const QString& subtitle);
  void setIcon(IconId icon, ColorRole role = ColorRole::TextMuted);
  void setActivatable(bool activatable);
  void setShowChevron(bool show);
  void setEnabled(bool enabled);

  void addPrefix(QQuickItem* item);
  void addSuffix(QQuickItem* item);
  void setOnActivated(std::function<void()> cb);

  [[nodiscard]] QString title() const noexcept { return m_title; }
  [[nodiscard]] QString subtitle() const noexcept { return m_subtitle; }
  [[nodiscard]] bool isEnabled() const noexcept { return m_enabled; }

protected:
  FlexItem* prefixBox() const noexcept { return m_prefixBox; }
  FlexItem* suffixBox() const noexcept { return m_suffixBox; }

private:
  void syncState();

  QString m_title;
  QString m_subtitle;
  bool m_activatable = false;
  bool m_enabled = true;
  FlexItem* m_prefixBox = nullptr;
  Icon* m_icon = nullptr;
  FlexItem* m_textCol = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_subLbl = nullptr;
  FlexItem* m_suffixBox = nullptr;
  Icon* m_chevron = nullptr;
  std::function<void()> m_onActivated;
};

class SwitchRow final : public ActionRow {
  Q_OBJECT
public:
  explicit SwitchRow(QQuickItem* parent = nullptr);

  void setChecked(bool checked);
  [[nodiscard]] bool isChecked() const noexcept;
  void setOnToggled(std::function<void(bool)> cb);
  [[nodiscard]] Switch* toggleSwitch() const noexcept { return m_switch; }

private:
  Switch* m_switch = nullptr;
  std::function<void(bool)> m_onToggled;
};

class CheckRow final : public ActionRow {
  Q_OBJECT
public:
  explicit CheckRow(QQuickItem* parent = nullptr);

  void setChecked(bool checked);
  [[nodiscard]] bool isChecked() const noexcept;
  void setOnToggled(std::function<void(bool)> cb);
  [[nodiscard]] CheckBox* checkBox() const noexcept { return m_check; }

private:
  CheckBox* m_check = nullptr;
  std::function<void(bool)> m_onToggled;
};

class ComboRow final : public ActionRow {
  Q_OBJECT
public:
  explicit ComboRow(QQuickItem* parent = nullptr);

  void setOptions(const std::vector<QString>& options);
  void setSelectedIndex(int index);
  [[nodiscard]] int selectedIndex() const noexcept;
  [[nodiscard]] QString currentText() const;
  void setComboWidth(qreal width);
  void setOnChanged(std::function<void(int)> cb);
  [[nodiscard]] ComboBox* comboBox() const noexcept { return m_combo; }

private:
  ComboBox* m_combo = nullptr;
};

class EntryRow final : public FlexItem {
  Q_OBJECT
public:
  explicit EntryRow(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setText(const QString& text);
  [[nodiscard]] QString text() const;
  void setPlaceholder(const QString& placeholder);
  void setPasswordMode(bool password);
  void setShowApplyButton(bool show);
  void setErrorText(const QString& error);

  void setOnTextChanged(std::function<void(const QString&)> cb);
  void setOnApply(std::function<void(const QString&)> cb);
  [[nodiscard]] TextField* textField() const noexcept { return m_field; }

private:
  Label* m_titleLbl = nullptr;
  TextField* m_field = nullptr;
  Button* m_revealBtn = nullptr;
  Button* m_applyBtn = nullptr;
  Label* m_errorLbl = nullptr;
  bool m_passwordMode = false;
  bool m_revealed = false;
  bool m_showApply = false;
  std::function<void(const QString&)> m_onTextChanged;
  std::function<void(const QString&)> m_onApply;
};

class SpinRow final : public ActionRow {
  Q_OBJECT
public:
  explicit SpinRow(QQuickItem* parent = nullptr);

  void setRange(double minVal, double maxVal);
  void setStep(double step);
  void setDecimals(int decimals);
  void setUnitSuffix(const QString& suffix);
  void setValue(double value);
  [[nodiscard]] double value() const noexcept { return m_value; }
  void setOnValueChanged(std::function<void(double)> cb);

private:
  void stepBy(double delta);
  void syncValue();

  double m_min = 0.0;
  double m_max = 100.0;
  double m_step = 1.0;
  double m_value = 0.0;
  int m_decimals = 0;
  QString m_suffix;
  Button* m_decBtn = nullptr;
  Label* m_valLbl = nullptr;
  Button* m_incBtn = nullptr;
  std::function<void(double)> m_onValueChanged;
};

class SliderRow final : public ActionRow {
  Q_OBJECT
public:
  explicit SliderRow(QQuickItem* parent = nullptr);

  void setRange(double minVal, double maxVal);
  void setStep(double step);
  void setUnitSuffix(const QString& suffix);
  void setDecimals(int decimals);
  void setSliderWidth(qreal width);
  void setValue(double value);
  [[nodiscard]] double value() const noexcept;
  void setOnValueChanged(std::function<void(double)> cb);
  [[nodiscard]] Slider* slider() const noexcept { return m_slider; }

private:
  void syncReadout();

  Label* m_valLbl = nullptr;
  Slider* m_slider = nullptr;
  QString m_suffix;
  int m_decimals = 0;
  std::function<void(double)> m_onValueChanged;
};

// Settings row with circular accent/color swatch circles (double-ring active indicator).
class ColorRow final : public ActionRow {
  Q_OBJECT
public:
  explicit ColorRow(QQuickItem* parent = nullptr);

  void setColors(const std::vector<QColor>& colors);
  void setSelectedIndex(int index);
  [[nodiscard]] int selectedIndex() const noexcept { return m_selected; }
  [[nodiscard]] QColor selectedColor() const;
  void setOnSelected(std::function<void(int index, const QColor& color)> cb);

private:
  void rebuildSwatches();

  FlexItem* m_swatchRow = nullptr;
  std::vector<QColor> m_colors;
  int m_selected = 0;
  std::function<void(int, const QColor&)> m_onSelected;
};

class ExpanderRow final : public FlexItem {
  Q_OBJECT
public:
  explicit ExpanderRow(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setSubtitle(const QString& subtitle);
  void setIcon(IconId icon, ColorRole role = ColorRole::TextMuted);
  void setExpanded(bool expanded);
  [[nodiscard]] bool isExpanded() const noexcept { return m_expanded; }
  void setShowEnableSwitch(bool show);
  void setEnableSwitchChecked(bool checked);
  [[nodiscard]] bool isEnableSwitchChecked() const noexcept;

  void addRow(QQuickItem* row);
  void clearRows();
  void setOnExpandedChanged(std::function<void(bool)> cb);
  void setOnEnableToggled(std::function<void(bool)> cb);

private:
  void syncExpanded();

  ActionRow* m_header = nullptr;
  Switch* m_enableSwitch = nullptr;
  Icon* m_chevron = nullptr;
  Divider* m_bodyDivider = nullptr;
  FlexItem* m_body = nullptr;
  int m_rowCount = 0;
  bool m_expanded = false;
  std::function<void(bool)> m_onExpandedChanged;
  std::function<void(bool)> m_onEnableToggled;
};

enum class RowTone { Default, Suggested, Destructive };

class ButtonRow final : public FlexItem {
  Q_OBJECT
public:
  explicit ButtonRow(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setStartIcon(IconId icon);
  void setEndIcon(IconId icon);
  void setTone(RowTone tone);
  void setEnabled(bool enabled);
  void setOnActivated(std::function<void()> cb);

private:
  void syncTheme();

  Icon* m_startIc = nullptr;
  Label* m_titleLbl = nullptr;
  Icon* m_endIc = nullptr;
  RowTone m_tone = RowTone::Default;
  bool m_enabled = true;
  std::function<void()> m_onActivated;
};

class PreferencesGroup final : public FlexItem {
  Q_OBJECT
public:
  explicit PreferencesGroup(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setDescription(const QString& desc);
  void setHeaderSuffix(QQuickItem* suffix);
  void addRow(QQuickItem* row);
  void clearRows();
  [[nodiscard]] int rowCount() const noexcept { return m_rowCount; }

private:
  void syncHeaderVisibility();
  void syncRowRadii();

  FlexItem* m_headerRow = nullptr;
  FlexItem* m_headerTexts = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_descLbl = nullptr;
  QPointer<QQuickItem> m_headerSuffix;
  FlexItem* m_card = nullptr;
  std::vector<QPointer<FlexItem>> m_rowItems;
  int m_rowCount = 0;
};

class PreferencesPage final : public FlexItem {
  Q_OBJECT
public:
  explicit PreferencesPage(QQuickItem* parent = nullptr);

  void setMaximumWidth(qreal maxPx);
  void addGroup(PreferencesGroup* group);
  void addWidget(QQuickItem* item);
  void scrollToTop();
  [[nodiscard]] FlexItem* groupsContainer() const noexcept { return m_stack; }

private:
  ScrollView* m_scroll = nullptr;
  Clamp* m_clamp = nullptr;
  FlexItem* m_stack = nullptr;
};

// Interactive Controls (Chip, ShortcutLabel, SearchField, SplitButton, ToggleGroup)
class Chip final : public FlexItem {
  Q_OBJECT
public:
  explicit Chip(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  void setIcon(IconId icon);
  void setCheckable(bool checkable);
  void setChecked(bool checked);
  [[nodiscard]] bool isChecked() const noexcept { return m_checked; }
  void setClosable(bool closable);

  void setOnClicked(std::function<void()> cb);
  void setOnToggled(std::function<void(bool)> cb);
  void setOnClosed(std::function<void()> cb);

private:
  void syncTheme();

  Icon* m_icon = nullptr;
  Label* m_lbl = nullptr;
  Button* m_closeBtn = nullptr;
  bool m_checkable = false;
  bool m_checked = false;
  bool m_closable = false;
  std::function<void()> m_onClick;
  std::function<void(bool)> m_onToggled;
  std::function<void()> m_onClosed;
};

// Crisp keyboard shortcut keycap pills (e.g. "Ctrl+Shift+K").
class ShortcutLabel final : public FlexItem {
  Q_OBJECT
public:
  explicit ShortcutLabel(QQuickItem* parent = nullptr);

  void setShortcut(const QString& sequence);
  void setKeys(const QStringList& keys);

private:
  void rebuild();

  QStringList m_keys;
};

// Dedicated search field with match counter badge ("3 / 12") and prev/next navigation.
class SearchField final : public FlexItem {
  Q_OBJECT
public:
  explicit SearchField(QQuickItem* parent = nullptr);

  void setPlaceholder(const QString& text);
  void setText(const QString& text);
  [[nodiscard]] QString text() const;
  void setMatchCount(int current, int total);
  void setShowZeroMatches(bool show);
  void setShowNavigation(bool show);
  void focusInput();
  void clearFocus();
  void clear();
  void selectAll();
  void setCursorPosition(int pos);

  void setOnTextChanged(std::function<void(const QString&)> cb);
  void setOnAccepted(std::function<void()> cb);
  void setOnKeyPressed(std::function<bool(int key, Qt::KeyboardModifiers mods)> cb);
  void setOnNext(std::function<void()> cb);
  void setOnPrev(std::function<void()> cb);

private:
  TextField* m_field = nullptr;
  Label* m_countLbl = nullptr;
  Button* m_prevBtn = nullptr;
  Button* m_nextBtn = nullptr;
  bool m_showZeroMatches = false;
  std::function<void()> m_onNext;
  std::function<void()> m_onPrev;
};

class SplitButton final : public FlexItem {
  Q_OBJECT
public:
  explicit SplitButton(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  void setIcon(IconId icon);
  void setVariant(ButtonVariant variant);
  void setControlHeight(qreal h);
  void setMenuItems(std::vector<MenuItem> items);
  void setOnClick(std::function<void()> cb);

private:
  void syncTheme();

  Button* m_primaryBtn = nullptr;
  Divider* m_sep = nullptr;
  Button* m_dropBtn = nullptr;
  ButtonVariant m_variant = ButtonVariant::Subtle;
  std::vector<MenuItem> m_menuItems;
};

// Joined borderless horizontal container with concentric outer radii and automatic vertical dividers.
class ButtonGroup final : public FlexItem {
  Q_OBJECT
public:
  explicit ButtonGroup(QQuickItem* parent = nullptr);

  void setControlHeight(qreal h);
  void addSegment(QQuickItem* item, qreal flexGrow = 0.0);
  void clearSegments();

private:
  void syncSegmentRadii();

  int m_count = 0;
  std::vector<QPointer<QQuickItem>> m_segments;
};

class ToggleGroup final : public FlexItem {
  Q_OBJECT
public:
  struct Option {
    QString id;
    QString label;
    IconId icon = IconId::None;
  };

  explicit ToggleGroup(QQuickItem* parent = nullptr);

  void setOptions(const std::vector<Option>& options);
  void setMultiSelect(bool multi);
  void setSelectedIndex(int index, bool selected = true);
  [[nodiscard]] int selectedIndex() const noexcept;
  [[nodiscard]] std::vector<int> selectedIndices() const;
  void setOnChanged(std::function<void(const std::vector<int>&)> cb);

private:
  void syncButtons();

  std::vector<Option> m_options;
  std::vector<Button*> m_buttons;
  std::vector<bool> m_selected;
  bool m_multi = false;
  std::function<void(const std::vector<int>&)> m_onChanged;
};

// Navigation (Sidebar, BreadcrumbBar, ViewStack, ViewSwitcher, TabBar, NavigationView, OverlaySplitView, Carousel)
enum class SidebarSelectionStyle {
  Accent,  // Master-detail navigators (Settings, Activity Monitor): Accent pill when window is active
  Neutral, // Workspace / file / media apps (Files, FileChooser, Photos): subtle neutral translucent pill
};

class Sidebar final : public FlexItem {
  Q_OBJECT
public:
  struct ItemSpec {
    QString id;
    QString label;
    IconId icon = IconId::None;
    QString badge;
    QQuickItem* trailing = nullptr;
    std::function<void()> onClick;
    std::function<void()> onMiddleClick;
    std::function<void(QPointF windowPos)> onContextMenu;
    std::function<void(const QList<QUrl>& urls, Qt::DropAction action)> onDrop;
    std::function<bool(const QList<QUrl>& urls)> canAcceptDrop;

    ItemSpec() = default;
    ItemSpec(QString id_, QString label_, IconId icon_ = IconId::None, QString badge_ = {})
        : id(std::move(id_)), label(std::move(label_)), icon(icon_), badge(std::move(badge_)) {}
  };

  explicit Sidebar(QQuickItem* parent = nullptr);

  void setHeader(QQuickItem* header);
  FlexItem* setTitleHeader(Window* win, const QString& title, QQuickItem* trailing = nullptr);
  void setFrosted(bool frosted);
  [[nodiscard]] bool isFrosted() const noexcept { return m_frosted; }
  void setSelectionStyle(SidebarSelectionStyle style);
  [[nodiscard]] SidebarSelectionStyle selectionStyle() const noexcept { return m_selectionStyle; }
  void addSection(const QString& title);
  void addItem(const ItemSpec& spec);
  void setSelectedId(const QString& id, bool notify = true);
  void setItemBadge(const QString& id, const QString& badge);
  [[nodiscard]] QString selectedId() const noexcept { return m_selectedId; }
  void setOnSelected(std::function<void(const QString& id)> cb);
  void syncContentGeometry();
  void clear();

private:
  struct RowRefs {
    QString id;
    FlexItem* row = nullptr;
    Icon* icon = nullptr;
    Label* label = nullptr;
    Label* badge = nullptr;
    QPointer<Button> trailingBtn;
  };

  void syncBackground();
  void syncSelection();
  void syncActiveChrome();

  FlexItem* m_headerSlot = nullptr;
  ScrollView* m_scroll = nullptr;
  std::vector<RowRefs> m_rows;
  QString m_selectedId;
  bool m_frosted = false;
  SidebarSelectionStyle m_selectionStyle = SidebarSelectionStyle::Accent;
  std::function<void(const QString&)> m_onSelected;
};

class BreadcrumbBar final : public FlexItem {
  Q_OBJECT
public:
  struct Crumb {
    QString id;
    QString label;
    IconId icon = IconId::None;
    std::function<void()> onMiddleClick;
    std::function<void(QPointF windowPos)> onContextMenu;
    std::function<void(const QList<QUrl>& urls, Qt::DropAction action)> onDrop;
    std::function<bool(const QList<QUrl>& urls)> canAcceptDrop;

    Crumb() = default;
    Crumb(QString id_, QString label_, IconId icon_ = IconId::None)
        : id(std::move(id_)), label(std::move(label_)), icon(icon_) {}
  };

  explicit BreadcrumbBar(QQuickItem* parent = nullptr);

  void setCrumbs(const std::vector<Crumb>& crumbs);
  void setOnCrumbClicked(std::function<void(int index, const QString& id)> cb);

private:
  void rebuild();

  std::vector<Crumb> m_crumbs;
  std::function<void(int, const QString&)> m_onClicked;
};

class ViewStack final : public QQuickItem {
  Q_OBJECT
public:
  struct PageInfo {
    QString id;
    QString title;
    IconId icon = IconId::None;
    QPointer<QQuickItem> item;
    int badgeCount = 0;
    bool needsAttention = false;
  };

  explicit ViewStack(QQuickItem* parent = nullptr);

  void addPage(const QString& id, const QString& title, IconId icon, QQuickItem* page);
  void setVisibleChildName(const QString& id);
  void setVisibleChildIndex(int index);
  [[nodiscard]] QString visibleChildName() const;
  [[nodiscard]] int visibleChildIndex() const noexcept { return m_currentIndex; }
  [[nodiscard]] int pageCount() const noexcept { return static_cast<int>(m_pages.size()); }
  [[nodiscard]] const std::vector<PageInfo>& pages() const noexcept { return m_pages; }

  void setBadgeCount(const QString& id, int count);
  void setNeedsAttention(const QString& id, bool needsAttention);
  void setOnChanged(std::function<void(const QString& id, int index)> cb);

signals:
  void pagesChanged();
  void currentChanged(int index);

protected:
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  void layoutPages();

  std::vector<PageInfo> m_pages;
  int m_currentIndex = -1;
  std::function<void(const QString&, int)> m_onChanged;
};

enum class ViewSwitcherStyle { Wide, Narrow };

class ViewSwitcher final : public FlexItem {
  Q_OBJECT
public:
  explicit ViewSwitcher(QQuickItem* parent = nullptr);

  void setStack(ViewStack* stack);
  void setStyle(ViewSwitcherStyle style);

private:
  void rebuildButtons();
  void syncActiveState();

  QPointer<ViewStack> m_stack;
  ViewSwitcherStyle m_style = ViewSwitcherStyle::Wide;
  std::vector<FlexItem*> m_buttons;
  std::vector<Icon*> m_icons;
  std::vector<Label*> m_labels;
};

class TabBar final : public FlexItem {
  Q_OBJECT
public:
  struct TabSpec {
    QString id;
    QString title;
    IconId icon = IconId::None;
    bool closable = true;
    bool modified = false;
    std::function<void(QPointF windowPos)> onContextMenu;
    std::function<void(const QList<QUrl>& urls, Qt::DropAction action)> onDrop;
    std::function<bool(const QList<QUrl>& urls)> canAcceptDrop;

    TabSpec() = default;
    TabSpec(QString id_, QString title_, IconId icon_ = IconId::None, bool closable_ = true, bool modified_ = false)
        : id(std::move(id_)), title(std::move(title_)), icon(icon_), closable(closable_), modified(modified_) {}
  };

  explicit TabBar(QQuickItem* parent = nullptr);

  int addTab(const TabSpec& spec, bool activate = true);
  void removeTab(int index);
  void setTabs(std::vector<TabSpec> tabs, int activeIndex, bool animate = true);
  void setActiveIndex(int index);
  void setTabTitle(int index, const QString& title);
  void setTabModified(int index, bool modified);
  void setShowAddButton(bool show);
  void setAutoHide(bool autoHide);
  void setExternalModel(bool external);
  [[nodiscard]] int activeIndex() const noexcept { return m_activeIndex; }
  [[nodiscard]] int tabCount() const noexcept { return static_cast<int>(m_tabs.size()); }
  [[nodiscard]] bool isAutoHide() const noexcept { return m_autoHide; }
  [[nodiscard]] bool isStripShown() const noexcept { return !m_autoHide || m_tabs.size() > 1; }

  void setOnTabSelected(std::function<void(int index, const QString& id)> cb);
  void setOnTabClosed(std::function<void(int index, const QString& id)> cb);
  void setOnAddRequested(std::function<void()> cb);

private:
  void rebuildTabs(bool animate);
  void positionActivePill(bool animate);
  void syncTrackTheme();

  FlexItem* m_track = nullptr;
  FlexItem* m_activePill = nullptr;
  FlexItem* m_addBtn = nullptr;
  std::vector<FlexItem*> m_tabPills;
  std::vector<TabSpec> m_tabs;
  int m_activeIndex = -1;
  int m_lastTabCount = 0;
  bool m_showAdd = true;
  bool m_autoHide = false;
  bool m_externalModel = false;
  bool m_pillInitialized = false;
  std::function<void(int, const QString&)> m_onSelected;
  std::function<void(int, const QString&)> m_onClosed;
  std::function<void()> m_onAdd;
};

class NavigationView final : public FlexItem {
  Q_OBJECT
public:
  explicit NavigationView(QQuickItem* parent = nullptr);

  void push(const QString& id, const QString& title, QQuickItem* page);
  bool pop();
  void popToRoot();
  void setShowHeader(bool show);
  [[nodiscard]] int depth() const noexcept { return static_cast<int>(m_stack.size()); }
  [[nodiscard]] QString currentTitle() const;
  [[nodiscard]] QString currentId() const;
  void setOnDepthChanged(std::function<void(int depth)> cb);

private:
  struct Entry {
    QString id;
    QString title;
    QPointer<QQuickItem> page;
  };

  void syncVisible();

  FlexItem* m_navBar = nullptr;
  Button* m_backBtn = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_trailLbl = nullptr;
  Divider* m_navDiv = nullptr;
  QQuickItem* m_host = nullptr;
  std::vector<Entry> m_stack;
  bool m_showHeader = true;
  std::function<void(int)> m_onDepthChanged;
};

class OverlaySplitView final : public QQuickItem {
  Q_OBJECT
public:
  explicit OverlaySplitView(QQuickItem* parent = nullptr);

  void setSidebar(QQuickItem* sidebar, qreal width = 248.0);
  void setContent(QQuickItem* content);
  void setCollapseBreakpoint(qreal minWidthPx);
  void setShowSidebar(bool show);
  void toggleSidebar();
  void setSidebarOnRight(bool right);
  void setFrostedSidebar(bool frosted);
  [[nodiscard]] bool frostedSidebar() const noexcept { return m_frostedSidebar; }

  [[nodiscard]] bool isCollapsed() const noexcept { return m_collapsed; }
  [[nodiscard]] bool isSidebarShown() const noexcept { return m_showSidebar; }
  void setOnCollapsedChanged(std::function<void(bool collapsed)> cb);

protected:
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  void syncSidebarMaterial();
  void layoutParts();

  QPointer<QQuickItem> m_sidebar;
  QPointer<QQuickItem> m_content;
  FlexItem* m_scrim = nullptr;
  Divider* m_divider = nullptr;
  qreal m_sidebarWidth = 248.0;
  qreal m_breakpoint = 720.0;
  qreal m_sidebarProgress = 1.0;
  bool m_collapsed = false;
  bool m_showSidebar = true;
  bool m_sidebarRight = false;
  bool m_frostedSidebar = false;
  std::function<void(bool)> m_onCollapsedChanged;
};

class Carousel final : public FlexItem {
  Q_OBJECT
public:
  explicit Carousel(QQuickItem* parent = nullptr);

  void addPage(QQuickItem* page);
  void setCurrentIndex(int index);
  void next();
  void previous();
  void setShowControls(bool show);
  [[nodiscard]] int currentIndex() const noexcept { return m_current; }
  [[nodiscard]] int pageCount() const noexcept { return static_cast<int>(m_pages.size()); }
  void setOnChanged(std::function<void(int index)> cb);

private:
  void syncPages();

  QQuickItem* m_stage = nullptr;
  FlexItem* m_footer = nullptr;
  Button* m_prevBtn = nullptr;
  FlexItem* m_dotsRow = nullptr;
  Button* m_nextBtn = nullptr;
  std::vector<QPointer<QQuickItem>> m_pages;
  int m_current = 0;
  bool m_showControls = true;
  std::function<void(int)> m_onChanged;
};

// Status, Messaging & Feedback (Banner, InlineMessage, Avatar, StatusPage, ProgressBar, Spinner)
enum class MessageTone { Info, Accent, Positive, Warning, Danger };

class Banner final : public FlexItem {
  Q_OBJECT
public:
  explicit Banner(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setIcon(IconId icon);
  void setTone(MessageTone tone);
  void setButtonLabel(const QString& label);
  void setDismissible(bool dismissible);
  void setRevealed(bool revealed);
  [[nodiscard]] bool isRevealed() const noexcept { return m_revealed; }

  void setOnButtonClicked(std::function<void()> cb);
  void setOnDismissed(std::function<void()> cb);

private:
  void syncTheme();

  MessageTone m_tone = MessageTone::Accent;
  bool m_revealed = true;
  bool m_dismissible = false;
  Icon* m_icon = nullptr;
  Label* m_titleLbl = nullptr;
  Button* m_actionBtn = nullptr;
  Button* m_dismissBtn = nullptr;
  std::function<void()> m_onAction;
  std::function<void()> m_onDismiss;
};

// Rich inline contextual message box (title + wrapped text + multiple action buttons + dismiss).
class InlineMessage final : public FlexItem {
  Q_OBJECT
public:
  explicit InlineMessage(QQuickItem* parent = nullptr);

  void setTitle(const QString& title);
  void setText(const QString& text);
  void setTone(MessageTone tone);
  void setIcon(IconId icon);
  void setDismissible(bool dismissible);
  void setRevealed(bool revealed);
  void addAction(const QString& label, std::function<void()> onClick);
  void clearActions();

private:
  void syncTheme();

  MessageTone m_tone = MessageTone::Info;
  bool m_customIcon = false;
  Icon* m_icon = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_textLbl = nullptr;
  FlexItem* m_actionsRow = nullptr;
  Button* m_dismissBtn = nullptr;
};

class Avatar final : public QQuickPaintedItem {
  Q_OBJECT
public:
  explicit Avatar(QQuickItem* parent = nullptr);

  void setText(const QString& name);
  void setImage(const QImage& image);
  void setSize(qreal diameter);
  void setShowInitials(bool show);
  void setCustomColor(const QColor& color);

  void paint(QPainter* painter) override;

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  [[nodiscard]] QString computeInitials() const;
  [[nodiscard]] QColor resolvedFillColor() const;

  QString m_text;
  QImage m_image;
  qreal m_size = 40.0;
  bool m_showInitials = true;
  QColor m_customColor;
};

class StatusPage final : public FlexItem {
  Q_OBJECT
public:
  explicit StatusPage(QQuickItem* parent = nullptr);

  void setIcon(IconId icon, ColorRole colorRole = ColorRole::TextMuted);
  void setTitle(const QString& title);
  void setDescription(const QString& description);
  void setCompact(bool compact);
  void setPrimaryAction(const QString& label, std::function<void()> onClick);
  void setSecondaryAction(const QString& label, std::function<void()> onClick);
  void setExtraChild(QQuickItem* child);

private:
  void syncLayout();

  bool m_compact = false;
  FlexItem* m_iconCircle = nullptr;
  Icon* m_icon = nullptr;
  Label* m_titleLbl = nullptr;
  Label* m_descLbl = nullptr;
  FlexItem* m_actionsRow = nullptr;
  Button* m_primaryBtn = nullptr;
  Button* m_secondaryBtn = nullptr;
  QPointer<QQuickItem> m_extraChild;
};

class ProgressBar final : public QQuickPaintedItem {
  Q_OBJECT
public:
  explicit ProgressBar(QQuickItem* parent = nullptr);

  void setFraction(double ratio01);
  [[nodiscard]] double fraction() const noexcept { return m_fraction; }
  void setIndeterminate(bool indeterminate);
  [[nodiscard]] bool isIndeterminate() const noexcept { return m_indeterminate; }
  void setColorRole(ColorRole role);
  void setBarHeight(qreal h);
  void setShowText(bool show);
  void setText(const QString& text);

  void paint(QPainter* painter) override;

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  void syncTimer();

  double m_fraction = 0.0;
  double m_displayFraction = 0.0;
  double m_phase = 0.0;
  bool m_indeterminate = false;
  bool m_showText = false;
  qreal m_barHeight = 6.0;
  ColorRole m_colorRole = ColorRole::Accent;
  QString m_text;
  QTimer* m_timer = nullptr;
};

class Spinner final : public QQuickPaintedItem {
  Q_OBJECT
public:
  explicit Spinner(QQuickItem* parent = nullptr);

  void setSize(qreal diameter);
  void setStrokeWidth(qreal px);
  void setColorRole(ColorRole role);
  void setSpinning(bool spinning);
  [[nodiscard]] bool isSpinning() const noexcept { return m_spinning; }

  void paint(QPainter* painter) override;

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  void syncTimer();

  qreal m_size = 20.0;
  qreal m_stroke = 2.2;
  qreal m_angle = 0.0;
  ColorRole m_colorRole = ColorRole::TextMuted;
  bool m_spinning = true;
  QTimer* m_timer = nullptr;
};

// Dialogs & Sheets (AlertDialog, AboutDialog, BottomSheet)
struct AlertResponse {
  QString id;
  QString label;
  RowTone tone = RowTone::Default;
  bool isDefault = false;
};

struct AlertDialogSpec {
  IconId icon = IconId::None;
  QString heading;
  QString body;
  QQuickItem* extraChild = nullptr;
  std::vector<AlertResponse> responses;
  qreal width = 400.0;
  std::function<void(const QString& responseId)> onResponse;
};

void showAlertDialog(Window* win, const AlertDialogSpec& spec);

struct AboutDialogSpec {
  IconId icon = IconId::Sparkles;
  QString applicationName;
  QString version;
  QString developerName;
  QString summary;
  QString website;
  QString license;
  QStringList credits;
  qreal width = 410.0;
};

void showAboutDialog(Window* win, const AboutDialogSpec& spec);

struct BottomSheetSpec {
  QString title;
  QQuickItem* content = nullptr; // Ownership transferred to sheet.
  qreal maxWidth = 540.0;
  qreal maxHeight = 460.0;
  std::function<void()> onDismiss;
};

void showBottomSheet(Window* win, const BottomSheetSpec& spec);

} // namespace lerp::kit
