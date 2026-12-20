// lerpkit-showcase: Gallery of the LerpKit Desktop Widget Library.
// Pure C++23 on liblerpkit using Lerp design tokens.
#include "lerp/kit/AppEntry.hpp"
#include "lerp/kit/LerpKit.hpp"

#include <QImage>
#include <QKeySequence>
#include <QLinearGradient>
#include <QObject>
#include <QPainter>
#include <QRadialGradient>
#include <QTimer>

#include <cstring>

using namespace lerp::kit;

namespace {

QImage makeSubtleAvatarImage() {
  QImage img(160, 160, QImage::Format_ARGB32_Premultiplied);
  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);
  QLinearGradient g(0, 0, 160, 160);
  g.setColorAt(0.0, QColor("#3A4759"));
  g.setColorAt(1.0, QColor("#252D38"));
  p.fillRect(img.rect(), g);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(255, 255, 255, 28));
  p.drawEllipse(QPointF(80, 62), 26, 26);
  p.drawEllipse(QPointF(80, 142), 54, 48);
  return img;
}

QImage makeLiquidBackdropImage() {
  // Layered mesh gradient with geometric stripes so curved
  // Snell's-law refraction & RGB chromatic dispersion are unmistakably visible!
  QImage img(640, 320, QImage::Format_ARGB32_Premultiplied);
  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);

  QLinearGradient base(0, 0, 640, 320);
  base.setColorAt(0.0, QColor("#0B5FA5"));
  base.setColorAt(0.45, QColor("#18A4B8"));
  base.setColorAt(0.75, QColor("#2468E0"));
  base.setColorAt(1.0, QColor("#132D6B"));
  p.fillRect(img.rect(), base);

  auto paintOrb = [&](QPointF center, qreal rad, QColor c0, QColor c1) {
    QRadialGradient rg(center, rad);
    rg.setColorAt(0.0, c0);
    rg.setColorAt(1.0, c1);
    p.setPen(Qt::NoPen);
    p.setBrush(rg);
    p.drawEllipse(center, rad, rad);
  };
  paintOrb(QPointF(110, 75), 170, QColor(96, 232, 224, 210), QColor(96, 232, 224, 0));
  paintOrb(QPointF(510, 90), 190, QColor(255, 134, 92, 185), QColor(255, 134, 92, 0));
  paintOrb(QPointF(330, 260), 210, QColor(145, 92, 255, 175), QColor(145, 92, 255, 0));

  // Diagonal luminous ribbons & crisp reference lines so edge refraction bends them cleanly.
  p.setPen(QPen(QColor(255, 255, 255, 120), 6.0));
  p.drawLine(QPointF(-20, 240), QPointF(660, 40));
  p.setPen(QPen(QColor(255, 230, 150, 110), 4.0));
  p.drawLine(QPointF(-20, 130), QPointF(660, 270));
  p.setPen(QPen(QColor(255, 255, 255, 65), 2.0));
  for (int x = 40; x < 640; x += 64) {
    p.drawLine(QPointF(x, 0), QPointF(x, 320));
  }
  return img;
}

class ShowcaseApp final : public QObject {
public:
  ShowcaseApp(int argc, char* argv[], bool pluginMode)
      : m_pluginMode(pluginMode) {
    QString initialTab = QStringLiteral("prefs");
    QString openDialog;
    for (int i = 1; i < argc; ++i) {
      if (!argv[i]) continue;
      if (std::strncmp(argv[i], "--tab=", 6) == 0) {
        initialTab = QString::fromUtf8(argv[i] + 6);
      } else if (std::strncmp(argv[i], "--open-dialog=", 14) == 0) {
        openDialog = QString::fromUtf8(argv[i] + 14);
      } else if (std::strcmp(argv[i], "--light") == 0) {
        Theme::instance().setDark(false);
      }
    }

    WindowConfig cfg;
    cfg.title = QStringLiteral("Widgets");
    cfg.appId = QStringLiteral("org.lerp.LerpKitShowcase");
    cfg.width = 960;
    cfg.height = 760;
    cfg.minWidth = 540;
    cfg.minHeight = 460;
    cfg.showHeader = false;
    m_win = new Window(cfg);
    if (m_pluginMode) setParent(m_win);

    buildUi();

    if (!initialTab.isEmpty()) {
      m_stack->setVisibleChildName(initialTab);
      m_sidebar->setSelectedId(initialTab);
    }

    m_win->addShortcut(QKeySequence(QStringLiteral("Ctrl+D")), []() { Theme::instance().toggle(); });
    m_win->addShortcut(QKeySequence(QStringLiteral("Ctrl+B")), [this]() { m_split->toggleSidebar(); });
    m_win->relayoutIfDirty(true);

    if (!openDialog.isEmpty()) {
      QTimer::singleShot(180, this, [this, openDialog]() {
        if (openDialog == QLatin1String("alert")) openAlertDemo();
        else if (openDialog == QLatin1String("about")) openAboutDemo();
        else if (openDialog == QLatin1String("sheet")) openSheetDemo();
      });
    }
  }

  ~ShowcaseApp() override {
    if (!m_pluginMode) {
      delete m_win;
      m_win = nullptr;
    }
  }

