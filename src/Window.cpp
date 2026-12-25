// LerpKit Window Core: 8-Edge CSD Resize, Header Bar, WindowControls, LayerShell, Events & Runtime Pool.
#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Components.hpp"
#include "IpcUtil.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include "LayerShell.hpp"
#include "SharedRenderLoop.hpp"
#include "WaylandAppId.hpp"

#include <QCloseEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QSurfaceFormat>
#include <QWheelEvent>

#include <QtQuick/private/qquickevents_p_p.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace lerp::kit {

using detail::asCRect;

// Window (8-Edge CSD Resize, Lerp WindowControls, OverlayLayer, Wayland app_id)
Window::Window(const WindowConfig& cfg)
    : m_appId(cfg.appId)
    , m_windowRadius(cfg.windowRadius)
    , m_frameless(cfg.frameless)
    , m_showHeader(cfg.showHeader)
    , m_frameBgRole(cfg.frameBgRole)
    , m_layerShell(cfg.layerShell) {
  setTitle(cfg.title);
  resize(cfg.width, cfg.height);
  setMinimumSize(QSize(cfg.minWidth, cfg.minHeight));
  const QColor initBg = resolveColor(m_frameBgRole);
  const bool initOpaque = !cfg.layerShell.enabled && initBg.alpha() == 255;
  if (initOpaque) {
    QSurfaceFormat fmt = format();
    fmt.setAlphaBufferSize(0);
    setFormat(fmt);
  }
  setColor(initOpaque ? initBg : Qt::transparent);
  if (cfg.frameless) {
    setFlags(Qt::Window | Qt::FramelessWindowHint);
  }
  if (cfg.layerShell.enabled) {
    lerpos::runtime::LayerShellParams ls;
    ls.enabled = true;
    ls.layerNamespace = cfg.layerShell.layerNamespace;
    ls.screenName = cfg.layerShell.screenName;
    ls.layer = static_cast<int>(cfg.layerShell.layer);
    ls.anchorTop = cfg.layerShell.anchorTop;
    ls.anchorBottom = cfg.layerShell.anchorBottom;
    ls.anchorLeft = cfg.layerShell.anchorLeft;
    ls.anchorRight = cfg.layerShell.anchorRight;
    ls.exclusiveZone = cfg.layerShell.exclusiveZone;
    ls.marginTop = cfg.layerShell.marginTop;
    ls.marginBottom = cfg.layerShell.marginBottom;
    ls.marginLeft = cfg.layerShell.marginLeft;
    ls.marginRight = cfg.layerShell.marginRight;
    ls.keyboard = static_cast<int>(cfg.layerShell.keyboard);
    ls.explicitSize = cfg.layerShell.explicitSize;
    lerpos::runtime::applyLayerShell(this, ls);
  } else if (!cfg.appId.isEmpty()) {
    lerpos::runtime::bindWaylandAppId(this, cfg.appId);
    lerpos::runtime::applyWaylandAppIdNow(this, cfg.appId);
  }

  auto* bg = new detail::ContinuousRect(contentItem());
  bg->setRadius(0.0);
  bg->setZ(-20);
  m_frameBg = bg;

  m_rootCol = new FlexItem(FlexDirection::Column, contentItem());
  m_rootCol->setClip(true);

  m_showHeader = cfg.showHeader;
  m_showMinimize = cfg.showMinimize;
  m_showMaximize = cfg.showMaximize;

  // CSD Header Bar: 44px tall, 10px horizontal padding -> 24px circular controls sit exactly 10px from top & right (12+10=22px concentric!)
  m_headerBar = new FlexItem(FlexDirection::Row);
  m_headerBar->setPadding(0.0, 10.0);
  m_headerBar->setAlign(FlexAlign::Center);
  m_headerBar->setMinHeight(cfg.showHeader ? cfg.headerHeight : 0.0);
  m_headerBar->setSpacing(8.0);
  m_headerBar->setVisible(cfg.showHeader);

  if (cfg.showHeader) {
    auto* dragArea = new QQuickMouseArea(m_headerBar);
    dragArea->setZ(-1);
    connect(dragArea, &QQuickMouseArea::pressed, this, [this](QQuickMouseEvent*) {
      startSystemMove();
    });
    connect(dragArea, &QQuickMouseArea::doubleClicked, this, [this](QQuickMouseEvent*) {
      toggleMaximize();
    });
    m_headerDrag = dragArea;

    m_headerLeft = new FlexItem(FlexDirection::Row);
    m_headerLeft->setAlign(FlexAlign::Center);
    m_headerLeft->setSpacing(8.0);
    m_headerBar->addChild(m_headerLeft, 1.0);

    m_headerCenter = new FlexItem(FlexDirection::Row, m_headerBar);
    m_headerCenter->setAlign(FlexAlign::Center);
    m_headerCenter->setJustify(FlexJustify::Center);
    m_headerCenter->setSpacing(6.0);
    m_headerCenter->setZ(2);
    connect(m_headerCenter, &QQuickItem::implicitWidthChanged, this, &Window::positionHeaderCenter);
    connect(m_headerCenter, &QQuickItem::implicitHeightChanged, this, &Window::positionHeaderCenter);
    connect(m_headerBar, &QQuickItem::widthChanged, this, &Window::positionHeaderCenter);
    connect(m_headerBar, &QQuickItem::heightChanged, this, &Window::positionHeaderCenter);

    m_headerActions = new FlexItem(FlexDirection::Row);
    m_headerActions->setAlign(FlexAlign::Center);
    m_headerActions->setSpacing(6.0);
    m_headerBar->addChild(m_headerActions, 0.0);

    m_headerBar->addChild(createWindowControls(), 0.0);
  }

  m_rootCol->addChild(m_headerBar, 0.0);

  m_content = new FlexItem(FlexDirection::Column);
  m_content->setClip(true);
  m_rootCol->addChild(m_content, 1.0);

  // OverlayLayer (hosts ContextMenu, ComboBox popups, Popovers, Modal Dialogs)
  auto* scrim = new QQuickRectangle(contentItem());
  scrim->setZ(900);
  scrim->setVisible(false);
  m_overlayScrim = scrim;

  auto* catcher = new QQuickMouseArea(contentItem());
  catcher->setZ(901);
  catcher->setVisible(false);
  catcher->setAcceptedButtons(Qt::AllButtons);
  connect(catcher, &QQuickMouseArea::pressed, this, [this](QQuickMouseEvent*) { hideOverlay(); });
  m_overlayClickCatcher = catcher;

  // 2nd-tier PopupMenu catcher above OverlayLayer (ContextMenus / ComboBox dropdowns).
  auto* popupCatcher = new QQuickMouseArea(contentItem());
  popupCatcher->setZ(950);
  popupCatcher->setVisible(false);
  popupCatcher->setAcceptedButtons(Qt::AllButtons);
  connect(popupCatcher, &QQuickMouseArea::pressed, this, [this](QQuickMouseEvent*) { hidePopupMenu(); });
  m_popupClickCatcher = popupCatcher;

  connect(&Theme::instance(), &Theme::changed, this, &Window::syncChromeTheme);
  connect(this, &QWindow::visibilityChanged, this, [this](QWindow::Visibility) { syncChromeTheme(); });
  connect(this, &QWindow::activeChanged, this, [this]() {
    const qreal op = isActive() ? 1.0 : 0.58;
    detail::animateItemOpacity(m_headerLeft, "win_hdr_active", op, 140);
    detail::animateItemOpacity(m_headerCenter, "win_hdr_active", op, 140);
    detail::animateItemOpacity(m_headerActions, "win_hdr_active", op, 140);
  });
  syncChromeTheme();
  relayoutIfDirty(true);
}

