// Offscreen tests for shell surfaces, controls and transitions.
#include "lerp/kit/Glass.hpp"
#include "lerp/kit/Glyphs.hpp"
#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Motion.hpp"
#include "lerp/kit/ShellControls.hpp"
#include "lerp/kit/ShellSurface.hpp"

#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegion>
#include <QScreen>
#include <QWheelEvent>
#include <QWindow>
#include <cassert>
#include <cmath>
#include <iostream>

using namespace lerp::kit;

namespace {

void testMotion() {
  using namespace motion;
  assert(clamp01(-1) == 0 && clamp01(2) == 1);
  assert(lerpVal(-2, 6, 0.25) == 0);
  assert(lerpRect({0, 2, 4, 6}, {2, 6, 8, 10}, 0.5) == QRectF(1, 4, 6, 8));
  assert(smoothstep(0, 2, 1) == 0.5);
  assert(smoothstep(3, 3, 2) == 0 && smoothstep(3, 3, 3) == 1);
  assert(outCubic(0.5) == 0.875 && outQuint(0.5) == 0.96875);
  assert(outExpo(0.5) == 0.96875 && outExpo(1) == 1);
  assert(dampedSpring(0) == 0 && dampedSpring(1) == 1);
  assert(dampedSpring(0.25, 0.3) > 1);
  assert(qFuzzyCompare(dampedSpring(0.5, 1, 2), 1 - 2 * std::exp(-1.0)));
  assert(expSmooth(2, 8, 0, 3) == 2);
  assert(qFuzzyCompare(expSmooth(expSmooth(0, 1, 0.01, 5), 1, 0.01, 5), expSmooth(0, 1, 0.02, 5)));

  SmoothScalar scalar;
  scalar.snap(2);
  scalar.target = 5;
  assert(scalar.step(0.01) && scalar.value > 2 && scalar.value < 5);
  assert(!scalar.step(0.01, true) && scalar.value == 5);
  scalar.target += scalar.epsilon / 2;
  assert(!scalar.step(0.01) && scalar.value == scalar.target);

  BounceTrack bounce;
  bounce.start(100, 2, 100, 10);
  assert(bounce.sample(99) == 0 && bounce.isActive());
  assert(bounce.sample(148) == 10);
  assert(qFuzzyCompare(bounce.sample(248), 6.8));
  assert(bounce.sample(300) == 0 && !bounce.isActive());
  bounce.start(0);
  bounce.stop();
  assert(bounce.sample(10) == 0);
}

void testTransitions() {
  OverlayTransition transition;
  int closed = 0;
  bool closing = false;
  transition.onStep = [&](qreal, bool direction) { closing = direction; };
  transition.onCloseFinished = [&] { ++closed; };
  transition.open(true);
  assert(transition.value() == 1 && !closing && !transition.isRunning());
  transition.snap(0.5);
  transition.close(false);
  assert(transition.isClosing() && transition.isRunning());
  transition.open(false);
  assert(!transition.isClosing() && transition.value() == 0.5 && closed == 0);
  transition.close(true);
  assert(closing && transition.value() == 0 && closed == 1 && !transition.isRunning());
  transition.setOpenTiming(0);
  transition.setCloseTiming(0);
  transition.open(false);
  transition.close(false);
  assert(closed == 2 && !transition.isRunning());

  Item item;
  StaggerChoreographer stagger;
  stagger.setRestScale(0.9);
  stagger.add({&item, 30, 50, 100, 10, true});
  {
    Item transient;
    stagger.add({&transient, 0, 0, 100, 10, false});
  }
  stagger.start(false);
  assert(stagger.isRunning() && item.opacity() == 0 && item.y() == 40);
  stagger.start(true);
  assert(!stagger.isRunning() && item.opacity() == 1 && item.y() == 30 && item.scale() == 0.9);
  stagger.clear();
  stagger.start(false);
  assert(!stagger.isRunning());
}

void testVisuals() {
  const auto accent = resolveColor(ColorRole::Success);
  const auto dark = overlayPalette(true, accent);
  const auto light = overlayPalette(false);
  assert(dark.dark && !light.dark && dark.accent == accent);
  assert(light.accent == Theme::instance().palette().accent);
  assert(dark.fg.lightness() > light.fg.lightness());
  assert(dark.fallbackBg.isValid() && light.fallbackBg.isValid());
  const auto& kinds = SystemGlyph::allKinds();
  assert(!kinds.isEmpty() && SystemGlyph::isKnownKind(QStringLiteral("wifi")));
  for (const auto& kind : kinds) assert(SystemGlyph::isKnownKind(kind));
  assert(!SystemGlyph::isKnownKind(QStringLiteral("unknown-test-glyph")));

  Item root;
  auto* glyph = ui::makeGlyph(&root, kinds.first(), 1, 2, Tokens::ControlSize::ToolbarIcon);
  assert(glyph->parentItem() == &root && glyph->width() == glyph->height());
  ImageItem image(&root);
  assert(!image.hasImage() && image.flags().testFlag(Item::ItemHasContents));
  QImage pixels(16, 8, QImage::Format_ARGB32_Premultiplied);
  pixels.fill(accent);
  ui::place(&image, 1, 2, 40, 40);
  image.setImage(pixels, true);
  image.setFillMode(ImageItem::FillMode::PreserveAspectFit);
  image.setCornerRadius(Tokens::Radius::Sm);
  image.setFillMode(ImageItem::FillMode::PreserveAspectCrop);
  assert(image.hasImage() && image.size() == QSizeF(40, 40));
  image.setImage({});
  assert(!image.hasImage());
}

void sendMouse(Item* item, QEvent::Type type, QPointF pos, Qt::MouseButton button = Qt::LeftButton) {
  QMouseEvent event(type, pos, pos, type == QEvent::MouseMove ? Qt::NoButton : button,
                    type == QEvent::MouseButtonRelease ? Qt::NoButton : button, Qt::NoModifier);
  QCoreApplication::sendEvent(item, &event);
}

void testInput() {
  Item root;
  auto* area = ui::makeHit(&root, 0, 0, 100, 100);
  int left = 0, right = 0, wheel = 0;
  area->onClick = [&] { ++left; };
  area->onRightClick = [&] { ++right; };
  area->onWheel = [&](int dy) { wheel += dy; };
  const QPointF pos(25, 10);
  QHoverEvent enter(QEvent::HoverEnter, pos, pos, QPointF());
  QCoreApplication::sendEvent(area, &enter);
  assert(area->isHovered());
  sendMouse(area, QEvent::MouseButtonPress, pos);
  sendMouse(area, QEvent::MouseButtonRelease, pos);
  sendMouse(area, QEvent::MouseButtonPress, pos, Qt::RightButton);
  sendMouse(area, QEvent::MouseButtonRelease, pos, Qt::RightButton);
  sendMouse(area, QEvent::MouseButtonPress, pos);
  sendMouse(area, QEvent::MouseButtonRelease, {-1, 0});
  assert(left == 1 && right == 1);
  QWheelEvent scroll(pos, pos, {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
  QCoreApplication::sendEvent(area, &scroll);
  assert(wheel == 120);

  DragArea drag(&root, &root);
  ui::place(&drag, 10, 10, 100, 100);
  drag.setThresholdPx(5);
  int starts = 0;
  drag.onDragStart = [&](QPointF ref, QPointF delta) {
    ++starts;
    assert(ref == QPointF(41, 20) && delta == QPointF(6, 0));
  };
  sendMouse(&drag, QEvent::MouseButtonPress, pos);
  sendMouse(&drag, QEvent::MouseMove, {30, 10});
  assert(starts == 0);
  sendMouse(&drag, QEvent::MouseMove, {31, 10});
  sendMouse(&drag, QEvent::MouseButtonRelease, {31, 10});
  assert(starts == 1);

  CapsuleSlider slider(CapsuleSlider::Style::CapsuleHorizontal);
  slider.setSize({100, Tokens::ControlSize::Sm});
  int changes = 0;
  QList<bool> dragging;
  slider.onChanged = [&](double) { ++changes; };
  slider.onDragChanged = [&](bool active) { dragging.append(active); };
  slider.setValue(-1);
  assert(slider.value() == 0 && changes == 0);
  sendMouse(&slider, QEvent::MouseButtonPress, pos);
  sendMouse(&slider, QEvent::MouseButtonRelease, pos);
  assert(slider.value() == 0.25 && changes == 1 && dragging == QList<bool>({true, false}));
  QCoreApplication::sendEvent(&slider, &scroll);
  assert(qFuzzyCompare(slider.value(), 0.29) && changes == 2);
  CapsuleSlider vertical(CapsuleSlider::Style::VerticalCapsule);
  vertical.setSize({Tokens::ControlSize::Md, 100});
  sendMouse(&vertical, QEvent::MouseButtonPress, pos);
  sendMouse(&vertical, QEvent::MouseButtonRelease, pos);
  assert(qFuzzyCompare(vertical.value(), 0.9));
}

void testLayerWindows() {
  LayerWindow window;
  window.resize(200, 100);
  assert(window.flags().testFlag(Qt::FramelessWindowHint) && window.color().alpha() == 0);
  assert(window.displayDpr() > 0 && window.currentScreenName() == window.screen()->name());
  LayerSurfaceConfig config;
  config.layerNamespace = QStringLiteral("lerp-test");
  window.setInputMaskRegion(QRegion(0, 0, 100, 50));
  window.setLayerConfig(config);
  window.show();
  assert(window.isVisible());
  window.setInputMaskRegion({});
  window.clearInputMaskRegion();
  window.hideAndTrim();
  assert(!window.isVisible());

  DismissLayer dismiss;
  assert(dismiss.surfaceType() == QSurface::RasterSurface);
  int outside = 0;
  QObject::connect(&dismiss, &DismissLayer::clickedOutside, [&] { ++outside; });
  dismiss.openOn(window.screen());
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&dismiss, &escape);
  assert(outside == 1 && !dismiss.isVisible());
  assert(!commitTransparentShmSurface(&dismiss));

  struct TestOverlay final : OverlayWindow {
    TestOverlay() : OverlayWindow(false) {
      m_transition->setCloseTiming(0);
      m_open = true;
      m_transition->open(true);
    }
  } overlay;
  int closed = 0;
  QObject::connect(&overlay, &OverlayWindow::closed, [&] { ++closed; });
  overlay.show();
  QKeyEvent closeOverlay(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&overlay, &closeOverlay);
  assert(closed == 1 && !overlay.isOpen() && !overlay.isVisible());
}

} // namespace

int main(int argc, char* argv[]) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  configureProcessDefaults();
  QGuiApplication app(argc, argv);

