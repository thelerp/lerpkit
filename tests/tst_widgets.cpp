// Unit test suite for LerpKit desktop widgets.
#include "lerp/kit/AppSettings.hpp"
#include "lerp/kit/Glass.hpp"
#include "lerp/kit/LerpKit.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cassert>
#include <cmath>
#include <iostream>
#include <sys/stat.h>

using namespace lerp::kit;

int main(int argc, char* argv[]) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  configureProcessDefaults();
  QGuiApplication app(argc, argv);

  // 1. WindowTitle
  {
    WindowTitle wt;
    wt.setTitle(QStringLiteral("Files"));
    wt.setSubtitle(QStringLiteral("/home/user"));
    assert(wt.title() == QStringLiteral("Files"));
    assert(wt.subtitle() == QStringLiteral("/home/user"));
  }

  // 2. Clamp + PreferencesPage + PreferencesGroup + All Rows
  {
    PreferencesPage page;
    page.setMaximumWidth(640.0);
    auto* grp = new PreferencesGroup();
    grp->setTitle(QStringLiteral("General"));
    grp->setDescription(QStringLiteral("Core desktop preferences"));

    auto* ar = new ActionRow();
    ar->setTitle(QStringLiteral("Action"));
    ar->setSubtitle(QStringLiteral("Sub"));
    ar->setIcon(IconId::Settings);
    grp->addRow(ar);

    auto* sw = new SwitchRow();
    sw->setTitle(QStringLiteral("Toggle"));
    sw->setChecked(true);
    assert(sw->isChecked());
    grp->addRow(sw);

    auto* ck = new CheckRow();
    ck->setTitle(QStringLiteral("Check"));
    ck->setChecked(false);
    assert(!ck->isChecked());
    grp->addRow(ck);

    auto* cr = new ComboRow();
    cr->setOptions({QStringLiteral("A"), QStringLiteral("B")});
    cr->setSelectedIndex(1);
    assert(cr->currentText() == QStringLiteral("B"));
    grp->addRow(cr);

    auto* er = new EntryRow();
    er->setTitle(QStringLiteral("Token"));
    er->setText(QStringLiteral("abc"));
    er->setPasswordMode(true);
    assert(er->text() == QStringLiteral("abc"));
    grp->addRow(er);

    auto* sp = new SpinRow();
    sp->setRange(10.0, 20.0);
    sp->setStep(2.0);
    sp->setValue(50.0);
    assert(std::abs(sp->value() - 20.0) < 1e-6);
    grp->addRow(sp);

    auto* sl = new SliderRow();
    sl->setRange(0.0, 100.0);
    sl->setValue(42.0);
    assert(std::abs(sl->value() - 42.0) < 1e-6);
    grp->addRow(sl);

    auto* col = new ColorRow();
    col->setColors({QColor("#ff0000"), QColor("#00ff00")});
    col->setSelectedIndex(1);
    assert(col->selectedColor() == QColor("#00ff00"));
    grp->addRow(col);

    auto* exp = new ExpanderRow();
    exp->setTitle(QStringLiteral("Advanced"));
    exp->addRow(new ActionRow());
    exp->setExpanded(true);
    assert(exp->isExpanded());
    grp->addRow(exp);

    auto* br = new ButtonRow();
    br->setTitle(QStringLiteral("Reset"));
    br->setTone(RowTone::Destructive);
    grp->addRow(br);

    assert(grp->rowCount() == 10);
    page.addGroup(grp);
  }

  // 3. ViewStack + ViewSwitcher + TabBar + NavigationView + Carousel
  {
    ViewStack stack;
    ViewSwitcher switcher;
    switcher.setStack(&stack);
    stack.addPage(QStringLiteral("a"), QStringLiteral("A"), IconId::Home, new FlexItem(FlexDirection::Column));
    stack.addPage(QStringLiteral("b"), QStringLiteral("B"), IconId::Grid, new FlexItem(FlexDirection::Column));
    stack.setBadgeCount(QStringLiteral("b"), 4);
    stack.setVisibleChildName(QStringLiteral("b"));
    assert(stack.visibleChildIndex() == 1);
    assert(stack.visibleChildName() == QStringLiteral("b"));

    TabBar tabs;
    tabs.addTab({QStringLiteral("1"), QStringLiteral("One"), IconId::FileText, true, false});
    tabs.addTab({QStringLiteral("2"), QStringLiteral("Two"), IconId::FileText, true, true});
    assert(tabs.tabCount() == 2);
    assert(tabs.activeIndex() == 1);
    tabs.removeTab(1);
    assert(tabs.tabCount() == 1);
    assert(tabs.activeIndex() == 0);

    // Auto-hide + external model batch sync
    TabBar autoTabs;
    autoTabs.setAutoHide(true);
    autoTabs.setExternalModel(true);
    autoTabs.setTabs({{QStringLiteral("a"), QStringLiteral("notes.txt")}}, 0, false);
    assert(!autoTabs.isStripShown());
    autoTabs.setTabs({{QStringLiteral("a"), QStringLiteral("notes.txt")},
                      {QStringLiteral("b"), QStringLiteral("readme.md"), IconId::None, true, true}}, 1, false);
    assert(autoTabs.isStripShown());
    assert(autoTabs.tabCount() == 2);
    assert(autoTabs.activeIndex() == 1);
    autoTabs.setTabs({{QStringLiteral("a"), QStringLiteral("notes.txt")}}, 0, false);
    assert(!autoTabs.isStripShown());

    NavigationView nav;
    nav.push(QStringLiteral("root"), QStringLiteral("Root"), new FlexItem(FlexDirection::Column));
    nav.push(QStringLiteral("sub"), QStringLiteral("Sub"), new FlexItem(FlexDirection::Column));
    assert(nav.depth() == 2);
    assert(nav.currentId() == QStringLiteral("sub"));
    assert(nav.pop());
    assert(nav.depth() == 1);
    assert(!nav.pop());

    Carousel car;
    car.addPage(new FlexItem(FlexDirection::Column));
    car.addPage(new FlexItem(FlexDirection::Column));
    car.addPage(new FlexItem(FlexDirection::Column));
    car.next();
    assert(car.currentIndex() == 1);
    car.previous();
    assert(car.currentIndex() == 0);
  }

  // 4. OverlaySplitView + WrapBox + ToggleGroup + Chip + Banner + InlineMessage + ProgressBar + Spinner + Avatar
  {
    OverlaySplitView split;
    split.setSidebar(new Sidebar(), 240.0);
    split.setContent(new FlexItem(FlexDirection::Column));
    split.setCollapseBreakpoint(720.0);
    split.setSize(QSizeF(1000.0, 600.0));
    assert(!split.isCollapsed());
    split.setSize(QSizeF(500.0, 600.0));
    assert(split.isCollapsed());

    WrapBox wrap;
    wrap.setWidth(200.0);
    auto* c1 = new Chip();
    c1->setText(QStringLiteral("Tag 1"));
    c1->setCheckable(true);
    c1->setChecked(true);
    assert(c1->isChecked());
    wrap.addChild(c1);

    ToggleGroup tg;
    tg.setMultiSelect(true);
    tg.setOptions({{QStringLiteral("a"), QStringLiteral("A")}, {QStringLiteral("b"), QStringLiteral("B")}});
    tg.setSelectedIndex(0, true);
    tg.setSelectedIndex(1, true);
    assert(tg.selectedIndices().size() == 2);

    Banner banner;
    banner.setTitle(QStringLiteral("Notice"));
    banner.setTone(MessageTone::Warning);
    banner.setRevealed(false);
    assert(!banner.isRevealed());

    InlineMessage msg;
    msg.setTitle(QStringLiteral("Heads up"));
    msg.setText(QStringLiteral("All checks passed."));
    msg.setTone(MessageTone::Positive);

    ProgressBar pb;
    pb.setFraction(0.65);
    assert(std::abs(pb.fraction() - 0.65) < 1e-6);
    pb.setIndeterminate(true);
    assert(pb.isIndeterminate());

    Spinner sp;
    sp.setSpinning(false);
    assert(!sp.isSpinning());

    Avatar av;
    av.setText(QStringLiteral("Ada Lovelace"));
    av.setSize(48.0);
  }

  // 5. Continuous Corners, Capsules & Concentric Radius Tokens
  {
    static_assert(Tokens::Radius::Window == 22.0);
    static_assert(Tokens::Radius::concentric(22.0, 8.0) == 14.0);
    static_assert(Tokens::Radius::concentric(14.0, 12.0) == 4.0); // clamped cleanly to minRadius (Xs)
    static_assert(Tokens::Radius::concentric(0.0, 8.0) == 0.0);
    static_assert(Tokens::Radius::concentric(Tokens::Radius::Pill, 6.0) == Tokens::Radius::Pill);

    FlexItem box(FlexDirection::Column);
    box.setBackground(ColorRole::Surface, Tokens::Radius::Card);
    assert(box.cornerCurve() == CornerCurve::Continuous);
    box.setCornerCurve(CornerCurve::Circular);
    assert(box.cornerCurve() == CornerCurve::Circular);

    Button btn;
    btn.setRadius(Tokens::Radius::Md);
    btn.setCornerCurve(CornerCurve::Continuous);
    btn.setCircular(true);

    TextField tf;
    tf.setRadius(Tokens::Radius::Pill);
    tf.setCornerCurve(CornerCurve::Circular);

    SearchField sf;
    sf.setPlaceholder(QStringLiteral("Filter…"));
  }

  // 6. Dynamic Label & HeaderBar/WindowTitle width growth (must never cap at initial title width)
  {
    HeaderBar hb;
    hb.setSize(QSizeF(800.0, Tokens::ControlSize::Header));
    auto* wt = new WindowTitle();
    wt->setTitle(QStringLiteral("Wi-Fi"));
    wt->setSubtitle(QStringLiteral("Connectivity"));
    hb.center()->addChild(wt, 0.0);
    hb.center()->relayout(true);
    const qreal shortW = hb.center()->width();
    assert(shortW > 0.0);

    wt->setTitle(QStringLiteral("Printers & Scanners"));
    wt->setSubtitle(QStringLiteral("Power & Input"));
    hb.center()->relayout(true);
    const qreal longW = hb.center()->width();
    assert(longW > shortW + 30.0);

    // 7. Native Frosted Sidebar Material & Rich Interactive Rows (unified across Settings/Files/SysMon/Photos)
    OverlaySplitView osv;
    auto* frostedSb = new Sidebar();
    osv.setSidebar(frostedSb, 232.0);
    osv.setContent(new FlexItem(FlexDirection::Column));
    osv.setFrostedSidebar(true);
    assert(osv.frostedSidebar());
    assert(frostedSb->isFrosted());
    assert(frostedSb->selectionStyle() == SidebarSelectionStyle::Accent);
    frostedSb->setSelectionStyle(SidebarSelectionStyle::Neutral);
    assert(frostedSb->selectionStyle() == SidebarSelectionStyle::Neutral);
    if (BackdropBlur::protocolAvailable() && Theme::instance().glassEnabled() &&
        !Theme::instance().reduceTransparency()) {
      assert(sidebarGlassColor().alpha() == Tokens::Opacity::SidebarGlassAlphaDark ||
             sidebarGlassColor().alpha() == Tokens::Opacity::SidebarGlassAlphaLight);
    } else {
      assert(sidebarGlassColor().alpha() == 255);
    }

    int selNotifyCount = 0;
    frostedSb->setOnSelected([&selNotifyCount](const QString&) { ++selNotifyCount; });
    auto* ejectBtn = makeIconButton(IconId::Eject, []() {}, 24.0, 13.0, ButtonVariant::Ghost);
    Sidebar::ItemSpec driveSpec;
    driveSpec.id = QStringLiteral("/mnt/usb");
    driveSpec.label = QStringLiteral("USB Drive");
    driveSpec.icon = IconId::HardDrive;
    driveSpec.trailing = ejectBtn;
    driveSpec.onMiddleClick = []() {};
    driveSpec.onContextMenu = [](QPointF) {};
    driveSpec.onDrop = [](const QList<QUrl>&, Qt::DropAction) {};
    driveSpec.canAcceptDrop = [](const QList<QUrl>&) { return true; };
    frostedSb->addItem(driveSpec);
    frostedSb->setSelectedId(QStringLiteral("/mnt/usb"), false);
    assert(selNotifyCount == 0);
    assert(frostedSb->selectedId() == QStringLiteral("/mnt/usb"));
    frostedSb->setSelectedId(QString(), false);
    assert(frostedSb->selectedId().isEmpty());
    frostedSb->syncContentGeometry();

    // 8. Public Motion Engine & reduceMotion respect
    Theme::instance().setReduceMotion(true);
    assert(Theme::instance().reduceMotion());
    qreal animVal = 0.0;
    Motion::animateScalar(&osv, "test_rm", 0.0, 1.0, 200, QEasingCurve::OutCubic,
                          [&animVal](qreal v) { animVal = v; });
    assert(std::abs(animVal - 1.0) < 1e-6);
    Theme::instance().setReduceMotion(false);
    assert(!Theme::instance().reduceMotion());
  }

  // 9. GPU-Accelerated Liquid Glass Primitive & Direct Button/FlexItem Integration
  {
    const auto reg = glassPreset(GlassStyle::Regular, true);
    const auto clr = glassPreset(GlassStyle::Clear, true);
    const auto tnt = glassPreset(GlassStyle::Tinted, true);
    const auto sub = glassPreset(GlassStyle::Subtle, true);
    assert(reg.enabled && clr.enabled && tnt.enabled && sub.enabled);
    assert(clr.bodyOpacity < reg.bodyOpacity);
    assert(tnt.bodyOpacity > reg.bodyOpacity);
    assert(!glassPreset(GlassStyle::None, true).enabled);

    LiquidGlassSurface surf;
    surf.setStyle(GlassStyle::Clear);
    surf.setCornerRadius(Tokens::Radius::Card);
    surf.setCornerCurve(CornerCurve::Continuous);
    surf.setHoverFactor(0.5);
    surf.setPressFactor(0.25);
    assert(std::abs(surf.hoverFactor() - 0.5) < 1e-6);
    assert(std::abs(surf.pressFactor() - 0.25) < 1e-6);

    FlexItem backdrop(FlexDirection::Column);
    backdrop.setSize(QSizeF(320.0, 200.0));

    FlexItem glassCard(FlexDirection::Row);
    glassCard.setRadius(Tokens::Radius::Pill);
    glassCard.setCornerCurve(CornerCurve::Circular);
    glassCard.setGlass(GlassStyle::Regular);
    glassCard.setGlassBackdrop(&backdrop);
    assert(glassCard.glassStyle() == GlassStyle::Regular);
    glassCard.setGlass(GlassStyle::None);
    assert(glassCard.glassStyle() == GlassStyle::None);

    Button glassBtn;
    glassBtn.setCircular(true);
    glassBtn.setVariant(ButtonVariant::Primary);
    glassBtn.setGlass(GlassStyle::Tinted);
    glassBtn.setGlassBackdrop(&backdrop);
    assert(glassBtn.glassStyle() == GlassStyle::Tinted);

    FlexItem glassGrp(FlexDirection::Row);
    glassGrp.setGlassGroup(true);
    assert(glassGrp.isGlassGroup());
    glassGrp.setGlassGroup(false);
    assert(!glassGrp.isGlassGroup());
  }

  // 8. Theme partial-delta scale regression (uiScaleAuto + uiScale independence)
  {
    auto& theme = Theme::instance();
    const auto sendDelta = [&](const QVariantMap& delta) {
      const bool ok = QMetaObject::invokeMethod(&theme, "onDBusAppearanceChanged",
                                                Qt::DirectConnection,
                                                Q_ARG(QVariantMap, delta));
      assert(ok);
    };
    sendDelta({{QStringLiteral("uiScaleAuto"), true}, {QStringLiteral("uiScale"), 1.5}});
    assert(std::abs(theme.uiScale() - 1.0) < 1e-6);
    // Turning auto off without resending uiScale must apply the remembered manual scale (1.5).
    sendDelta({{QStringLiteral("uiScaleAuto"), false}});
    assert(std::abs(theme.uiScale() - 1.5) < 1e-6);
    // Turning auto back on resets effective scale to 1.0.
    sendDelta({{QStringLiteral("uiScaleAuto"), true}});
    assert(std::abs(theme.uiScale() - 1.0) < 1e-6);
    // Changing manual scale while auto is enabled must NOT override auto (1.0),
    // but must take effect once auto is disabled later.
    sendDelta({{QStringLiteral("uiScale"), 1.25}});
    assert(std::abs(theme.uiScale() - 1.0) < 1e-6);
    sendDelta({{QStringLiteral("uiScaleAuto"), false}});
    assert(std::abs(theme.uiScale() - 1.25) < 1e-6);
    // Restore default auto state.
    sendDelta({{QStringLiteral("uiScaleAuto"), true}, {QStringLiteral("uiScale"), 1.0}});
    assert(std::abs(theme.uiScale() - 1.0) < 1e-6);

    // High-contrast palette adjustment and iconTheme reset back to fallback.
    const QColor normalBorder = theme.palette().border;
    theme.setHighContrast(true);
    assert(theme.highContrast());
    assert(theme.palette().border.alpha() > normalBorder.alpha());
    theme.setHighContrast(false);
    assert(theme.palette().border == normalBorder);

    sendDelta({{QStringLiteral("iconTheme"), QStringLiteral("CustomIcons")}});
    assert(theme.iconTheme() == QStringLiteral("CustomIcons"));
    sendDelta({{QStringLiteral("iconTheme"), QString()}});
    assert(!theme.iconTheme().isEmpty() && theme.iconTheme() != QStringLiteral("CustomIcons"));
  }

  // 10. AppSettings: sanitizeAppId, atomic save/reload, setRoot no-op, _version > 1 protection
  {
    QTemporaryDir tmpDir;
    assert(tmpDir.isValid());
    const bool hadXdgCfg = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    const QByteArray prevXdgCfg = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", tmpDir.path().toUtf8());

    // Path traversal & dot sanitization
    {
      AppSettings dots3(QStringLiteral("..."));
      assert(dots3.appId() == QStringLiteral("app"));
      assert(dots3.filePath() == tmpDir.path() + QStringLiteral("/lerp/apps/app/prefs.json"));

      AppSettings dots4(QStringLiteral("...."));
      assert(dots4.appId() == QStringLiteral("app"));

      AppSettings wrapped(QStringLiteral("..foo.."));
      assert(wrapped.appId() == QStringLiteral("foo"));

      AppSettings trav(QStringLiteral("../../etc/passwd"));
      assert(!trav.appId().contains(QStringLiteral("..")));
      assert(!trav.appId().contains(QLatin1Char('/')));
    }

    // Atomic save, reload, and setRoot no-op when object omits "_version"
    {
      AppSettings writer(QStringLiteral("unit-test-app"));
      writer.set(QStringLiteral("flag"), true);
      writer.set(QStringLiteral("count"), 42);
      writer.set(QStringLiteral("name"), QStringLiteral("lerp"));
      assert(writer.flush());

      AppSettings reader(QStringLiteral("unit-test-app"));
      assert(!reader.hasParseError());
      assert(reader.getBool(QStringLiteral("flag")) == true);
      assert(reader.getInt(QStringLiteral("count")) == 42);
      assert(reader.getString(QStringLiteral("name")) == QStringLiteral("lerp"));

      struct stat stBefore{};
      assert(::stat(QFile::encodeName(reader.filePath()).constData(), &stBefore) == 0);

      QJsonObject sameNoVersion;
      sameNoVersion.insert(QStringLiteral("flag"), true);
      sameNoVersion.insert(QStringLiteral("count"), 42);
      sameNoVersion.insert(QStringLiteral("name"), QStringLiteral("lerp"));
      reader.setRoot(sameNoVersion);
      assert(reader.flush());

      struct stat stAfter{};
      assert(::stat(QFile::encodeName(reader.filePath()).constData(), &stAfter) == 0);
      assert(stBefore.st_ino == stAfter.st_ino);

      sameNoVersion.insert(QStringLiteral("count"), 99);
      reader.setRoot(sameNoVersion);
      assert(reader.flush());

      AppSettings reloaded(QStringLiteral("unit-test-app"));
      assert(reloaded.getInt(QStringLiteral("count")) == 99);
    }

    // Future schema (_version > 1) read-only protection
    {
      const QString futureDir = tmpDir.path() + QStringLiteral("/lerp/apps/future-app");
      assert(QDir().mkpath(futureDir));
      const QString futurePath = futureDir + QStringLiteral("/prefs.json");
      {
        QFile f(futurePath);
        assert(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(R"({"_version": 2, "futureKey": "keep"})");
      }

      AppSettings future(QStringLiteral("future-app"));
      assert(future.hasParseError());
      assert(future.getString(QStringLiteral("futureKey")) == QStringLiteral("keep"));
      future.set(QStringLiteral("futureKey"), QStringLiteral("overwrite"));
      assert(!future.flush());

      QFile verify(futurePath);
      assert(verify.open(QIODevice::ReadOnly));
      const QJsonDocument doc = QJsonDocument::fromJson(verify.readAll());
      assert(doc.isObject());
      assert(doc.object().value(QStringLiteral("_version")).toInt() == 2);
      assert(doc.object().value(QStringLiteral("futureKey")).toString() == QStringLiteral("keep"));
    }

    if (hadXdgCfg) qputenv("XDG_CONFIG_HOME", prevXdgCfg);
    else qunsetenv("XDG_CONFIG_HOME");
  }

  std::cout << "tst_widgets: passed\n";
  return 0;
}