void Window::finishModal(const QString& result) {
  m_hasModalResult = true;
  m_modalResult = result;
  emit modalFinished(result);
  close();
}

void Window::toggleMaximize() {
  if (visibility() == QWindow::Maximized) showNormal();
  else showMaximized();
}

void Window::attachDragArea(QQuickItem* target) {
  if (!target) return;
  if (target->property("_lerpDragAttached").toBool()) return;
  target->setProperty("_lerpDragAttached", true);
  auto* dragArea = new QQuickMouseArea(target);
  dragArea->setZ(-1);
  dragArea->setSize(QSizeF(target->width(), target->height()));
  connect(target, &QQuickItem::widthChanged, dragArea, [target, dragArea]() {
    dragArea->setWidth(target->width());
  });
  connect(target, &QQuickItem::heightChanged, dragArea, [target, dragArea]() {
    dragArea->setHeight(target->height());
  });
  connect(dragArea, &QQuickMouseArea::pressed, this, [this](QQuickMouseEvent*) {
    startSystemMove();
  });
  connect(dragArea, &QQuickMouseArea::doubleClicked, this, [this](QQuickMouseEvent*) {
    toggleMaximize();
  });
}

FlexItem* Window::createWindowControls() {
  auto* row = new FlexItem(FlexDirection::Row);
  row->setAlign(FlexAlign::Center);
  row->setSpacing(10.0);

  QPointer<Window> self(this);
  if (m_showMinimize) {
    row->addChild(makeWindowControlButton(IconId::Minimize, [self]() { if (self) self->showMinimized(); }), 0.0);
  }
  if (m_showMaximize) {
    row->addChild(makeWindowControlButton(IconId::Maximize, [self]() { if (self) self->toggleMaximize(); }), 0.0);
  }
  row->addChild(makeWindowControlButton(IconId::Close, [self]() { if (self) self->close(); }), 0.0);
  detail::watchWindowActive(row, [row](bool active) {
    detail::animateItemOpacity(row, "win_ctrl_active", active ? 1.0 : 0.45, 140);
  });
  return row;
}