  [[nodiscard]] Window* window() const noexcept { return m_win; }

private:
  void openAlertDemo() {
    showAlertDialog(m_win, {
        .icon = IconId::None,
        .heading = QStringLiteral("Save Changes?"),
        .body = QStringLiteral("Open documents contain unsaved changes. Changes which are not saved will be permanently lost."),
        .responses = {
            {QStringLiteral("discard"), QStringLiteral("Discard"), RowTone::Destructive, false},
            {QStringLiteral("cancel"), QStringLiteral("Cancel"), RowTone::Default, false},
            {QStringLiteral("save"), QStringLiteral("Save"), RowTone::Suggested, true},
        },
        .onResponse = [this](const QString& id) {
          m_win->showToast(QStringLiteral("Selected: %1").arg(id));
        },
    });
  }

  void openAboutDemo() {
    showAboutDialog(m_win, {
        .icon = IconId::Grid,
        .applicationName = QStringLiteral("LerpKit"),
        .version = QStringLiteral("1.0"),
        .developerName = QStringLiteral("Lerp Project"),
        .summary = QStringLiteral("Native desktop UI toolkit for Lerp OS."),
        .website = QStringLiteral("https://lerpos.dev"),
        .license = QStringLiteral("MIT"),
        .credits = {QStringLiteral("Lerp Core")},
    });
  }

  void openSheetDemo() {
    auto* body = new PreferencesGroup();
    auto* r1 = new SwitchRow();
    r1->setIcon(IconId::Monitor);
    r1->setTitle(QStringLiteral("Fractional Scaling"));
    r1->setChecked(true);
    body->addRow(r1);

    auto* r2 = new SwitchRow();
    r2->setIcon(IconId::Type);
    r2->setTitle(QStringLiteral("Hinting"));
    r2->setChecked(true);
    body->addRow(r2);

    auto* r3 = new ButtonRow();
    r3->setTitle(QStringLiteral("Done"));
    r3->setTone(RowTone::Suggested);
    r3->setOnActivated([this]() { m_win->hideOverlay(); });
    body->addRow(r3);

    BottomSheetSpec sheetSpec;
    sheetSpec.title = QStringLiteral("Display");
    sheetSpec.content = body;
    showBottomSheet(m_win, sheetSpec);
  }

  QQuickItem* buildPreferencesTab() {
    auto* page = new PreferencesPage();
    page->setMaximumWidth(620.0);

    auto* banner = new Banner();
    banner->setIcon(IconId::Info);
    banner->setTone(MessageTone::Info);
    banner->setTitle(QStringLiteral("Updates are available"));
    banner->setButtonLabel(QStringLiteral("Review"));
    banner->setDismissible(true);
    banner->setOnButtonClicked([this]() { openSheetDemo(); });
    page->addWidget(banner);

    auto* g1 = new PreferencesGroup();
    g1->setTitle(QStringLiteral("Appearance"));

    auto* resetBtn = new Button();
    resetBtn->setText(QStringLiteral("Reset"));
    resetBtn->setFontSize(Tokens::Type::Caption);
    resetBtn->setVariant(ButtonVariant::Ghost);
    resetBtn->setControlHeight(24.0);
    resetBtn->setOnClick([this]() { m_win->showToast(QStringLiteral("Reset to defaults")); });
    g1->setHeaderSuffix(resetBtn);

    auto* colorRow = new ColorRow();
    colorRow->setIcon(IconId::Palette);
    colorRow->setTitle(QStringLiteral("Accent Color"));
    colorRow->setColors({
        QColor("#3584E4"), QColor("#2190A4"), QColor("#3A944A"),
        QColor("#C88800"), QColor("#ED5B00"), QColor("#E62D42"),
        QColor("#D56199"), QColor("#9141AC"),
    });
    colorRow->setOnSelected([](int, const QColor& c) { Theme::instance().setAccent(c); });
    g1->addRow(colorRow);

    auto* swRow = new SwitchRow();
    swRow->setIcon(IconId::Moon);
    swRow->setTitle(QStringLiteral("Dark Style"));
    swRow->setChecked(Theme::instance().isDark());
    swRow->setOnToggled([](bool dark) { Theme::instance().setDark(dark); });
    g1->addRow(swRow);

    auto* comboRow = new ComboRow();
    comboRow->setIcon(IconId::Monitor);
    comboRow->setTitle(QStringLiteral("Scale"));
    comboRow->setOptions({QStringLiteral("150%"), QStringLiteral("100%"), QStringLiteral("200%")});
    g1->addRow(comboRow);

    auto* spinRow = new SpinRow();
    spinRow->setIcon(IconId::Sliders);
    spinRow->setTitle(QStringLiteral("Corner Radius"));
    spinRow->setRange(0.0, 24.0);
    spinRow->setStep(2.0);
    spinRow->setUnitSuffix(QStringLiteral(" px"));
    spinRow->setValue(12.0);
    g1->addRow(spinRow);

    auto* sliderRow = new SliderRow();
    sliderRow->setIcon(IconId::Volume);
    sliderRow->setTitle(QStringLiteral("Volume"));
    sliderRow->setRange(0.0, 100.0);
    sliderRow->setStep(1.0);
    sliderRow->setUnitSuffix(QStringLiteral("%"));
    sliderRow->setValue(70.0);
    g1->addRow(sliderRow);

    auto* checkRow = new CheckRow();
    checkRow->setIcon(IconId::Eye);
    checkRow->setTitle(QStringLiteral("Show Hidden Files"));
    checkRow->setChecked(true);
    g1->addRow(checkRow);

    auto* expRow = new ExpanderRow();
    expRow->setIcon(IconId::Shield);
    expRow->setTitle(QStringLiteral("Sandbox"));
    expRow->setSubtitle(QStringLiteral("Filesystem isolation"));
    expRow->setShowEnableSwitch(true);
    expRow->setEnableSwitchChecked(true);
    expRow->setExpanded(true);

    auto* sub1 = new ActionRow();
    sub1->setTitle(QStringLiteral("Permissions"));
    sub1->setShowChevron(true);
    expRow->addRow(sub1);

    auto* sub2 = new SwitchRow();
    sub2->setTitle(QStringLiteral("Network Access"));
    sub2->setChecked(false);
    expRow->addRow(sub2);
    g1->addRow(expRow);

    page->addGroup(g1);

    auto* g2 = new PreferencesGroup();
    g2->setTitle(QStringLiteral("Account"));

    auto* nameEntry = new EntryRow();
    nameEntry->setTitle(QStringLiteral("Username"));
    nameEntry->setText(QStringLiteral("dpejoh"));
    nameEntry->setShowApplyButton(true);
    nameEntry->setOnApply([this](const QString& v) { m_win->showToast(QStringLiteral("Saved %1").arg(v)); });
    g2->addRow(nameEntry);

    auto* passEntry = new EntryRow();
    passEntry->setTitle(QStringLiteral("Password"));
    passEntry->setText(QStringLiteral("secret"));
    passEntry->setPasswordMode(true);
    g2->addRow(passEntry);

    auto* dangerBtn = new ButtonRow();
    dangerBtn->setTitle(QStringLiteral("Clear Cache"));
    dangerBtn->setTone(RowTone::Destructive);
    dangerBtn->setOnActivated([this]() { openAlertDemo(); });
    g2->addRow(dangerBtn);

    page->addGroup(g2);

    return page;
  }

