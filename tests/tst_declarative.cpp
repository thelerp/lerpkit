// Offscreen tests for LerpKit Layout (FlexItem/ZStackItem/GridItem), Reactive, and Declarative DSL.
#include "lerp/kit/UI.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QWheelEvent>

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace lerp::kit;

namespace {

void testFlexHiddenAncestorAndAutoRelayout() {
  // Regression test for the Spotlight Applications category-pill bug:
  // populating a FlexItem while an ancestor is hidden MUST still measure & arrange children!
  QQuickWindow win;
  QQuickItem hiddenAncestor(win.contentItem());
  hiddenAncestor.setVisible(false);
  hiddenAncestor.setSize(QSizeF(500, 100));

  Label* pillA = nullptr;
  Label* pillB = nullptr;
  Label* pillC = nullptr;
  FlexItem* row = ui::HStack()
                      .spacing(8.0)
                      .padding(4.0, 12.0, 4.0, 10.0)
                      .align(FlexAlign::Center)
                      .children(ui::Text(QStringLiteral("Games")).font(13).ref(pillA),
                                ui::Text(QStringLiteral("Utilities")).font(13).ref(pillB),
                                ui::Text(QStringLiteral("Hidden")).font(13).visible(false).ref(pillC))
                      .mount(&hiddenAncestor);

  row->setSize(QSizeF(400, 40));
  row->relayout(true);

  assert(row->implicitWidth() > 50.0);
  assert(pillA->x() == 10.0);
  assert(pillB->x() > pillA->x() + pillA->width());
  assert(pillB->width() > 20.0);
  // Explicitly hidden child stays excluded from layout width
  const qreal widthWithoutC = row->implicitWidth();
  // Reactive visibility toggle marks layout dirty even while ancestor is still hidden!
  pillC->setVisibleInLayout(true);
  row->relayout(false);
  assert(row->implicitWidth() > widthWithoutC);
  assert(pillC->x() > pillB->x() + pillB->width());

  // Even raw setVisible(false) while ancestor is hidden auto-dirties when ancestor becomes visible!
  pillC->setVisible(false);
  hiddenAncestor.setVisible(true);
  row->relayout(false);
  assert(row->isVisible());
  assert(qFuzzyCompare(row->implicitWidth(), widthWithoutC));

  // Changing label text must mark FlexItem dirty automatically (no manual markLayoutDirty).
  const qreal wBefore = row->implicitWidth();
  pillA->setText(QStringLiteral("Productivity & Finance Long Label"));
  row->relayout(false);
  assert(row->implicitWidth() > wBefore + 40.0);

  // Per-child alignSelf overrides container align
  FlexItem* aligned = ui::HStack()
                          .padding(0)
                          .align(FlexAlign::Center)
                          .children(ui::Box().fixedSize(20, 10).alignSelf(FlexAlign::Start),
                                    ui::Box().fixedSize(20, 10).alignSelf(FlexAlign::End))
                          .mount(&hiddenAncestor);
  aligned->setSize(QSizeF(100, 40));
  aligned->relayout(true);
  const auto kids = aligned->childItems();
  int startFound = 0, endFound = 0;
  for (QQuickItem* k : kids) {
    if (qFuzzyCompare(k->y(), 0.0) && qFuzzyCompare(k->height(), 10.0)) ++startFound;
    if (qFuzzyCompare(k->y(), 30.0) && qFuzzyCompare(k->height(), 10.0)) ++endFound;
  }
  assert(startFound == 1 && endFound == 1);
}

void testZStackAndGrid() {
  QQuickItem root;
  FlexItem* fillBg = nullptr;
  Label* centerLbl = nullptr;
  FlexItem* badge = nullptr;

  ZStackItem* z = ui::ZStack()
                      .padding(4.0)
                      .children(ui::Box().bg(ColorRole::Surface, 8.0).zAlign(ZAlign::Fill).ref(fillBg),
                                ui::Text(QStringLiteral("Center")).zAlign(ZAlign::Center).ref(centerLbl),
                                ui::Box().fixedSize(16, 16).zAlign(ZAlign::TopEnd).ref(badge))
                      .mount(&root);
  z->setSize(QSizeF(200, 80));
  z->relayout(true);

  assert(fillBg->x() == 4.0 && fillBg->y() == 4.0);
  assert(fillBg->width() == 192.0 && fillBg->height() == 72.0);
  assert(std::abs((centerLbl->x() + centerLbl->width() * 0.5) - 100.0) <= 1.0);
  assert(std::abs((centerLbl->y() + centerLbl->height() * 0.5) - 40.0) <= 1.0);
  assert(badge->x() == 180.0 && badge->y() == 4.0);

  // GridItem: 3 fixed columns, 5 items -> 2 rows
  GridItem* grid = ui::Grid()
                       .columns(3)
                       .cellHeight(50.0)
                       .spacing(10.0)
                       .padding(8.0)
                       .mount(&root);
  std::vector<QQuickItem*> cells;
  for (int i = 0; i < 5; ++i) {
    auto* c = ui::Box().get();
    grid->addChild(c);
    cells.push_back(c);
  }
  grid->setWidth(336.0); // 336 - 16 pad = 320; 3 cols + 2*10 gap = 100 each
  grid->relayout(true);
  assert(grid->resolvedColumns() == 3);
  assert(qFuzzyCompare(grid->implicitHeight(), 8.0 + 50.0 * 2.0 + 10.0 + 8.0));
  assert(qFuzzyCompare(cells[0]->x(), 8.0) && qFuzzyCompare(cells[0]->y(), 8.0));
  assert(qFuzzyCompare(cells[0]->width(), 100.0) && qFuzzyCompare(cells[0]->height(), 50.0));
  assert(qFuzzyCompare(cells[1]->x(), 118.0));
  assert(qFuzzyCompare(cells[3]->x(), 8.0) && qFuzzyCompare(cells[3]->y(), 68.0));
}

void testGlassContainerAutoGeometry() {
  QQuickItem root;
  GlassContainer* gc = ui::GlassBox(20.0, QStringLiteral("liquid_osd"), false, true)
                           .padding(8.0)
                           .children(ui::Text(QStringLiteral("OSD")).zAlign(ZAlign::Center))
                           .mount(&root);
  gc->setSize(QSizeF(220.0, 56.0));
  gc->relayout(true);
  assert(gc->surface().rect() == QRectF(0.0, 0.0, 220.0, 56.0));
  assert(qFuzzyCompare(gc->surface().radius(), 20.0));
  gc->syncGlass(false, true, overlayPalette(true));
  assert(gc->surface().fallbackBg()->isVisible());
  gc->deactivate();
}

void testReactiveStateBatchAndLifetime() {
  State<int> count{1};
  State<QString> prefix{QStringLiteral("Item")};

  int fireCount = 0;
  QString lastText;
  {
    auto owner = std::make_unique<QObject>();
    auto labelState = derive(
        owner.get(),
        [](const QString& p, int n) { return QStringLiteral("%1 #%2").arg(p).arg(n); },
        prefix, count);

    labelState.observe(owner.get(), [&](const QString& s) {
      ++fireCount;
      lastText = s;
    });
    assert(fireCount == 1 && lastText == QStringLiteral("Item #1"));

    // Idempotent set must not fire
    count.set(1);
    assert(fireCount == 1);

    // Batched updates coalesce into a single emission
    {
      BatchScope batch;
      prefix.set(QStringLiteral("Row"));
      count.set(2);
      count.set(3);
      assert(fireCount == 1);
    }
    assert(fireCount == 2 && lastText == QStringLiteral("Row #3"));
    assert(count.observerCount() == 1);
  }
  // Owner destroyed: observer pruned and never invoked again
  count.set(42);
  assert(fireCount == 2);
  assert(count.observerCount() == 0);
}

void testDeclarativeBindingsAndReconciler() {
  QQuickItem root;
  State<QString> title{QStringLiteral("Initial")};
  State<bool> showSub{false};

  Label* titleLbl = nullptr;
  Label* subLbl = nullptr;
  FlexItem* card = ui::VStack()
                       .spacing(4.0)
                       .padding(8.0)
                       .children(ui::Text(title).font(14, QFont::DemiBold).ref(titleLbl),
                                 ui::Text(QStringLiteral("Sub")).visible(showSub).ref(subLbl))
                       .mount(&root);
  card->setSize(QSizeF(200, 60));
  card->relayout(true);

  assert(titleLbl->text() == QStringLiteral("Initial"));
  assert(!subLbl->isVisible());

  title.set(QStringLiteral("Updated"));
  showSub.set(true);
  assert(titleLbl->text() == QStringLiteral("Updated"));
  assert(subLbl->isVisible());

  // Keyed reconciler reuses existing instances on reorder & removes stale ones
  struct RowHandle {
    int id = 0;
    int updateCalls = 0;
    std::size_t lastIdx = 0;
  };
  std::vector<std::pair<int, RowHandle>> rows;
  int created = 0, destroyed = 0;

  auto sync = [&](const std::vector<int>& ids) {
    ui::reconcileKeyed(
        rows, ids,
        [](int id) { return id; },
        [&](int id) {
          ++created;
          return RowHandle{id, 0, 0};
        },
        [](RowHandle& h, int, std::size_t idx) {
          ++h.updateCalls;
          h.lastIdx = idx;
        },
        [&](RowHandle&) { ++destroyed; });
  };

  sync({10, 20, 30});
  assert(created == 3 && destroyed == 0 && rows.size() == 3);
  sync({30, 10, 40});
  assert(created == 4 && destroyed == 1 && rows.size() == 3);
  assert(rows[0].first == 30 && rows[0].second.updateCalls == 2 && rows[0].second.lastIdx == 0);
  assert(rows[1].first == 10 && rows[1].second.updateCalls == 2 && rows[1].second.lastIdx == 1);
  assert(rows[2].first == 40 && rows[2].second.updateCalls == 1 && rows[2].second.lastIdx == 2);
}

void testPublicPrimitivesQtGrade() {
  QQuickWindow win;
  win.setWidth(400);
  win.setHeight(300);

  // 1) Multi-line explicit \n newlines & maxLines on public TextItem (Label)
  auto* singleLbl = new Label(win.contentItem());
  singleLbl->setText(QStringLiteral("Line one"));
  const qreal oneLineH = singleLbl->implicitHeight();

  auto* multiLbl = new Label(win.contentItem());
  multiLbl->setWrap(true);
  multiLbl->setMaxLines(4);
  multiLbl->setFixedWidth(220.0);
  multiLbl->setText(QStringLiteral("First line\nSecond line\nThird line"));
  assert(multiLbl->implicitHeight() >= oneLineH * 2.3);

  // 2) TextField (TextInputItem): Unicode grapheme backspace, Undo/Redo, IME, line shortcuts, Password security
  auto* tf = new TextField(win.contentItem());
  tf->setSize(QSizeF(240.0, 34.0));
  tf->focusInput();

  QQuickItem* rawInput = nullptr;
  for (QQuickItem* kid : tf->childItems()) {
    if (kid->flags() & QQuickItem::ItemAcceptsInputMethod) {
      rawInput = kid;
      break;
    }
  }
  assert(rawInput != nullptr);

  auto sendKey = [&](int key, Qt::KeyboardModifiers mods = Qt::NoModifier, const QString& txt = QString()) {
    QKeyEvent ev(QEvent::KeyPress, key, mods, txt);
    QCoreApplication::sendEvent(rawInput, &ev);
  };

  sendKey(Qt::Key_H, Qt::NoModifier, QStringLiteral("Hello"));
  assert(tf->text() == QStringLiteral("Hello"));
  // Insert emoji (surrogate pair) then backspace once -> must remove full emoji cleanly!
  sendKey(Qt::Key_Space, Qt::NoModifier, QString::fromUtf8(" 🎨"));
  assert(tf->text() == QString::fromUtf8("Hello 🎨"));
  sendKey(Qt::Key_Backspace);
  assert(tf->text() == QStringLiteral("Hello "));

  // Word delete (Ctrl+W) + Undo (Ctrl+Z) + Redo (Ctrl+Shift+Z)
  sendKey(Qt::Key_W, Qt::ControlModifier);
  assert(tf->text().isEmpty());
  sendKey(Qt::Key_Z, Qt::ControlModifier);
  assert(tf->text() == QStringLiteral("Hello "));
  sendKey(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
  assert(tf->text().isEmpty());

  // IME commit event
  {
    QInputMethodEvent imEv(QStringLiteral("ni"), {});
    imEv.setCommitString(QStringLiteral("你好"));
    QCoreApplication::sendEvent(rawInput, &imEv);
  }
  assert(tf->text() == QStringLiteral("你好"));
  assert(rawInput->inputMethodQuery(Qt::ImSurroundingText).toString() == QStringLiteral("你好"));

  // Password mode security: must never expose text via ImSurroundingText or allow Undo back to plaintext
  tf->setPasswordMode(true);
  tf->setText(QStringLiteral("secret123"));
  assert(rawInput->inputMethodQuery(Qt::ImSurroundingText).toString().isEmpty());
  sendKey(Qt::Key_Backspace);
  assert(tf->text() == QStringLiteral("secret12"));
  sendKey(Qt::Key_Z, Qt::ControlModifier);
  assert(tf->text() == QStringLiteral("secret12")); // undo disabled in password mode!

  // 3) ScrollView (SmoothScrollArea): wheel at top boundary ignores event for nested scroll chaining
  auto* sv = new ScrollView(win.contentItem());
  sv->setSize(QSizeF(200.0, 100.0));
  auto* tall = new FlexItem(FlexDirection::Column, sv->content());
  tall->setFixedWidth(200.0);
  tall->setFixedHeight(500.0);
  sv->content()->addChild(tall);
  sv->content()->relayout();
  QCoreApplication::processEvents();
  QQuickItem* scrollArea = nullptr;
  for (QQuickItem* kid : sv->childItems()) {
    if (kid->clip()) {
      scrollArea = kid;
      break;
    }
  }
  assert(scrollArea != nullptr);
  {
    // Scroll UP at contentY == 0 -> must ignore so parent ScrollView can scroll
    QWheelEvent upAtTop(QPointF(50, 50), QPointF(50, 50), QPoint(0, 0), QPoint(0, 120),
                        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    upAtTop.setAccepted(false);
    QCoreApplication::sendEvent(scrollArea, &upAtTop);
    assert(!upAtTop.isAccepted());

    // Scroll DOWN at contentY == 0 -> must accept
    QWheelEvent downAtTop(QPointF(50, 50), QPointF(50, 50), QPoint(0, 0), QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    downAtTop.setAccepted(false);
    QCoreApplication::sendEvent(scrollArea, &downAtTop);
    assert(downAtTop.isAccepted());
  }
}

void testReactiveGraphAndDeclarativeFull() {
  // 1) Auto-tracked computed + diamond-glitch freedom (without BatchScope!)
  QObject owner;
  State<int> a(2);
  int bRuns = 0;
  int cRuns = 0;
  int dRuns = 0;
  auto b = computed(&owner, [&]() { ++bRuns; return a.get() * 2; });
  auto c = computed(&owner, [&]() { ++cRuns; return a.get() * 3; });
  auto d = computed(&owner, [&]() { ++dRuns; return b.get() + c.get(); });

  int observedCount = 0;
  int lastD = 0;
  d.observe(&owner, [&](int v) {
    ++observedCount;
    lastD = v;
  });
  assert(lastD == 10);
  assert(observedCount == 1);
  assert(dRuns == 1);

  a.set(5); // Must evaluate D strictly ONCE (no intermediate 2*5 + 3*2 glitch!)
  assert(lastD == 25);
  assert(observedCount == 2);
  assert(dRuns == 2);

  // 2) Equality short-circuiting: positive(a) stays true across 5 -> 9, so downstream does NOT recompute
  int downstreamRuns = 0;
  auto isPos = computed(&owner, [&]() { return a.get() > 0; });
  auto tag = computed(&owner, [&]() {
    ++downstreamRuns;
    return isPos.get() ? QStringLiteral("pos") : QStringLiteral("neg");
  });
  assert(tag.get() == QStringLiteral("pos"));
  assert(downstreamRuns == 1);
  a.set(9);
  assert(tag.get() == QStringLiteral("pos"));
  assert(downstreamRuns == 1);
  a.set(-1);
  assert(tag.get() == QStringLiteral("neg"));
  assert(downstreamRuns == 2);

  // 3) Dynamic conditional branch tracking + untrack()
  State<bool> muted(true);
  State<int> volume(50);
  int labelRuns = 0;
  auto volLabel = computed(&owner, [&]() {
    ++labelRuns;
    if (muted.get()) return QStringLiteral("Muted");
    return QStringLiteral("%1%").arg(volume.get());
  });
  assert(volLabel.get() == QStringLiteral("Muted"));
  assert(labelRuns == 1);
  // While muted == true, changing volume MUST NOT recompute volLabel!
  volume.set(80);
  assert(volLabel.get() == QStringLiteral("Muted"));
  assert(labelRuns == 1);
  muted.set(false);
  assert(volLabel.get() == QStringLiteral("80%"));
  assert(labelRuns == 2);
  volume.set(90);
  assert(volLabel.get() == QStringLiteral("90%"));
  assert(labelRuns == 3);

  // 4) effect() + cleanup + owner destruction disposal
  int effectRuns = 0;
  int cleanupRuns = 0;
  {
    QObject tempOwner;
    effect(&tempOwner, [&]() -> std::function<void()> {
      const int v = volume.get();
      const int untrackedA = untrack([&]() { return a.get(); });
      (void)v;
      (void)untrackedA;
      ++effectRuns;
      return [&]() { ++cleanupRuns; };
    });
    assert(effectRuns == 1 && cleanupRuns == 0);
    a.set(42); // untracked -> must not re-run
    assert(effectRuns == 1);
    volume.set(95);
    assert(effectRuns == 2 && cleanupRuns == 1);
  } // tempOwner destroyed -> cleanup fires and effect detaches
  assert(cleanupRuns == 2);
  volume.set(99);
  assert(effectRuns == 2);

  // 5) Two-way Binding<T> + Toggle/Input bindChecked/bindText
  QQuickWindow win;
  win.setWidth(480);
  win.setHeight(360);

  State<bool> enabled(false);
  State<QString> query(QStringLiteral("hello"));
  Switch* swPtr = nullptr;
  TextField* tfPtr = nullptr;
  auto* bindRoot = ui::VStack()
                       .spacing(8)
                       .children(
                           ui::Toggle().bindChecked(enabled.binding()).ref(swPtr),
                           ui::Input().bindText(query).ref(tfPtr))
                       .mount(win.contentItem());
  assert(bindRoot != nullptr && swPtr != nullptr && tfPtr != nullptr);
  assert(!swPtr->isChecked());
  enabled.set(true);
  assert(swPtr->isChecked());
  assert(tfPtr->text() == QStringLiteral("hello"));
  query.set(QStringLiteral("world"));
  assert(tfPtr->text() == QStringLiteral("world"));

  // 6) Declarative ui::Show (with and without else branch)
  State<bool> loggedIn(false);
  int thenBuilds = 0;
  int elseBuilds = 0;
  FlexItem* showHost = nullptr;
  auto* showRoot = ui::VStack()
                       .children(
                           ui::Show(
                               loggedIn,
                               [&]() {
                                 ++thenBuilds;
                                 return ui::Text(QStringLiteral("Welcome"));
                               },
                               [&]() {
                                 ++elseBuilds;
                                 return ui::Text(QStringLiteral("Sign In"));
                               })
                               .ref(showHost))
                       .mount(win.contentItem());
  assert(showRoot != nullptr && showHost != nullptr);
  assert(thenBuilds == 0 && elseBuilds == 1);
  loggedIn.set(true);
  QCoreApplication::processEvents();
  assert(thenBuilds == 1 && elseBuilds == 1);

  // 7) Declarative reactive keyed ui::ForEach (in-place update, reorder, insert/remove, empty)
  struct RowItem {
    int id = 0;
    QString name;
    bool operator==(const RowItem&) const = default;
  };
  State<std::vector<RowItem>> rows({{1, QStringLiteral("One")}, {2, QStringLiteral("Two")}, {3, QStringLiteral("Three")}});
  int createdRows = 0;
  std::unordered_map<int, Label*> rowLabels;
  FlexItem* listHost = nullptr;
  auto* listRoot = ui::VStack()
                       .children(
                           ui::ForEach(
                               rows,
                               [](const RowItem& r) { return r.id; },
                               [&](const State<RowItem>& itemState, const State<int>& idxState) {
                                 ++createdRows;
                                 const int key = itemState.peek().id;
                                 Label* lbl = nullptr;
                                 auto rowText = computed([itemState, idxState]() {
                                   return QStringLiteral("%1:%2").arg(idxState.get()).arg(itemState.get().name);
                                 });
                                 auto built = ui::Text(rowText).ref(lbl);
                                 rowLabels[key] = lbl;
                                 return built;
                               })
                               .empty([]() { return ui::Text(QStringLiteral("Empty")); })
                               .ref(listHost))
                       .mount(win.contentItem());
  assert(listRoot != nullptr && listHost != nullptr);
  assert(createdRows == 3);
  assert(rowLabels[1]->text() == QStringLiteral("0:One"));
  assert(rowLabels[3]->text() == QStringLiteral("2:Three"));

  // In-place update + reorder: ZERO widgets recreated!
  rows.set({{3, QStringLiteral("ThreeUpdated")}, {1, QStringLiteral("One")}});
  QCoreApplication::processEvents();
  assert(createdRows == 3);
  assert(rowLabels[3]->text() == QStringLiteral("0:ThreeUpdated"));
  assert(rowLabels[1]->text() == QStringLiteral("1:One"));

  // Empty fallback
  rows.set({});
  QCoreApplication::processEvents();
  assert(listHost->childItems().size() >= 1);
  // Repopulate with new key
  rows.set({{4, QStringLiteral("Four")}});
  QCoreApplication::processEvents();
  assert(createdRows == 4);
  assert(rowLabels[4]->text() == QStringLiteral("0:Four"));

  // 8) Declarative ui::Anim + DeclarativeWidgets.hpp full Settings page
  State<qreal> cardOpacity(0.5);
  State<double> brightness(0.7);
  State<int> themeIdx(1);
  State<QString> hostName(QStringLiteral("lerp-pc"));
  SwitchRow* swRow = nullptr;
  SliderRow* slRow = nullptr;
  ComboRow* cbRow = nullptr;
  EntryRow* enRow = nullptr;

  auto* settingsPage =
      ui::PreferencesPage()
          .maxWidth(620)
          .opacity(cardOpacity, ui::Anim::easeOut(120))
          .groups(
              ui::PreferencesGroup()
                  .title(QStringLiteral("Display"))
                  .rows(
                      ui::SwitchRow()
                          .title(QStringLiteral("Auto Brightness"))
                          .bindChecked(enabled)
                          .ref(swRow),
                      ui::SliderRow()
                          .title(QStringLiteral("Brightness"))
                          .range(0.0, 1.0)
                          .bindValue(brightness)
                          .ref(slRow),
                      ui::ComboRow()
                          .title(QStringLiteral("Appearance"))
                          .options({QStringLiteral("Light"), QStringLiteral("Dark")})
                          .bindIndex(themeIdx)
                          .ref(cbRow),
                      ui::EntryRow()
                          .title(QStringLiteral("Hostname"))
                          .bindText(hostName)
                          .ref(enRow)))
          .mount(win.contentItem());
  assert(settingsPage != nullptr);
  assert(swRow && swRow->isChecked());
  assert(slRow && std::abs(slRow->value() - 0.7) < 0.01);
  assert(cbRow && cbRow->selectedIndex() == 1);
  assert(enRow && enRow->text() == QStringLiteral("lerp-pc"));

  enabled.set(false);
  brightness.set(0.35);
  themeIdx.set(0);
  hostName.set(QStringLiteral("workstation"));
  assert(!swRow->isChecked());
  assert(std::abs(slRow->value() - 0.35) < 0.01);
  assert(cbRow->selectedIndex() == 0);
  assert(enRow->text() == QStringLiteral("workstation"));
}

void testPass2HardeningAndFullWidgets() {
  // 1) Effect re-entrancy: State::set inside effect must NOT drop cleanup or re-enter synchronously
  {
    QObject owner;
    State<int> trigger(0);
    State<int> derivedTarget(0);
    int runs = 0;
    int cleanups = 0;
    int activeEffects = 0;
    int maxConcurrent = 0;

    effect(&owner, [&]() -> std::function<void()> {
      ++activeEffects;
      maxConcurrent = std::max(maxConcurrent, activeEffects);
      ++runs;
      const int v = trigger.get();
      if (v == 1 && derivedTarget.peek() == 0) {
        derivedTarget.set(10);
      }
      --activeEffects;
      return [&cleanups]() { ++cleanups; };
    });

    int targetObs = 0;
    derivedTarget.observe(&owner, [&](int) { ++targetObs; }, false);
    assert(runs == 1 && cleanups == 0 && maxConcurrent == 1);

    trigger.set(1);
    assert(runs == 2 && cleanups == 1 && maxConcurrent == 1);
    assert(derivedTarget.get() == 10 && targetObs == 1);

    trigger.set(2);
    assert(runs == 3 && cleanups == 2 && maxConcurrent == 1);
  }

  // 2) Multi-pass BatchScope dedup + 3-level diamond + Computed::get inside BatchScope
  {
    QObject owner;
    State<int> root(1);
    auto a = computed(&owner, [&]() { return root.get() + 1; });
    auto b = computed(&owner, [&]() { return root.get() * 2; });
    auto c = computed(&owner, [&]() { return a.get() + b.get(); });
    int leafEvals = 0;
    auto leaf = computed(&owner, [&]() {
      ++leafEvals;
      return c.get() + a.get();
    });
    assert(leaf.get() == 6 && leafEvals == 1);

    int rootNotifies = 0;
    root.observe(&owner, [&](int) { ++rootNotifies; }, false);
    {
      BatchScope batch;
      root.set(2);
      // Reading computed inside BatchScope must see fresh value
      assert(leaf.get() == 10);
      root.set(3);
      assert(leaf.get() == 14);
    }
    assert(rootNotifies == 1);
    assert(leaf.get() == 14);
  }

  // 3) State::field / Binding::field (nested + unrelated-field dedup), Binding::map, State::map
  {
    struct Inner {
      int port = 8080;
      bool tls = false;
      bool operator==(const Inner&) const = default;
    };
    struct Config {
      QString host = QStringLiteral("localhost");
      Inner net;
      bool operator==(const Config&) const = default;
    };

    QObject owner;
    State<Config> cfg(Config{});
    Binding<Inner> netBinding = cfg.field(&Config::net);
    Binding<int> portBinding = netBinding.field(&Inner::port);
    Binding<QString> portText = portBinding.map(
        [](int p) { return QString::number(p); },
        [](const QString& s) { return s.toInt(); });
    auto hostLen = cfg.field(&Config::host).map(&QString::size);

    int portNotifies = 0;
    portBinding.observe(&owner, [&](int) { ++portNotifies; }, false);
    assert(portBinding.get() == 8080);
    assert(portText.get() == QStringLiteral("8080"));
    assert(hostLen.get() == 9);

    // Mutating unrelated field must NOT fire portBinding observer
    cfg.update([](Config& c) { c.host = QStringLiteral("lerp.local"); });
    assert(portNotifies == 0);
    assert(hostLen.get() == 10);

    // Writing through 2-way lens updates root State<Config>
    portText.set(QStringLiteral("9090"));
    assert(cfg.get().net.port == 9090);
    assert(portBinding.get() == 9090);
    assert(portNotifies == 1);
  }

  // 4) ForEach: duplicate keys, .ref()/.visible()/.empty() before .horizontal(),
  //    non-operator== struct, 2-arg self-keyed, static range, empty layout collapse
  {
    QQuickWindow win;
    win.resize(400, 300);

    struct NonEqRow {
      int id;
      QString label;
    };
    State<std::vector<NonEqRow>> dupRows({
        {1, QStringLiteral("A")},
        {1, QStringLiteral("B")},
        {2, QStringLiteral("C")},
    });
    State<bool> listVisible(true);
    FlexItem* dupHost = nullptr;

    ui::ForEach(
        dupRows,
        [](const NonEqRow& r) { return r.id; },
        [](const NonEqRow& r) { return ui::Text(r.label); })
        .ref(dupHost)
        .visible(listVisible)
        .spacing(6.0)
        .empty([]() { return ui::Text(QStringLiteral("None")); })
        .horizontal()
        .mount(win.contentItem());

    assert(dupHost != nullptr);
    assert(dupHost->direction() == FlexDirection::Row);
    assert(dupHost->childItems().size() == 3);

    // Updating duplicate-key rows must not leak or lose items
    dupRows.set({{1, QStringLiteral("A2")}, {2, QStringLiteral("C2")}});
    assert(dupHost->childItems().size() == 2);

    // Emptying mounts the empty-state item; without .empty() it collapses layout height
    dupRows.set({});
    assert(dupHost->childItems().size() == 1);

    // Empty ForEach without .empty() collapses height inside VStack
    State<QStringList> tags({QStringLiteral("alpha"), QStringLiteral("beta")});
    FlexItem* tagHost = nullptr;
    FlexItem* stack = ui::VStack()
                          .padding(0)
                          .spacing(0)
                          .children(
                              ui::Box().fixedSize(100, 20),
                              ui::ForEach(tags, [](const QString& t) {
                                return ui::Text(t);
                              }).ref(tagHost),
                              ui::Box().fixedSize(100, 20))
                          .mount(win.contentItem());
    stack->relayout(true);
    const qreal heightWithTags = stack->implicitHeight();
    assert(heightWithTags > 40.0);

    tags.set({});
    stack->relayout(true);
    assert(qFuzzyCompare(stack->implicitHeight(), 40.0));

    // Static non-signal ForEach
    std::vector<QString> staticItems{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};
    FlexItem* staticHost = ui::ForEach(staticItems, [](const QString& s) {
                             return ui::Text(s);
                           })
                               .horizontal()
                               .mount(win.contentItem());
    assert(staticHost->direction() == FlexDirection::Row);
    assert(staticHost->childItems().size() == 3);
  }

  // 5) Synchronous ReactiveScope disposal on Show unmount (before DeferredDelete runs)
  {
    QQuickWindow win;
    State<bool> shown(true);
    State<QString> labelText(QStringLiteral("initial"));
    int observerCalls = 0;

    auto observedText = computed(&win, [&]() {
      ++observerCalls;
      return labelText.get();
    });

    ui::Show(shown, [&]() { return ui::Text(observedText); }).mount(win.contentItem());
    const int callsWhileShown = observerCalls;
    shown.set(false);
    // Mutating labelText immediately (without processEvents) must NOT trigger unmounted subtree
    labelText.set(QStringLiteral("after-unmount"));
    assert(observerCalls == callsWhileShown);
  }

  // 6) Two-way CallbackSlot composition in BOTH orders + validator bounce-back
  {
    QQuickWindow win;
    State<QString> validated(QStringLiteral("init"));
    int cbCountA = 0;
    int cbCountB = 0;
    TextField* inpA = nullptr;
    TextField* inpB = nullptr;

    // Order 1: bindText then onTextChanged
    ui::Input()
        .bindText(validated)
        .onTextChanged([&](const QString&) { ++cbCountA; })
        .ref(inpA)
        .mount(win.contentItem());
    // Order 2: onTextChanged then bindText
    ui::Input()
        .onTextChanged([&](const QString&) { ++cbCountB; })
        .bindText(validated)
        .ref(inpB)
        .mount(win.contentItem());

    // Validator clamping/uppercasing via Binding::make bounce-back
    State<QString> upperBacking(QStringLiteral("ABC"));
    Binding<QString> upperBinding = Binding<QString>::make(
        [&]() { return upperBacking.get(); },
        [&](const QString& raw) { upperBacking.set(raw.toUpper()); },
        [&](QObject* o, auto fn, bool imm) { upperBacking.observe(o, std::move(fn), imm); });
    TextField* inpUpper = nullptr;
    ui::Input().bindText(upperBinding).ref(inpUpper).mount(win.contentItem());
    assert(inpA && inpB && inpUpper);
    assert(inpUpper->text() == QStringLiteral("ABC"));
    upperBinding.set(QStringLiteral("hello"));
    assert(inpUpper->text() == QStringLiteral("HELLO"));
  }

  // 7) UsageBarView & Progress NaN/clamp + hidden-window instant snap
  {
    QQuickWindow hiddenWin;
    State<double> ratio(0.4);
    UsageBar* ubar = nullptr;
    ProgressBar* pbar = nullptr;
    ui::UsageBar()
        .value(ratio, ui::Anim::easeOut(200))
        .ref(ubar)
        .mount(hiddenWin.contentItem());
    ui::ProgressBar()
        .fraction(ratio, ui::Anim::easeOut(200))
        .ref(pbar)
        .mount(hiddenWin.contentItem());

    assert(std::abs(ubar->value() - 0.4) < 0.001);
    assert(std::abs(pbar->fraction() - 0.4) < 0.001);

    // Hidden window snaps immediately (no stale animation) and clamps NaN / >1.0
    ratio.set(1.5);
    assert(std::abs(ubar->value() - 1.0) < 0.001);
    assert(std::abs(pbar->fraction() - 1.0) < 0.001);

    ratio.set(std::numeric_limits<double>::quiet_NaN());
    assert(std::abs(ubar->value() - 0.0) < 0.001);
    assert(std::abs(pbar->fraction() - 0.0) < 0.001);
  }

  // 8) All 10 new DeclarativeWidgets.hpp builders + new overloads (38/38 widget coverage)
  {
    QQuickWindow win;
    State<QString> activeSection(QStringLiteral("home"));
    State<QString> badgeText(QStringLiteral("3"));
    State<int> tabIdx(0);
    State<int> pageIdx(0);
    State<int> matchCur(1);
    State<int> matchTot(5);
    State<std::vector<int>> multiSel({0, 2});
    State<bool> bannerShown(true);
    State<std::vector<BreadcrumbBar::Crumb>> crumbs(
        {{QStringLiteral("root"), QStringLiteral("Root")},
         {QStringLiteral("docs"), QStringLiteral("Docs")}});

    ViewStack* vs = nullptr;
    Sidebar* sb = nullptr;
    OverlaySplitView* split = nullptr;
    TabBar* tb = nullptr;
    BreadcrumbBar* bc = nullptr;
    NavigationView* nav = nullptr;
    FormLayout* form = nullptr;
    SplitButton* sbtn = nullptr;
    Carousel* car = nullptr;
    SearchField* sf = nullptr;
    ToggleGroup* tg = nullptr;
    Banner* ban = nullptr;

    auto* root = ui::VStack()
                     .children(
                         ui::OverlaySplitView()
                             .ref(split)
                             .sidebar(
                                 ui::Sidebar()
                                     .ref(sb)
                                     .section(QStringLiteral("Main"))
                                     .item(QStringLiteral("home"), QStringLiteral("Home"), IconId::Home)
                                     .item(QStringLiteral("files"), QStringLiteral("Files"), IconId::Folder)
                                     .itemBadge(QStringLiteral("files"), badgeText)
                                     .bindSelectedId(activeSection))
                             .content(
                                 ui::ViewStack()
                                     .ref(vs)
                                     .page(QStringLiteral("home"), QStringLiteral("Home"),
                                           ui::Text(QStringLiteral("Home Page")))
                                     .page(QStringLiteral("files"), QStringLiteral("Files"),
                                           ui::Text(QStringLiteral("Files Page")))
                                     .bindCurrent(activeSection)),
                         ui::ViewSwitcher(vs),
                         ui::TabBar()
                             .ref(tb)
                             .tabs({{QStringLiteral("t0"), QStringLiteral("One")},
                                    {QStringLiteral("t1"), QStringLiteral("Two")}})
                             .bindActiveIndex(tabIdx),
                         ui::BreadcrumbBar(crumbs).ref(bc),
                         ui::NavigationView()
                             .ref(nav)
                             .push(QStringLiteral("root"), QStringLiteral("Root"),
                                   ui::Text(QStringLiteral("NavRoot"))),
                         ui::FormLayout()
                             .ref(form)
                             .section(QStringLiteral("Details"))
                             .row(QStringLiteral("Name"), ui::Input()),
                         ui::SplitButton(QStringLiteral("Save"))
                             .ref(sbtn)
                             .menuItems({MenuItem{QStringLiteral("Save As"), {}, IconId::None, false, false, true, false, {}}}),
                         ui::Carousel()
                             .ref(car)
                             .pages(ui::Text(QStringLiteral("Slide 1")),
                                    ui::Text(QStringLiteral("Slide 2")))
                             .bindIndex(pageIdx),
                         ui::SearchField(QStringLiteral("Find..."))
                             .ref(sf)
                             .matchCount(matchCur, matchTot),
                         ui::ToggleGroup()
                             .ref(tg)
                             .options({ToggleGroup::Option{QStringLiteral("a"), QStringLiteral("A")},
                                       ToggleGroup::Option{QStringLiteral("b"), QStringLiteral("B")},
                                       ToggleGroup::Option{QStringLiteral("c"), QStringLiteral("C")}})
                             .bindIndices(multiSel),
                         ui::Banner(QStringLiteral("Heads up"))
                             .ref(ban)
                             .bindRevealed(bannerShown))
                     .mount(win.contentItem());

    assert(root && sb && split && vs && tb && bc && nav && form && sbtn && car && sf && tg && ban);
    activeSection.set(QStringLiteral("files"));
    assert(vs->visibleChildName() == QStringLiteral("files"));
    tabIdx.set(1);
    assert(tb->activeIndex() == 1);
    pageIdx.set(1);
    assert(car->currentIndex() == 1);
    matchCur.set(3);
    matchTot.set(9);
    multiSel.set({1});
    assert(tg->selectedIndices() == std::vector<int>({1}));
    bannerShown.set(false);
    assert(!ban->isRevealed());
  }

  // 9) Clean exact-widget-name aliases via UI.hpp umbrella header
  {
    QQuickWindow win;
    State<bool> flag(true);
    State<double> pct(0.6);
    SwitchRow* sw = nullptr;
    Card* card = nullptr;
    ProgressBar* bar = nullptr;
    Spinner* spin = nullptr;
    Button* btn = nullptr;
    Label* lbl = nullptr;

    auto* box = ui::VStack()
                    .children(
                        ui::Card(QStringLiteral("Alias Check"))
                            .ref(card)
                            .body(ui::Label(QStringLiteral("Clean names")).ref(lbl)),
                        ui::SwitchRow(QStringLiteral("Enabled")).bindChecked(flag).ref(sw),
                        ui::ProgressBar(pct).ref(bar),
                        ui::Spinner(20.0).spinning(flag).ref(spin),
                        ui::Button(QStringLiteral("OK")).ref(btn))
                    .mount(win.contentItem());
    assert(box && sw && card && bar && spin && btn && lbl);
    assert(sw->isChecked());
    assert(std::abs(bar->fraction() - 0.6) < 0.001);
  }
}

void testErgonomicsFitContentMarginAndMotionTo() {
  QQuickWindow win;

  // 1) .fitContent() automatically shrink-wraps VStack and GlassBox as reactive text/visibility changes
  State<QString> labelText(QStringLiteral("Hi"));
  State<bool> extraVis(false);
  FlexItem* pill = nullptr;
  GlassContainer* glass =
      ui::GlassBox(Tokens::Radius::Card)
          .fitContent()
          .children(
              ui::VStack()
                  .padding(8.0, 12.0)
                  .spacing(4.0)
                  .fitContent()
                  .ref(pill)
                  .children(
                      ui::Text(labelText).font(13),
                      ui::Text(QStringLiteral("Extra Menu Row")).font(13).visible(extraVis)))
          .mount(win.contentItem());

  const QSizeF initial = glass->fitContentNow();
  assert(initial.width() > 24.0);
  assert(initial.height() > 16.0);
  assert(qFuzzyCompare(glass->width(), glass->implicitWidth()));
  assert(qFuzzyCompare(glass->height(), glass->implicitHeight()));
  assert(qFuzzyCompare(pill->width(), pill->implicitWidth()));

  // Changing reactive text widens both inner VStack and outer GlassBox automatically on relayout
  labelText.set(QStringLiteral("Much Longer Dynamic Context Menu Label"));
  glass->relayout(false);
  assert(glass->width() > initial.width() + 80.0);
  assert(qFuzzyCompare(glass->width(), glass->implicitWidth()));

  // Revealing a hidden child grows height automatically
  const qreal hBefore = glass->height();
  extraVis.set(true);
  glass->relayout(false);
  assert(glass->height() > hBefore + 10.0);

  // 2) Per-child .margin(...) + reactive visibility hides margin cleanly + .centerInParent()
  State<bool> showMargined(true);
  FlexItem* marginedInner = nullptr;
  FlexItem* col =
      ui::VStack()
          .padding(0)
          .spacing(0)
          .fitContent()
          .children(
              ui::Box().fixedSize(40, 20),
              ui::Box().fixedSize(40, 20).margin(10.0, 6.0).visible(showMargined).ref(marginedInner))
          .mount(win.contentItem());
  const QSizeF withMargin = col->fitContentNow();
  assert(qFuzzyCompare(withMargin.width(), 52.0));  // 40 + 6 + 6
  assert(qFuzzyCompare(withMargin.height(), 60.0)); // 20 + (20 + 10 + 10)
  assert(marginedInner != nullptr);

  showMargined.set(false);
  col->relayout(false);
  assert(qFuzzyCompare(col->width(), 40.0));
  assert(qFuzzyCompare(col->height(), 20.0));

  FlexItem* centered = nullptr;
  ZStackItem* zs = ui::ZStack()
                       .fixedSize(100, 80)
                       .children(ui::Box().fixedSize(20, 10).centerInParent().ref(centered))
                       .mount(win.contentItem());
  zs->relayout(true);
  assert(qFuzzyCompare(centered->x(), 40.0));
  assert(qFuzzyCompare(centered->y(), 35.0));

  // 3) Motion::to(...) / toOpacity / toScale / toX / toY + safe target destruction
  auto* animTarget = ui::Box().fixedSize(20, 20).opacity(0.2).pos(10, 20).mount(win.contentItem());
  bool customDone = false;
  Motion::toOpacity(animTarget, 1.0, 0);
  assert(qFuzzyCompare(animTarget->opacity(), 1.0));

  Motion::toScale(animTarget, 1.25, 0);
  assert(qFuzzyCompare(animTarget->scale(), 1.25));

  Motion::toX(animTarget, 45.0, 0);
  assert(qFuzzyCompare(animTarget->x(), 45.0));

  Motion::toY(animTarget, 75.0, 0);
  assert(qFuzzyCompare(animTarget->y(), 75.0));

  qreal lastCustom = -1.0;
  Motion::to(animTarget, "custom_tag", 0.0, 1.0, 0, QEasingCurve::OutQuad,
             [&](FlexItem* self, qreal v) {
               assert(self == animTarget);
               lastCustom = v;
             },
             [&]() { customDone = true; });
  assert(qFuzzyCompare(lastCustom, 1.0));
  assert(customDone);

  // Start an active animation then destroy target immediately — must not crash or UAF
  auto* ephemeral = ui::Box().fixedSize(10, 10).mount(win.contentItem());
  Motion::toOpacity(ephemeral, 0.0, 250);
  delete ephemeral;
  QCoreApplication::processEvents();

  // 4) Non-blur compositor fallback (offscreen has no lerp-blur-v1): solid opaque sidebar & glass fallback
  assert(!BackdropBlur::protocolAvailable());
  assert(sidebarGlassColor().alpha() == 255);
  assert(overlayPalette(true).fallbackBg.alpha() == 255);
  assert(overlayPalette(false).fallbackBg.alpha() == 255);
}

void testPopoverKitAndKeepAlive() {
  QQuickWindow win;
  win.resize(400, 600);

  // 1) ui::KeepAlive keeps stateful QQuickItem alive across repeated visibility toggles
  State<bool> visibleFlag(true);
  auto* stateful = new FlexItem(FlexDirection::Column);
  stateful->setFixedHeight(40.0);
  QPointer<FlexItem> safeStateful(stateful);
  FlexItem* keepBox = nullptr;
  ui::KeepAlive(visibleFlag, ui::Child(stateful)).ref(keepBox).mount(win.contentItem());
  assert(keepBox && safeStateful);
  assert(keepBox->isVisible());

  visibleFlag.set(false);
  QCoreApplication::processEvents();
  assert(safeStateful && !keepBox->isVisible());

  visibleFlag.set(true);
  QCoreApplication::processEvents();
  assert(safeStateful && keepBox->isVisible());

  // 2) ui::Show guards against returning an item queued for deferred disposal
  State<bool> showCond(true);
  auto* reused = new FlexItem(FlexDirection::Row);
  FlexItem* showHost = nullptr;
  ui::Show(showCond, [reused]() { return ui::Child(reused); }).ref(showHost).mount(win.contentItem());
  assert(showHost && showHost->isVisible());
  showCond.set(false); // queues `reused` for deleteLater()
  showCond.set(true);  // immediate flip before event loop: guard must reject `reused` safely
  assert(!showHost->isVisible());
  QCoreApplication::processEvents();

  // 3) Popover Glass primitives: SegmentedBar equal segments, Hairline, GlassWell, PopoverRow
  State<QString> activeTab(QStringLiteral("status"));
  State<int> filterIdx(0);
  State<bool> toggleVal(false);
  FlexItem* segTrack = nullptr;
  auto* panel = ui::VStack()
                    .width(360.0)
                    .children(
                        ui::SegmentedBar({
                            {QStringLiteral("status"), QStringLiteral("Status")},
                            {QStringLiteral("servers"), QStringLiteral("Servers")},
                            {QStringLiteral("settings"), QStringLiteral("Settings")},
                        })
                            .bindId(activeTab)
                            .ref(segTrack),
                        ui::Hairline(),
                        ui::GlassWell().height(80.0),
                        ui::PopoverSectionHeader(QStringLiteral("Protection")),
                        ui::SegmentedBar({
                            {QStringLiteral("all"), QStringLiteral("All")},
                            {QStringLiteral("fast"), QStringLiteral("Fast")},
                        })
                            .compact()
                            .bindIndex(filterIdx),
                        ui::PopoverRow(QStringLiteral("IPv6"), QStringLiteral("Route IPv6"),
                                       ui::Toggle().bindChecked(toggleVal)))
                    .mount(win.contentItem());
  panel->setSize(QSizeF(360.0, 320.0));
  panel->relayout(true);
  assert(segTrack && segTrack->width() >= 359.0);
  std::vector<FlexItem*> segKids;
  for (QQuickItem* k : segTrack->childItems()) {
    if (auto* f = qobject_cast<FlexItem*>(k)) segKids.push_back(f);
  }
  assert(segKids.size() == 3);
  assert(std::abs(segKids[0]->width() - segKids[1]->width()) <= 1.0);
  assert(std::abs(segKids[1]->width() - segKids[2]->width()) <= 1.0);
  assert(segKids[0]->width() > 110.0);
  activeTab.set(QStringLiteral("servers"));
  filterIdx.set(1);
}

} // namespace

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QGuiApplication app(argc, argv);
  testFlexHiddenAncestorAndAutoRelayout();
  testZStackAndGrid();
  testGlassContainerAutoGeometry();
  testReactiveStateBatchAndLifetime();
  testDeclarativeBindingsAndReconciler();
  testPublicPrimitivesQtGrade();
  testReactiveGraphAndDeclarativeFull();
  testPass2HardeningAndFullWidgets();
  testErgonomicsFitContentMarginAndMotionTo();
  testPopoverKitAndKeepAlive();
  std::cout << "tst_declarative: all assertions passed\n";
  return 0;
}