void Window::syncChromeTheme() {
  auto* bg = asCRect(m_frameBg);
  const QColor bgCol = resolveColor(m_frameBgRole);
  const bool opaqueWin = !m_layerShell.enabled && bgCol.alpha() == 255;
  // Report opaque window clear color + explicit wl_surface opaque region so
  // hyprlerp skips Dual Kawase blur underneath opaque app bodies and occludes behind them.
  setColor(opaqueWin ? bgCol : Qt::transparent);
  lerpos::runtime::applyWaylandOpaqueRegion(this, opaqueWin);
  // Let the Wayland compositor (hyprlerp) own window corner rounding & single 1px border cleanly.
  bg->setVisible(!opaqueWin);
  bg->setRadius(0.0);
  bg->setColor(bgCol);
  bg->setBorderWidth(0.0);
}

void Window::closeEvent(QCloseEvent* ev) {
  if (m_closeHandler && !m_closeHandler()) {
    ev->ignore();
    return;
  }
  hideOverlay();
  QQuickWindow::closeEvent(ev);
  emit closed();
}

void Window::relayoutIfDirty(bool force) {
  const qreal w = width();
  const qreal h = height();
  m_frameBg->setSize(QSizeF(w, h));
  const bool rootSizeChanged =
      (!qFuzzyCompare(m_rootCol->width(), w) || !qFuzzyCompare(m_rootCol->height(), h));
  if (rootSizeChanged) {
    // Root FlexItem::geometryChange runs relayout(true) automatically on size change.
    m_rootCol->setSize(QSizeF(w, h));
  } else {
    m_rootCol->relayout(force);
  }
  if (m_headerDrag) {
    m_headerDrag->setSize(QSizeF(m_headerBar->width(), m_headerBar->height()));
  }
  positionHeaderCenter();
  if (m_overlayScrim && m_overlayScrim->isVisible()) {
    m_overlayScrim->setSize(QSizeF(w, h));
    m_overlayClickCatcher->setSize(QSizeF(w, h));
    if (m_overlayContent) {
      const qreal cx = std::clamp<qreal>(m_overlayContent->x(), 6.0, std::max<qreal>(6.0, w - m_overlayContent->width() - 6.0));
      const qreal cy = std::clamp<qreal>(m_overlayContent->y(), 6.0, std::max<qreal>(6.0, h - m_overlayContent->height() - 6.0));
      m_overlayContent->setPosition(QPointF(cx, cy));
      detail::syncWindowOverlayShadow(this, m_overlayContent);
    }
  }
  if (m_popupClickCatcher && m_popupClickCatcher->isVisible()) {
    m_popupClickCatcher->setSize(QSizeF(w, h));
    if (m_popupContent) {
      const qreal cx = std::clamp<qreal>(m_popupContent->x(), 6.0, std::max<qreal>(6.0, w - m_popupContent->width() - 6.0));
      const qreal cy = std::clamp<qreal>(m_popupContent->y(), 6.0, std::max<qreal>(6.0, h - m_popupContent->height() - 6.0));
      m_popupContent->setPosition(QPointF(cx, cy));
      detail::syncWindowPopupShadow(this, m_popupContent);
    }
  }
  if (m_toastItem) positionToast();
  syncChromeTheme();
}