  QQuickItem* buildNavigationTab() {
    auto* page = new PreferencesPage();
    page->setMaximumWidth(660.0);

    auto* chromeCard = new Card();
    chromeCard->setTitle(QStringLiteral("Tabs & Path"));

    auto* chromeBody = new FlexItem(FlexDirection::Column);
    chromeBody->setSpacing(Tokens::Space::Md);

    auto* tabBar = new TabBar();
    tabBar->setRadius(Tokens::Radius::Md);
    tabBar->addTab({QStringLiteral("t1"), QStringLiteral("Widgets.hpp"), IconId::FileText, true, false});
    tabBar->addTab({QStringLiteral("t2"), QStringLiteral("LerpKit.cpp"), IconId::FileText, true, true});
    tabBar->addTab({QStringLiteral("t3"), QStringLiteral("CMakeLists.txt"), IconId::Settings, true, false}, false);
    tabBar->setOnAddRequested([tabBar]() {
      const int n = tabBar->tabCount() + 1;
      tabBar->addTab({QStringLiteral("t%1").arg(n), QStringLiteral("Tab %1").arg(n), IconId::FileText, true, false});
    });
    chromeBody->addChild(tabBar, 0.0);

    auto* crumbs = new BreadcrumbBar();
    crumbs->setCrumbs({
        {QStringLiteral("home"), QStringLiteral("Home"), IconId::Home},
        {QStringLiteral("git"), QStringLiteral("git"), IconId::Folder},
        {QStringLiteral("lerp"), QStringLiteral("lerp"), IconId::Folder},
        {QStringLiteral("lerpkit"), QStringLiteral("lerpkit"), IconId::Folder},
    });
    chromeBody->addChild(crumbs, 0.0);
    chromeCard->setBody(chromeBody);
    page->addWidget(chromeCard);

    auto* navWrap = new FlexItem(FlexDirection::Column);
    navWrap->setBackground(ColorRole::Surface, Tokens::Radius::Xl);
    navWrap->setClip(true);
    navWrap->setFixedHeight(176.0);

    auto* nav = new NavigationView();
    auto* rootPage = new FlexItem(FlexDirection::Column);
    rootPage->setPadding(Tokens::Space::Lg, Tokens::Space::Lg);
    rootPage->setSpacing(Tokens::Space::Md);
    auto* rootLbl = new Label();
    rootLbl->setText(QStringLiteral("Push pages onto a stack with automatic back navigation."));
    rootLbl->setFontSize(Tokens::Type::BodySm);
    rootLbl->setColorRole(ColorRole::TextMuted);
    rootPage->addChild(rootLbl, 0.0);

    auto* pushBtn = new Button();
    pushBtn->setText(QStringLiteral("Open Subpage"));
    pushBtn->setVariant(ButtonVariant::Subtle);
    pushBtn->setControlHeight(Tokens::ControlSize::Md);
    pushBtn->setRadius(Tokens::Radius::Md);
    pushBtn->setOnClick([nav]() {
      auto* detail = new FlexItem(FlexDirection::Column);
      detail->setPadding(Tokens::Space::Lg, Tokens::Space::Lg);
      auto* d = new Label();
      d->setText(QStringLiteral("Detail page"));
      d->setFontSize(Tokens::Type::BodySm);
      d->setColorRole(ColorRole::TextMuted);
      detail->addChild(d, 0.0);
      nav->push(QStringLiteral("detail"), QStringLiteral("Details"), detail);
    });
    auto* pushRow = new FlexItem(FlexDirection::Row);
    pushRow->addChild(pushBtn, 0.0);
    rootPage->addChild(pushRow, 0.0);
    nav->push(QStringLiteral("root"), QStringLiteral("Navigation"), rootPage);
    navWrap->addChild(nav, 1.0);
    page->addWidget(navWrap);

    auto* carCard = new Card();
    carCard->setTitle(QStringLiteral("Carousel & Chips"));

    auto* carBody = new FlexItem(FlexDirection::Column);
    carBody->setSpacing(Tokens::Space::Md);

    auto* car = new Carousel();
    car->setFixedHeight(96.0);
    for (const auto& [title, sub] : {
             std::pair{"First Page", "Swipe or use arrows to navigate"},
             std::pair{"Second Page", "Smooth indicator dots below"},
             std::pair{"Third Page", "Keyboard and click accessible"},
         }) {
      auto* s = new FlexItem(FlexDirection::Column);
      s->setJustify(FlexJustify::Center);
      s->setPadding(Tokens::Space::Md, Tokens::Space::Lg);
      s->setSpacing(2.0);
      s->setBackground(ColorRole::SurfaceLow, Tokens::Radius::Lg);
      auto* t = new Label();
      t->setText(QString::fromUtf8(title));
      t->setFontSize(Tokens::Type::Body);
      t->setFontWeight(QFont::DemiBold);
      s->addChild(t, 0.0);
      auto* d = new Label();
      d->setText(QString::fromUtf8(sub));
      d->setFontSize(Tokens::Type::Label);
      d->setColorRole(ColorRole::TextMuted);
      s->addChild(d, 0.0);
      car->addPage(s);
    }
    carBody->addChild(car, 0.0);

    auto* wrap = new WrapBox();
    wrap->setSpacing(8.0, 8.0);
    for (const auto& [txt, checked, closable] : {
             std::tuple{"Photos", true, false},
             std::tuple{"Documents", false, false},
             std::tuple{"Downloads", false, true},
             std::tuple{"Music", false, false},
             std::tuple{"Videos", false, true},
             std::tuple{"Archives", false, false},
         }) {
      auto* chip = new Chip();
      chip->setText(QString::fromUtf8(txt));
      chip->setCheckable(true);
      chip->setChecked(checked);
      chip->setClosable(closable);
      chip->setOnClosed([chip]() { chip->setVisible(false); });
      wrap->addChild(chip);
    }
    carBody->addChild(wrap, 0.0);
    carCard->setBody(carBody);
    page->addWidget(carCard);

    return page;
  }