  installSharedRenderLoop(true);
  scheduleMemoryTrim(50);

  // 1. Null-window safety
  {
    LayerSurfaceConfig cfg;
    assert(!configureLayerSurface(nullptr, cfg));
    assert(!setWindowInputRegion(nullptr, QRegion()));
    assert(!clearWindowInputRegion(nullptr));
    assert(!commitTransparentShmSurface(nullptr));
    assert(!configureSessionLockSurface(nullptr, nullptr));
    assert(!isSessionLockActive());
    assert(!isSessionLocked());
    assert(!acquireSessionLock());
    assert(!unlockSessionLock());
  }

  // 2. Offscreen safe no-ops for layer-shell, session-lock & input region APIs
  {
    QQuickWindow win;
    win.resize(400, 64);

    LayerSurfaceConfig cfg;
    cfg.layerNamespace = QStringLiteral("lerp-dock");
    cfg.screenName = QStringLiteral("eDP-1");
    cfg.layer = LayerSurfaceConfig::Layer::Top;
    cfg.anchorTop = false;
    cfg.anchorBottom = true;
    cfg.anchorLeft = false;
    cfg.anchorRight = false;
    cfg.exclusiveZone = 0;
    cfg.marginBottom = 8;
    cfg.keyboard = LayerSurfaceConfig::KeyboardMode::None;
    cfg.explicitSize = QSize(400, 64);

    assert(!configureLayerSurface(&win, cfg));
    assert(!configureSessionLockSurface(&win, win.screen()));
    assert(!setWindowInputRegion(&win, QRegion(QRect(10, 10, 380, 44))));
    assert(!setWindowInputRegion(&win, QRegion()));
    assert(!clearWindowInputRegion(&win));
  }