void Window::setHeaderCenterLeftInset(qreal px) {
  m_headerCenterLeftInset = std::max<qreal>(0.0, px);
  positionHeaderCenter();
}

void Window::positionHeaderCenter() {
  if (!m_headerCenter || !m_headerBar || !m_showHeader) return;
  m_headerCenter->setVisible(true);
  m_headerCenter->relayout(true);
  const qreal cw = m_headerCenter->implicitWidth();
  const qreal ch = m_headerCenter->implicitHeight();
  if (cw <= 0.0 || ch <= 0.0) {
    m_headerCenter->setVisible(false);
    return;
  }
  const qreal barW = m_headerBar->width();
  const qreal barH = m_headerBar->height();
  const qreal dpr = effectiveDevicePixelRatio();
  const auto snap = [dpr](qreal v) { return (dpr > 0.0) ? (std::round(v * dpr) / dpr) : std::round(v); };

  // Optical center between m_headerCenterLeftInset (0 or docked sidebar width) and barW,
  // clamped cleanly between m_headerLeft and m_headerActions so long subtitles elide instead of overlapping.
  const qreal minX = std::max<qreal>(12.0, m_headerLeft ? (m_headerLeft->x() + m_headerLeft->implicitWidth() + 12.0) : 12.0);
  const qreal rightEdge = m_headerActions ? (m_headerActions->x() - 12.0) : (barW - 12.0);
  const qreal availW = std::max<qreal>(0.0, rightEdge - minX);
  const qreal targetW = std::min(cw, availW);
  const qreal idealX = m_headerCenterLeftInset + (barW - m_headerCenterLeftInset - targetW) * 0.5;
  const qreal maxX = std::max<qreal>(minX, rightEdge - targetW);
  const qreal finalX = snap(std::clamp(idealX, minX, maxX));
  const qreal finalY = snap((barH - ch) * 0.5);
  m_headerCenter->setPosition(QPointF(finalX, finalY));
  m_headerCenter->setSize(QSizeF(snap(targetW), snap(ch)));
  m_headerCenter->relayout(true);
}


void Window::addShortcut(const QKeySequence& seq, std::function<void()> cb) {
  if (seq.isEmpty()) return;
  m_shortcuts.push_back(ShortcutEntry{seq[0], std::move(cb)});
}

bool Window::isTextInputFocused() const {
  return qobject_cast<QQuickTextInput*>(activeFocusItem()) != nullptr;
}

TextField* Window::focusedTextField() const {
  QQuickItem* cur = activeFocusItem();
  while (cur) {
    if (auto* tf = qobject_cast<TextField*>(cur)) return tf;
    cur = cur->parentItem();
  }
  return nullptr;
}

void Window::resizeEvent(QResizeEvent* ev) {
  QQuickWindow::resizeEvent(ev);
  relayoutIfDirty(true);
}

void Window::setLayerShell(const LayerShellConfig& cfg) {
  m_layerShell = cfg;
  if (cfg.enabled) {
    if (cfg.explicitSize.isValid() && !(cfg.anchorLeft && cfg.anchorRight) && !(cfg.anchorTop && cfg.anchorBottom)) {
      resize(cfg.explicitSize);
    }
    lerpos::runtime::LayerShellParams ls;
    ls.enabled = true;
    ls.layerNamespace = cfg.layerNamespace;
    ls.screenName = cfg.screenName;
    ls.layer = static_cast<int>(cfg.layer);
    ls.anchorTop = cfg.anchorTop;
    ls.anchorBottom = cfg.anchorBottom;
    ls.anchorLeft = cfg.anchorLeft;
    ls.anchorRight = cfg.anchorRight;
    ls.exclusiveZone = cfg.exclusiveZone;
    ls.marginTop = cfg.marginTop;
    ls.marginBottom = cfg.marginBottom;
    ls.marginLeft = cfg.marginLeft;
    ls.marginRight = cfg.marginRight;
    ls.keyboard = static_cast<int>(cfg.keyboard);
    ls.explicitSize = cfg.explicitSize;
    lerpos::runtime::applyLayerShell(this, ls);
  }
}