  QQuickItem* buildFeedbackTab() {
    auto* page = new PreferencesPage();
    page->setMaximumWidth(660.0);

    auto* msg = new InlineMessage();
    msg->setTone(MessageTone::Info);
    msg->setTitle(QStringLiteral("Backup Complete"));
    msg->setText(QStringLiteral("All local settings were saved."));
    msg->setDismissible(true);
    msg->addAction(QStringLiteral("Alert"), [this]() { openAlertDemo(); });
    msg->addAction(QStringLiteral("Sheet"), [this]() { openSheetDemo(); });
    msg->addAction(QStringLiteral("About"), [this]() { openAboutDemo(); });
    page->addWidget(msg);

    auto* ctrlCard = new Card();
    ctrlCard->setTitle(QStringLiteral("Actions & Search"));

    auto* ctrlBody = new FlexItem(FlexDirection::Column);
    ctrlBody->setSpacing(Tokens::Space::Md);

    auto* actionRow = new FlexItem(FlexDirection::Row);
    actionRow->setAlign(FlexAlign::Center);
    actionRow->setSpacing(Tokens::Space::Md);

    auto* splitPrimary = new SplitButton();
    splitPrimary->setIcon(IconId::Save);
    splitPrimary->setText(QStringLiteral("Save"));
    splitPrimary->setVariant(ButtonVariant::Primary);
    splitPrimary->setOnClick([this]() { m_win->showToast(QStringLiteral("Saved")); });
    splitPrimary->setMenuItems({
        {QStringLiteral("Save As…"), QStringLiteral("Ctrl+Shift+S"), IconId::Save, false, false, true, false, {}},
        {QStringLiteral("Export…"), {}, IconId::Download, false, false, true, false, {}},
    });
    actionRow->addChild(splitPrimary, 0.0);

    auto* tg = new ToggleGroup();
    tg->setMultiSelect(false);
    tg->setOptions({
        {QStringLiteral("grid"), QStringLiteral("Grid"), IconId::Grid},
        {QStringLiteral("list"), QStringLiteral("List"), IconId::ListView},
    });
    actionRow->addChild(tg, 0.0);

    actionRow->addChild(new Spacer(), 1.0);
    auto* sc = new ShortcutLabel();
    sc->setShortcut(QStringLiteral("Ctrl+K"));
    actionRow->addChild(sc, 0.0);
    ctrlBody->addChild(actionRow, 0.0);

    auto* sf = new SearchField();
    sf->setPlaceholder(QStringLiteral("Search…"));
    sf->setText(QStringLiteral("Window"));
    sf->setMatchCount(3, 14);
    sf->setShowNavigation(true);
    ctrlBody->addChild(sf, 0.0);
    ctrlCard->setBody(ctrlBody);
    page->addWidget(ctrlCard);

    auto* statusCard = new Card();
    statusCard->setTitle(QStringLiteral("Avatars & Progress"));

    auto* statusBody = new FlexItem(FlexDirection::Column);
    statusBody->setSpacing(Tokens::Space::Lg);

    auto* avRow = new FlexItem(FlexDirection::Row);
    avRow->setAlign(FlexAlign::Center);
    avRow->setSpacing(Tokens::Space::Md);

    auto* imgAv = new Avatar();
    imgAv->setSize(40.0);
    imgAv->setImage(makeSubtleAvatarImage());
    avRow->addChild(imgAv, 0.0);

    for (const char* name : {"Ada Lovelace", "Linus Torvalds", "Grace Hopper"}) {
      auto* av = new Avatar();
      av->setSize(40.0);
      av->setText(QString::fromUtf8(name));
      avRow->addChild(av, 0.0);
    }

    avRow->addChild(new Spacer(), 1.0);
    auto* sp = new Spinner();
    sp->setSize(22.0);
    avRow->addChild(sp, 0.0);
    statusBody->addChild(avRow, 0.0);

    auto* pb1 = new ProgressBar();
    pb1->setShowText(true);
    pb1->setText(QStringLiteral("Indexing · 72%"));
    pb1->setFraction(0.72);
    pb1->setBarHeight(6.0);
    statusBody->addChild(pb1, 0.0);

    auto* pb2 = new ProgressBar();
    pb2->setShowText(true);
    pb2->setText(QStringLiteral("Syncing…"));
    pb2->setIndeterminate(true);
    pb2->setColorRole(ColorRole::TextMuted);
    pb2->setBarHeight(6.0);
    statusBody->addChild(pb2, 0.0);

    statusCard->setBody(statusBody);
    page->addWidget(statusCard);

    return page;
  }