  // 3. collectRenderLoopMetrics counts QQuickWindows, visible windows, and recursive QQuickItems
  {
    const RenderLoopMetrics baseline = collectRenderLoopMetrics();
    assert(baseline.windowCount == 0);
    assert(baseline.visibleWindowCount == 0);
    assert(baseline.totalQuickItems == 0);

    // Non-QQuickWindow top-level window must not be counted as a QQuickWindow.
    QWindow plainWin;
    plainWin.resize(100, 100);
    plainWin.create();
    const RenderLoopMetrics afterPlain = collectRenderLoopMetrics();
    assert(afterPlain.windowCount == 0);
    assert(afterPlain.visibleWindowCount == 0);
    assert(afterPlain.totalQuickItems == 0);

    QQuickWindow w1;
    w1.resize(300, 200);
    auto* parentItem = new QQuickItem(w1.contentItem());
    auto* childA = new QQuickItem(parentItem);
    auto* childB = new QQuickItem(parentItem);
    auto* grandChild = new QQuickItem(childA);
    Q_UNUSED(childB);
    Q_UNUSED(grandChild);

    QQuickWindow w2;
    w2.resize(200, 120);
    auto* w2Child = new QQuickItem(w2.contentItem());
    Q_UNUSED(w2Child);

    w1.show();
    const RenderLoopMetrics m1 = collectRenderLoopMetrics();
    assert(m1.windowCount == 2);
    assert(m1.visibleWindowCount == 1);
    // w1: contentItem (1) + parentItem + childA + childB + grandChild = 5
    // w2: contentItem (1) + w2Child = 2
    assert(m1.totalQuickItems == 7);

    w2.show();
    const RenderLoopMetrics m2 = collectRenderLoopMetrics();
    assert(m2.windowCount == 2);
    assert(m2.visibleWindowCount == 2);
    assert(m2.totalQuickItems == 7);

    w1.hide();
    const RenderLoopMetrics m3 = collectRenderLoopMetrics();
    assert(m3.windowCount == 2);
    assert(m3.visibleWindowCount == 1);
    assert(m3.totalQuickItems == 7);

    w2.hide();
  }

  testMotion();
  testTransitions();
  testVisuals();
  testInput();
  testLayerWindows();
  std::cout << "tst_shell_surface: all shell toolkit tests passed!\n";
  return 0;
}