Qt::Edges Window::resizeEdgesAt(const QPointF& pos) const noexcept {
  if (!m_frameless || m_layerShell.enabled || visibility() == QWindow::Maximized || visibility() == QWindow::FullScreen) return {};
  constexpr qreal m = 6.0;
  Qt::Edges e;
  if (pos.x() <= m) e |= Qt::LeftEdge;
  else if (pos.x() >= width() - m) e |= Qt::RightEdge;
  if (pos.y() <= m) e |= Qt::TopEdge;
  else if (pos.y() >= height() - m) e |= Qt::BottomEdge;
  return e;
}

void Window::mouseMoveEvent(QMouseEvent* ev) {
  if (m_frameless && ev->buttons() == Qt::NoButton) {
    const Qt::Edges e = resizeEdgesAt(ev->position());
    if ((e == (Qt::LeftEdge | Qt::TopEdge)) || (e == (Qt::RightEdge | Qt::BottomEdge))) {
      setCursor(Qt::SizeFDiagCursor);
      m_resizeCursorActive = true;
    } else if ((e == (Qt::RightEdge | Qt::TopEdge)) || (e == (Qt::LeftEdge | Qt::BottomEdge))) {
      setCursor(Qt::SizeBDiagCursor);
      m_resizeCursorActive = true;
    } else if (e & (Qt::LeftEdge | Qt::RightEdge)) {
      setCursor(Qt::SizeHorCursor);
      m_resizeCursorActive = true;
    } else if (e & (Qt::TopEdge | Qt::BottomEdge)) {
      setCursor(Qt::SizeVerCursor);
      m_resizeCursorActive = true;
    } else if (m_resizeCursorActive) {
      unsetCursor();
      m_resizeCursorActive = false;
    }
  }
  QQuickWindow::mouseMoveEvent(ev);
}

void Window::mousePressEvent(QMouseEvent* ev) {
  if (m_frameless && ev->button() == Qt::LeftButton) {
    const Qt::Edges e = resizeEdgesAt(ev->position());
    if (e != Qt::Edges{}) {
      startSystemResize(e);
      ev->accept();
      return;
    }
  }
  QQuickWindow::mousePressEvent(ev);
}

bool Window::event(QEvent* ev) {
  if (ev && ev->type() == QEvent::Wheel && m_wheelHandler && !m_popupContent && !m_overlayContent) {
    auto* we = static_cast<QWheelEvent*>(ev);
    const Qt::KeyboardModifiers mods =
        we->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier);
    if (m_wheelHandler(we->angleDelta(), mods, we->position())) {
      we->accept();
      return true;
    }
  }
  return QQuickWindow::event(ev);
}

void Window::keyPressEvent(QKeyEvent* ev) {
  const Qt::KeyboardModifiers mods = ev->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier);

  // Give focused TextField's custom key handler first shot (e.g. Escape out of Save field,
  // Down/Escape from search box, Tab path completion, F2 stem toggle inside Rename modal).
  if (TextField* tf = focusedTextField()) {
    if (tf->dispatchKeyPress(ev->key(), mods)) {
      ev->accept();
      return;
    }
  }

  if (ev->key() == Qt::Key_Escape) {
    if (m_popupContent) {
      hidePopupMenu();
      ev->accept();
      return;
    }
    if (m_overlayContent) {
      hideOverlay();
      ev->accept();
      return;
    }
  }
  // Never let underlying app shortcuts or key handlers fire behind an open popup or modal overlay.
  if (m_popupContent) {
    ev->accept();
    return;
  }
  if (m_overlayContent) {
    QQuickWindow::keyPressEvent(ev);
    return;
  }
  const QKeyCombination pressed(mods, static_cast<Qt::Key>(ev->key()));
  const bool textFocused = isTextInputFocused();
  const bool isTextEditShortcut = textFocused && (mods == Qt::ControlModifier) &&
      (ev->key() == Qt::Key_C || ev->key() == Qt::Key_V || ev->key() == Qt::Key_X ||
       ev->key() == Qt::Key_A || ev->key() == Qt::Key_Z || ev->key() == Qt::Key_Y);
  const bool isGlobalMod = (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0
      || ev->key() == Qt::Key_Escape
      || (ev->key() >= Qt::Key_F1 && ev->key() <= Qt::Key_F12);

  // Global modifier / Escape / Function-key shortcuts fire first unless it's a TextField edit chord.
  if (!isTextEditShortcut && (isGlobalMod || !textFocused)) {
    for (const ShortcutEntry& sc : m_shortcuts) {
      if (sc.combo == pressed) {
        if (sc.cb) sc.cb();
        ev->accept();
        return;
      }
    }
  }

  // Deliver normal typing keys to focused TextField first so we never steal search input.
  QQuickWindow::keyPressEvent(ev);
  if (ev->isAccepted()) return;

  if (!textFocused && m_keyHandler && m_keyHandler(ev->key(), ev->modifiers(), ev->text())) {
    ev->accept();
  }
}