  QQuickItem* buildGlassTab() {
    auto* page = new PreferencesPage();
    page->setMaximumWidth(680.0);

    // 1. Control Center-style Live Backdrop Refraction (Clear + Regular Glass)
    auto* ccCard = new Card();
    ccCard->setTitle(QStringLiteral("Live Backdrop Refraction"));
    ccCard->setSubtitle(QStringLiteral("Snell's-law bezel bending, chromatic dispersion & Fresnel rim"));

    auto* stageHost = new QQuickItem();
    stageHost->setImplicitWidth(620.0);
    stageHost->setImplicitHeight(210.0);
    stageHost->setWidth(620.0);
    stageHost->setHeight(210.0);
    stageHost->setClip(true);

    auto* backdrop = new ImageView(stageHost);
    backdrop->setImage(makeLiquidBackdropImage());
    backdrop->setFit(ImageFit::Cover);
    backdrop->setRadius(Tokens::Radius::Card);
    backdrop->setSize(QSizeF(620.0, 210.0));

    auto* ccGrid = new FlexItem(FlexDirection::Column, stageHost);
    ccGrid->setPadding(Tokens::Space::Md);
    ccGrid->setSpacing(Tokens::Space::Sm);
    ccGrid->setSize(QSizeF(620.0, 210.0));
    ccGrid->setGlassGroup(true);

    // Row 1: Two wide Clear glass pills + circular Clear glass buttons (Control Center style)
    auto* row1 = new FlexItem(FlexDirection::Row);
    row1->setSpacing(Tokens::Space::Md);
    row1->setAlign(FlexAlign::Center);

    auto makeCcTile = [&](IconId ico, const QString& title, const QString& sub, bool activeCircle) {
      auto* tile = new FlexItem(FlexDirection::Row);
      tile->setPadding(Tokens::Space::Sm, Tokens::Space::Md);
      tile->setSpacing(Tokens::Space::Md);
      tile->setAlign(FlexAlign::Center);
      tile->setFixedHeight(64.0);
      tile->setRadius(Tokens::Radius::Pill);
      tile->setCornerCurve(CornerCurve::Circular);
      tile->setGlass(GlassStyle::Clear);
      tile->setGlassBackdrop(backdrop);

      auto* badge = new Button();
      badge->setIcon(ico);
      badge->setIconSize(18.0);
      badge->setCircular(true);
      badge->setFixedWidth(42.0);
      badge->setControlHeight(42.0);
      if (activeCircle) {
        badge->setVariant(ButtonVariant::Primary);
        badge->setGlass(GlassStyle::Tinted);
      } else {
        badge->setVariant(ButtonVariant::Ghost);
        badge->setGlass(GlassStyle::Clear);
        badge->setGlassBackdrop(backdrop);
      }
      tile->addChild(badge, 0.0);

      auto* txtCol = new FlexItem(FlexDirection::Column);
      txtCol->setSpacing(2.0);
      auto* tLbl = new Label();
      tLbl->setText(title);
      tLbl->setFontSize(Tokens::Type::Body);
      tLbl->setFontWeight(QFont::DemiBold);
      tLbl->setCustomColor(QColor("#FFFFFF"));
      auto* sLbl = new Label();
      sLbl->setText(sub);
      sLbl->setFontSize(Tokens::Type::Caption);
      sLbl->setCustomColor(QColor(255, 255, 255, 210));
      txtCol->addChild(tLbl, 0.0);
      txtCol->addChild(sLbl, 0.0);
      tile->addChild(txtCol, 1.0);
      return tile;
    };

    row1->addChild(makeCcTile(IconId::Wifi, QStringLiteral("Wi-Fi"), QStringLiteral("Home"), true), 1.0);
    row1->addChild(makeCcTile(IconId::Moon, QStringLiteral("Focus"), QStringLiteral("Do Not Disturb"), false), 1.0);

    for (IconId ico : {IconId::Bluetooth, IconId::Sliders, IconId::Monitor}) {
      auto* circ = new Button();
      circ->setIcon(ico);
      circ->setIconSize(20.0);
      circ->setCircular(true);
      circ->setFixedWidth(58.0);
      circ->setControlHeight(58.0);
      circ->setCustomColors(QColor(), QColor("#FFFFFF"));
      circ->setGlass(GlassStyle::Clear);
      circ->setGlassBackdrop(backdrop);
      row1->addChild(circ, 0.0);
    }
    ccGrid->addChild(row1, 0.0);

    // Row 2: Wide Display slider glass capsule + playback glass card
    auto* row2 = new FlexItem(FlexDirection::Row);
    row2->setSpacing(Tokens::Space::Md);
    row2->setAlign(FlexAlign::Stretch);

    auto* sliderTile = new FlexItem(FlexDirection::Column);
    sliderTile->setPadding(Tokens::Space::Md, Tokens::Space::Lg);
    sliderTile->setSpacing(Tokens::Space::Sm);
    sliderTile->setRadius(24.0);
    sliderTile->setCornerCurve(CornerCurve::Continuous);
    sliderTile->setGlass(GlassStyle::Clear);
    sliderTile->setGlassBackdrop(backdrop);
    auto* dispLbl = new Label();
    dispLbl->setText(QStringLiteral("Display"));
    dispLbl->setFontSize(Tokens::Type::BodySm);
    dispLbl->setFontWeight(QFont::DemiBold);
    dispLbl->setCustomColor(QColor("#FFFFFF"));
    sliderTile->addChild(dispLbl, 0.0);
    auto* dispSlider = new Slider();
    dispSlider->setRange(0.0, 100.0);
    dispSlider->setValue(68.0);
    sliderTile->addChild(dispSlider, 0.0);
    row2->addChild(sliderTile, 1.3);

    auto* playTile = new FlexItem(FlexDirection::Column);
    playTile->setPadding(Tokens::Space::Md, Tokens::Space::Lg);
    playTile->setSpacing(Tokens::Space::Sm);
    playTile->setRadius(24.0);
    playTile->setCornerCurve(CornerCurve::Continuous);
    playTile->setGlass(GlassStyle::Regular);
    playTile->setGlassBackdrop(backdrop);
    auto* trkLbl = new Label();
    trkLbl->setText(QStringLiteral("Now Playing"));
    trkLbl->setFontSize(Tokens::Type::BodySm);
    trkLbl->setFontWeight(QFont::DemiBold);
    trkLbl->setCustomColor(QColor("#FFFFFF"));
    playTile->addChild(trkLbl, 0.0);
    auto* playRow = new FlexItem(FlexDirection::Row);
    playRow->setSpacing(Tokens::Space::Sm);
    playRow->setAlign(FlexAlign::Center);
    for (IconId ico : {IconId::SkipBack, IconId::Play, IconId::SkipForward}) {
      auto* pb = new Button();
      pb->setIcon(ico);
      pb->setIconSize(16.0);
      pb->setCircular(true);
      pb->setFixedWidth(36.0);
      pb->setControlHeight(36.0);
      pb->setCustomColors(QColor(), QColor("#FFFFFF"));
      pb->setGlass(GlassStyle::Subtle);
      pb->setGlassBackdrop(backdrop);
      playRow->addChild(pb, 0.0);
    }
    playTile->addChild(playRow, 0.0);
    row2->addChild(playTile, 1.0);

    ccGrid->addChild(row2, 1.0);
    ccGrid->relayout(true);

    QObject::connect(stageHost, &QQuickItem::widthChanged, backdrop, [stageHost, backdrop, ccGrid]() {
      backdrop->setWidth(stageHost->width());
      ccGrid->setWidth(stageHost->width());
      ccGrid->relayout(true);
    });

    ccCard->setBody(stageHost);
    page->addWidget(ccCard);

    // 2. Dark Glass Toolbar Capsules (GlassStyle::Subtle & Regular)
    auto* tbCard = new Card();
    tbCard->setTitle(QStringLiteral("Toolbar Glass Capsules"));
    tbCard->setSubtitle(QStringLiteral("Subtle & Regular glass pills directly on FlexItem and Button"));

    auto* tbRow = new FlexItem(FlexDirection::Row);
    tbRow->setSpacing(Tokens::Space::Md);
    tbRow->setAlign(FlexAlign::Center);

    auto makeCapsule = [&](std::initializer_list<IconId> icons, int activeIdx) {
      auto* cap = new FlexItem(FlexDirection::Row);
      cap->setPadding(3.0, 4.0);
      cap->setSpacing(2.0);
      cap->setAlign(FlexAlign::Center);
      cap->setRadius(Tokens::Radius::Pill);
      cap->setCornerCurve(CornerCurve::Circular);
      cap->setGlass(GlassStyle::Subtle);
      int idx = 0;
      for (IconId ico : icons) {
        auto* b = new Button();
        b->setIcon(ico);
        b->setIconSize(15.0);
        b->setCircular(true);
        b->setFixedWidth(30.0);
        b->setControlHeight(30.0);
        b->setVariant(ButtonVariant::Ghost);
        if (idx == activeIdx) {
          b->setActive(true);
          b->setGlass(GlassStyle::Regular);
        }
        cap->addChild(b, 0.0);
        ++idx;
      }
      return cap;
    };

    tbRow->addChild(makeCapsule({IconId::ChevL, IconId::ChevR}, -1), 0.0);
    tbRow->addChild(makeCapsule({IconId::Grid, IconId::ListView, IconId::Columns3}, 1), 0.0);
    tbRow->addChild(makeCapsule({IconId::Share, IconId::Bookmark, IconId::MoreHorizontal}, -1), 0.0);

    auto* pillBtn = new Button();
    pillBtn->setIcon(IconId::Search);
    pillBtn->setText(QStringLiteral("Search"));
    pillBtn->setRadius(Tokens::Radius::Pill);
    pillBtn->setCornerCurve(CornerCurve::Circular);
    pillBtn->setControlHeight(36.0);
    pillBtn->setVariant(ButtonVariant::Ghost);
    pillBtn->setGlass(GlassStyle::Subtle);
    tbRow->addChild(pillBtn, 1.0);

    tbCard->setBody(tbRow);
    page->addWidget(tbCard);

    // 3. Calculator-Style Circular Tinted Glass Buttons (1-line Button::setGlass)
    auto* calcCard = new Card();
    calcCard->setTitle(QStringLiteral("Button Presets & Circular Glass Keys"));
    calcCard->setSubtitle(QStringLiteral("One-line btn->setGlass(GlassStyle::...) across variants"));

    auto* calcCol = new FlexItem(FlexDirection::Column);
    calcCol->setSpacing(Tokens::Space::Md);

    auto* keyRow = new FlexItem(FlexDirection::Row);
    keyRow->setSpacing(Tokens::Space::Sm);
    keyRow->setAlign(FlexAlign::Center);
    keyRow->setGlassGroup(true);

    struct KeySpec { const char* label; ButtonVariant var; };
    const KeySpec keys[] = {
        {"AC", ButtonVariant::Operator},
        {"%",  ButtonVariant::Operator},
        {"7",  ButtonVariant::Utility},
        {"8",  ButtonVariant::Utility},
        {"9",  ButtonVariant::Utility},
        {"+",  ButtonVariant::Primary},
        {"=",  ButtonVariant::Primary},
    };
    for (const auto& k : keys) {
      auto* kb = new Button();
      kb->setText(QString::fromLatin1(k.label));
      kb->setFontSize(Tokens::Type::TitleLg);
      kb->setFontWeight(QFont::Medium);
      kb->setCircular(true);
      kb->setFixedWidth(52.0);
      kb->setControlHeight(52.0);
      kb->setVariant(k.var);
      kb->setGlass(GlassStyle::Tinted);
      kb->setOnClick([this, lbl = QString::fromLatin1(k.label)]() {
        m_win->showToast(QStringLiteral("Pressed glass key %1").arg(lbl));
      });
      keyRow->addChild(kb, 0.0);
    }
    calcCol->addChild(keyRow, 0.0);

    auto* presetRow = new FlexItem(FlexDirection::Row);
    presetRow->setSpacing(Tokens::Space::Sm);
    presetRow->setAlign(FlexAlign::Center);
    struct PresetBtn { const char* name; GlassStyle style; ButtonVariant var; };
    const PresetBtn presets[] = {
        {"Subtle",  GlassStyle::Subtle,  ButtonVariant::Ghost},
        {"Regular", GlassStyle::Regular, ButtonVariant::Utility},
        {"Clear",   GlassStyle::Clear,   ButtonVariant::Utility},
        {"Tinted",  GlassStyle::Tinted,  ButtonVariant::Primary},
    };
    for (const auto& pr : presets) {
      auto* b = new Button();
      b->setText(QString::fromLatin1(pr.name));
      b->setVariant(pr.var);
      b->setRadius(Tokens::Radius::Pill);
      b->setCornerCurve(CornerCurve::Circular);
      b->setControlHeight(Tokens::ControlSize::Lg);
      b->setGlass(pr.style);
      presetRow->addChild(b, 1.0);
    }
    calcCol->addChild(presetRow, 0.0);

    calcCard->setBody(calcCol);
    page->addWidget(calcCard);

    return page;
  }