void Window::keyReleaseEvent(QKeyEvent* ev) {
  if (!m_popupContent && !m_overlayContent && !isTextInputFocused() && m_keyReleaseHandler) {
    if (m_keyReleaseHandler(ev->key(), ev->modifiers())) {
      ev->accept();
      return;
    }
  }
  QQuickWindow::keyReleaseEvent(ev);
}

// Runtime Helpers (SharedRhiRenderLoop QRhi prewarm)
void configureProcessDefaults() {
  // Exact fractional HiDPI pass-through (1.25x / 1.5x / 1.75x).
  // LerpKit primitives (ContinuousRect 1px AA feather, DropShadowItem Gaussian SDF,
  // LiquidGlass shader, grayscale FreeType hinted text, 1:1 pixel-snapped Icons)
  // anti-alias without full-window hardware MSAA.
  QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
      Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
  // Grayscale vertical-hinted FreeType rendering matches GTK4/Pango crispness
  // across fractional HiDPI scales without RGB subpixel fringing on dark surfaces.
  QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

  QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
  if (const int msaa = qEnvironmentVariableIntValue("LERPKIT_MSAA"); msaa > 0) {
    fmt.setSamples(msaa);
  }
  if (fmt.alphaBufferSize() < 8) fmt.setAlphaBufferSize(8);
  QSurfaceFormat::setDefaultFormat(fmt);

  if (!qEnvironmentVariableIsSet("QSG_ATLAS_WIDTH")) qputenv("QSG_ATLAS_WIDTH", "2048");
  if (!qEnvironmentVariableIsSet("QSG_ATLAS_HEIGHT")) qputenv("QSG_ATLAS_HEIGHT", "2048");
}

void installAndPrewarmSharedRhi() {
  auto* loop = lerpos::runtime::installSharedRenderLoop(/*shareRenderContext=*/true);
  {
    QFont appFont = QGuiApplication::font();
    appFont.setFamily(Theme::instance().fontFamily());
    Theme::configureUiFont(appFont);
    QGuiApplication::setFont(appFont);

    volatile int h1 = QFontMetrics(Theme::instance().uiFont(Tokens::Type::Body)).height();
    volatile int h2 = QFontMetrics(Theme::instance().monoFont(Tokens::Type::Label)).height();
    Q_UNUSED(h1);
    Q_UNUSED(h2);
  }
  if (loop) {
    loop->prewarmRhi();
  }
}

bool tryLaunchViaPool(const char* appName, int argc, char* argv[]) {
  if (!appName || !*appName) return false;
  if (const char* force = std::getenv("LERPKIT_STANDALONE"); force && force[0] == '1') {
    return false;
  }
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && (std::strcmp(argv[i], "--standalone") == 0 || std::strcmp(argv[i], "-s") == 0)) {
      return false;
    }
  }

  const std::string sockPath = ipc::poolSocketPath();
  if (sockPath.size() >= sizeof(sockaddr_un::sun_path)) return false;

  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;
  timeval tv{};
  tv.tv_sec = 2;
  ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::strncpy(addr.sun_path, sockPath.c_str(), sizeof(addr.sun_path) - 1);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    ::close(fd);
    return false;
  }

  // Security: field 0 is strict appName (never a filesystem plugin path); optional CLI args follow after '\t'.
  std::string payload(appName);
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) continue;
    payload.push_back('\t');
    for (const char* p = argv[i]; *p && payload.size() < 4000; ++p) {
      if (*p != '\t' && *p != '\n' && *p != '\r') payload.push_back(*p);
    }
  }
  payload.push_back('\n');
  if (!ipc::sendAll(fd, payload)) {
    ::close(fd);
    return false;
  }
  const std::string resp = ipc::recvLine(fd, 256);
  ::close(fd);
  return resp.rfind("OK", 0) == 0;
}


} // namespace lerp::kit