  void buildUi() {
    m_stack = new ViewStack();
    m_stack->addPage(QStringLiteral("prefs"), QStringLiteral("Preferences"), IconId::Sliders, buildPreferencesTab());
    m_stack->addPage(QStringLiteral("nav"), QStringLiteral("Navigation"), IconId::Layers, buildNavigationTab());
    m_stack->addPage(QStringLiteral("feedback"), QStringLiteral("Controls"), IconId::Grid, buildFeedbackTab());
    m_stack->addPage(QStringLiteral("glass"), QStringLiteral("Liquid Glass"), IconId::Sparkles, buildGlassTab());

    m_split = new OverlaySplitView();
    m_split->setCollapseBreakpoint(720.0);

    // Full-Height Left Sidebar (from y=0 to bottom)
    m_sidebar = new Sidebar();

    auto* sideHdr = new HeaderBar();
    sideHdr->attachToWindow(m_win, false);
    auto* sideCloseBtn = makeIconButton(IconId::PanelLeft, [this]() { m_split->toggleSidebar(); },
                                        Tokens::ControlSize::Sm, 15.0, ButtonVariant::Ghost, true);
    sideHdr->left()->addChild(sideCloseBtn, 0.0);

    auto* winTitle = new WindowTitle();
    winTitle->setAlign(FlexAlign::Start);
    winTitle->setTitle(QStringLiteral("Widgets"));
    sideHdr->left()->addChild(winTitle, 0.0);
    m_sidebar->setHeader(sideHdr);

    m_sidebar->addSection(QStringLiteral("Pages"));
    m_sidebar->addItem({QStringLiteral("prefs"), QStringLiteral("Preferences"), IconId::Sliders, {}});
    m_sidebar->addItem({QStringLiteral("nav"), QStringLiteral("Navigation"), IconId::Layers, {}});
    m_sidebar->addItem({QStringLiteral("feedback"), QStringLiteral("Controls"), IconId::Grid, {}});
    m_sidebar->addItem({QStringLiteral("glass"), QStringLiteral("Liquid Glass"), IconId::Sparkles, {}});
    m_sidebar->addSection(QStringLiteral("Dialogs"));
    m_sidebar->addItem({QStringLiteral("dlg_alert"), QStringLiteral("Alert"), IconId::Info, {}});
    m_sidebar->addItem({QStringLiteral("dlg_sheet"), QStringLiteral("Bottom Sheet"), IconId::Dock, {}});
    m_sidebar->addItem({QStringLiteral("dlg_about"), QStringLiteral("About"), IconId::BookOpen, {}});

    m_sidebar->setOnSelected([this](const QString& id) {
      if (id == QLatin1String("dlg_alert")) { openAlertDemo(); return; }
      if (id == QLatin1String("dlg_sheet")) { openSheetDemo(); return; }
      if (id == QLatin1String("dlg_about")) { openAboutDemo(); return; }
      m_stack->setVisibleChildName(id);
    });
    m_stack->setOnChanged([this](const QString& id, int) { m_sidebar->setSelectedId(id); });

    // Full-Height Right Main Pane (its own HeaderBar + ViewStack)
    auto* mainPane = new FlexItem(FlexDirection::Column);
    mainPane->setBackground(ColorRole::WindowBg, 0.0);

    auto* mainHdr = new HeaderBar();
    mainHdr->attachToWindow(m_win, true);

    auto* mainSideBtn = makeIconButton(IconId::PanelLeft, [this]() { m_split->toggleSidebar(); },
                                       Tokens::ControlSize::Sm, 15.0, ButtonVariant::Ghost, true);
    mainSideBtn->setVisibleInLayout(false);
    mainHdr->left()->addChild(mainSideBtn, 0.0);

    auto* switcher = new ViewSwitcher();
    switcher->setStack(m_stack);
    mainHdr->center()->addChild(switcher, 0.0);

    auto* themeBtn = makeIconButton(IconId::Sun, []() { Theme::instance().toggle(); },
                                    Tokens::ControlSize::Sm, 15.0, ButtonVariant::Ghost, true);
    mainHdr->right()->addChild(themeBtn, 0.0);

    auto syncToggleBtn = [this, mainSideBtn]() {
      const bool docked = m_split && !m_split->isCollapsed() && m_split->isSidebarShown();
      mainSideBtn->setVisibleInLayout(!docked);
    };
    m_split->setOnCollapsedChanged([syncToggleBtn](bool) { syncToggleBtn(); });
    sideCloseBtn->setOnClick([this, syncToggleBtn]() {
      m_split->toggleSidebar();
      syncToggleBtn();
    });
    mainSideBtn->setOnClick([this, syncToggleBtn]() {
      m_split->toggleSidebar();
      syncToggleBtn();
    });

    mainPane->addChild(mainHdr, 0.0);
    mainPane->addChild(m_stack, 1.0);

    m_split->setSidebar(m_sidebar, 212.0);
    m_split->setContent(mainPane);
    m_win->contentRoot()->addChild(m_split, 1.0);
  }

  bool m_pluginMode = false;
  Window* m_win = nullptr;
  OverlaySplitView* m_split = nullptr;
  Sidebar* m_sidebar = nullptr;
  ViewStack* m_stack = nullptr;
};

} // namespace

LERPKIT_APP_ENTRY("showcase", "org.lerp.LerpKitShowcase", "Widgets", ShowcaseApp)
