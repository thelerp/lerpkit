#include "LayerShell.hpp"

#include <QEvent>
#include <QGuiApplication>
#include <QObject>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QScreen>
#include <QVariant>
#include <QWindow>

#if defined(LERP_HAS_QT_WAYLAND_PRIVATE)
#include <cmath>
#include <cstdint>
// libstdc++'s C++20+ <math.h> wrapper injects `using std::lerp;` into the global
// namespace, colliding with `namespace lerp`. `<wayland-util.h>` includes `<math.h>`
// solely for `round()`; `<cmath>` is already included above.
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_MATH_H)
#define _GLIBCXX_MATH_H 1
using std::round;
#endif
#include <sys/mman.h>
#include <unistd.h>
#include <QtCore/qcoreapplication.h>
#include <QtGui/qscreen_platform.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#if __has_include(<QtWaylandClient/private/qwaylandviewport_p.h>) && \
    __has_include(<QtWaylandClient/private/wayland-viewporter-client-protocol.h>)
#define LERP_HAS_QT_WAYLAND_VIEWPORT 1
#include <QtWaylandClient/private/qwaylandviewport_p.h>
#include <QtWaylandClient/private/wayland-viewporter-client-protocol.h>
#endif
#include <wayland-client.h>
#endif

#if defined(LERP_HAS_LAYER_SHELL)
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include "qwayland-wlr-layer-shell-unstable-v1.h"

#include <algorithm>
#include <any>
#endif

namespace lerp::kit::runtime {

#if defined(LERP_HAS_QT_WAYLAND_PRIVATE)

namespace {

bool isWaylandPlatform() {
  return QGuiApplication::instance() != nullptr &&
         QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
}

class InputRegionBridge final : public QObject {
public:
  explicit InputRegionBridge(QWindow* win)
      : QObject(win)
      , m_window(win) {
    if (win) {
      win->installEventFilter(this);
      if (auto* qw = qobject_cast<QQuickWindow*>(win)) {
        m_isQuickWindow = true;
        QObject::connect(qw, &QQuickWindow::frameSwapped, this, [this]() {
          m_hasCommittedFrame = true;
        });
      }
      connectWaylandWindow();
    }
  }

  bool hasCustomRegion = false;
  QRegion region;

  void connectWaylandWindow() {
    if (!m_window || !m_window->handle()) return;
    auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(m_window->handle());
    if (!ww || m_connectedHandle == ww) return;
    m_connectedHandle = ww;
    QObject::connect(
        ww, &QtWaylandClient::QWaylandWindow::wlSurfaceCreated, this,
        [this]() {
          if (hasCustomRegion) {
            applyNow(/*commitIfReady=*/true);
          }
        },
        Qt::QueuedConnection);
    QObject::connect(ww, &QtWaylandClient::QWaylandWindow::wlSurfaceDestroyed, this, [this]() {
      m_hasCommittedFrame = false;
    });
  }

  bool applyNow(bool commitIfReady) {
    if (!m_window || !m_window->handle()) return false;
    auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(m_window->handle());
    if (!ww) return false;
    connectWaylandWindow();

    wl_surface* surf = ww->wlSurface();
    auto* disp = ww->display();
    wl_compositor* comp = (disp && disp->compositor()) ? disp->compositor()->object() : nullptr;
    if (!surf || !comp) return false;

    if (hasCustomRegion) {
      wl_region* reg = wl_compositor_create_region(comp);
      if (!reg) return false;
      for (const QRect& r : region) {
        if (r.width() > 0 && r.height() > 0) {
          wl_region_add(reg, r.x(), r.y(), r.width(), r.height());
        }
      }
      wl_surface_set_input_region(surf, reg);
      wl_region_destroy(reg);
    } else {
      wl_surface_set_input_region(surf, nullptr);
    }

    const bool readyToCommit = ww->isExposed() && (!m_isQuickWindow || m_hasCommittedFrame);
    if (commitIfReady && readyToCommit) {
      wl_surface_commit(surf);
    }
    return true;
  }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == m_window) {
      switch (event->type()) {
        case QEvent::PlatformSurface: {
          auto* pse = static_cast<QPlatformSurfaceEvent*>(event);
          if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
            m_hasCommittedFrame = false;
            connectWaylandWindow();
          } else if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            m_hasCommittedFrame = false;
            m_connectedHandle = nullptr;
          }
          break;
        }
        case QEvent::Hide:
          m_hasCommittedFrame = false;
          break;
        case QEvent::Show:
          connectWaylandWindow();
          if (hasCustomRegion) applyNow(/*commitIfReady=*/false);
          break;
        case QEvent::Expose:
          if (hasCustomRegion) applyNow(/*commitIfReady=*/false);
          break;
        case QEvent::Resize:
          if (hasCustomRegion) applyNow(/*commitIfReady=*/true);
          break;
        default:
          break;
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  QWindow* m_window = nullptr;
  QPointer<QObject> m_connectedHandle;
  bool m_isQuickWindow = false;
  bool m_hasCommittedFrame = false;
};

[[maybe_unused]] void reapplyWindowInputRegion(QWindow* window, bool commitIfReady) {
  if (!window) return;
  if (auto* bridge = window->property("_inputRegionBridge").value<InputRegionBridge*>()) {
    if (bridge->hasCustomRegion) {
      bridge->applyNow(commitIfReady);
    }
  }
}

} // namespace

bool applyWindowInputRegion(QWindow* window, const QRegion& region) {
  if (!window || !isWaylandPlatform()) return false;
  auto* bridge = window->property("_inputRegionBridge").value<InputRegionBridge*>();
  if (!bridge) {
    bridge = new InputRegionBridge(window);
    window->setProperty("_inputRegionBridge", QVariant::fromValue(bridge));
  }
  bridge->hasCustomRegion = true;
  bridge->region = region;
  bridge->applyNow(/*commitIfReady=*/true);
  return true;
}

bool clearWindowInputRegion(QWindow* window) {
  if (!window || !isWaylandPlatform()) return false;
  auto* bridge = window->property("_inputRegionBridge").value<InputRegionBridge*>();
  if (bridge) {
    bridge->hasCustomRegion = false;
    bridge->region = {};
    bridge->applyNow(/*commitIfReady=*/true);
    return true;
  }
  if (auto* handle = window->handle()) {
    if (auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(handle)) {
      if (wl_surface* surf = ww->wlSurface()) {
        wl_surface_set_input_region(surf, nullptr);
        if (ww->isExposed() && !qobject_cast<QQuickWindow*>(window)) {
          wl_surface_commit(surf);
        }
      }
    }
  }
  return true;
}

::wl_surface* waylandSurfaceForWindow(QWindow* window) {
  if (!window || !window->handle() || !isWaylandPlatform()) return nullptr;
  auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(window->handle());
  return ww ? ww->wlSurface() : nullptr;
}

namespace {

// Process-wide 1x1 fully transparent ARGB8888 wl_shm buffer (4 bytes RAM, 0 bytes VRAM).
class SharedTransparentShmBuffer {
public:
  static SharedTransparentShmBuffer& instance() {
    static SharedTransparentShmBuffer s;
    return s;
  }

  ::wl_buffer* ensure(QtWaylandClient::QWaylandDisplay* disp) {
    if (!disp || !disp->shm() || !disp->wl_display()) return nullptr;
    ::wl_display* wlDisp = disp->wl_display();
    if (m_buffer && m_display == wlDisp) return m_buffer;
    reset();

    ::wl_shm* shm = disp->shm()->object();
    if (!shm) return nullptr;

    const int fd = ::memfd_create("lerp-1x1-shm", MFD_CLOEXEC);
    if (fd < 0) return nullptr;
    const std::uint32_t zeroPixel = 0u;
    if (::ftruncate(fd, 4) != 0 || ::write(fd, &zeroPixel, 4) != 4) {
      ::close(fd);
      return nullptr;
    }
    m_pool = wl_shm_create_pool(shm, fd, 4);
    ::close(fd);
    if (!m_pool) return nullptr;

    m_buffer = wl_shm_pool_create_buffer(m_pool, 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
    if (!m_buffer) {
      reset();
      return nullptr;
    }
    m_display = wlDisp;
    if (!m_postRoutineAdded) {
      m_postRoutineAdded = true;
      qAddPostRoutine([]() { SharedTransparentShmBuffer::instance().reset(); });
    }
    return m_buffer;
  }

  void reset() {
    if (m_buffer) {
      wl_buffer_destroy(m_buffer);
      m_buffer = nullptr;
    }
    if (m_pool) {
      wl_shm_pool_destroy(m_pool);
      m_pool = nullptr;
    }
    m_display = nullptr;
  }

private:
  ::wl_display* m_display = nullptr;
  ::wl_shm_pool* m_pool = nullptr;
  ::wl_buffer* m_buffer = nullptr;
  bool m_postRoutineAdded = false;
};

#if defined(LERP_HAS_QT_WAYLAND_VIEWPORT)
struct WaylandViewportAccessor : QtWaylandClient::QWaylandWindow {
  static ::wp_viewport* existingViewport(QtWaylandClient::QWaylandWindow* ww) noexcept {
    if constexpr (requires(WaylandViewportAccessor& a) { a.mViewport; }) {
      if (const auto& vp = ww->*(&WaylandViewportAccessor::mViewport)) {
        return vp->object();
      }
    }
    return nullptr;
  }
};

class TransparentShmViewportBridge final : public QObject {
public:
  explicit TransparentShmViewportBridge(QWindow* win)
      : QObject(win)
      , m_window(win) {
    if (win) win->installEventFilter(this);
  }

  ~TransparentShmViewportBridge() override {
    destroyOwnedViewport();
  }

  ::wp_viewport* ensureViewport(QtWaylandClient::QWaylandWindow* ww, ::wl_surface* surf) {
    if (!ww || !surf) return nullptr;
    if (::wp_viewport* qtVp = WaylandViewportAccessor::existingViewport(ww)) {
      destroyOwnedViewport();
      return qtVp;
    }
    if (m_ownedViewport && m_boundSurface == surf) {
      return m_ownedViewport;
    }
    destroyOwnedViewport();
    auto* disp = ww->display();
    if (!disp || !disp->viewporter() || !disp->viewporter()->isInitialized()) return nullptr;
    m_ownedViewport = disp->viewporter()->get_viewport(surf);
    if (m_ownedViewport) {
      m_boundSurface = surf;
      connectHandle(ww);
    }
    return m_ownedViewport;
  }

  void destroyOwnedViewport() {
    if (m_ownedViewport) {
      wp_viewport_destroy(m_ownedViewport);
      m_ownedViewport = nullptr;
    }
    m_boundSurface = nullptr;
  }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == m_window && event->type() == QEvent::PlatformSurface) {
      const auto* pse = static_cast<QPlatformSurfaceEvent*>(event);
      if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        destroyOwnedViewport();
        m_connectedHandle = nullptr;
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  void connectHandle(QtWaylandClient::QWaylandWindow* ww) {
    if (!ww || m_connectedHandle == ww) return;
    m_connectedHandle = ww;
    QObject::connect(ww, &QtWaylandClient::QWaylandWindow::wlSurfaceDestroyed, this,
                     [this]() { destroyOwnedViewport(); });
  }

  QWindow* m_window = nullptr;
  QPointer<QObject> m_connectedHandle;
  ::wl_surface* m_boundSurface = nullptr;
  ::wp_viewport* m_ownedViewport = nullptr;
};
#endif

} // namespace

bool commitTransparentShmSurface(QWindow* window) {
  if (!window || !window->handle() || !isWaylandPlatform()) return false;
  auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(window->handle());
  if (!ww || ww->windowType() != QtWaylandClient::QWaylandWindow::Shm) return false;

  ::wl_surface* surf = ww->wlSurface();
  auto* disp = ww->display();
  if (!surf || !disp) return false;

  ::wl_buffer* buf = SharedTransparentShmBuffer::instance().ensure(disp);
  if (!buf) return false;

  const int w = std::max(1, window->width());
  const int h = std::max(1, window->height());
  wl_surface_set_opaque_region(surf, nullptr);
  wl_surface_set_buffer_scale(surf, 1);

#if defined(LERP_HAS_QT_WAYLAND_VIEWPORT)
  auto* bridge = window->property("_transparentShmViewportBridge").value<TransparentShmViewportBridge*>();
  if (!bridge) {
    bridge = new TransparentShmViewportBridge(window);
    window->setProperty("_transparentShmViewportBridge", QVariant::fromValue(bridge));
  }
  if (::wp_viewport* vp = bridge->ensureViewport(ww, surf)) {
    wp_viewport_set_source(vp, wl_fixed_from_int(-1), wl_fixed_from_int(-1),
                           wl_fixed_from_int(-1), wl_fixed_from_int(-1));
    wp_viewport_set_destination(vp, w, h);
  }
#endif

  wl_surface_attach(surf, buf, 0, 0);
  if (wl_proxy_get_version(reinterpret_cast<wl_proxy*>(surf)) >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION) {
    wl_surface_damage_buffer(surf, 0, 0, 1, 1);
  } else {
    wl_surface_damage(surf, 0, 0, w, h);
  }
  wl_surface_commit(surf);
  return true;
}

#else

bool applyWindowInputRegion(QWindow*, const QRegion&) { return false; }
bool clearWindowInputRegion(QWindow*) { return false; }
::wl_surface* waylandSurfaceForWindow(QWindow*) { return nullptr; }
bool commitTransparentShmSurface(QWindow*) { return false; }

#endif

#if defined(LERP_HAS_LAYER_SHELL)

namespace {

QtWayland::zwlr_layer_shell_v1::layer toWaylandLayer(LayerSurfaceConfig::Layer plane) noexcept {
  switch (plane) {
    case LayerSurfaceConfig::Layer::Background: return QtWayland::zwlr_layer_shell_v1::layer_background;
    case LayerSurfaceConfig::Layer::Bottom:     return QtWayland::zwlr_layer_shell_v1::layer_bottom;
    case LayerSurfaceConfig::Layer::Top:        return QtWayland::zwlr_layer_shell_v1::layer_top;
    case LayerSurfaceConfig::Layer::Overlay:    return QtWayland::zwlr_layer_shell_v1::layer_overlay;
  }
  return QtWayland::zwlr_layer_shell_v1::layer_overlay;
}

quint32 toWaylandAnchors(const LayerSurfaceConfig& s) noexcept {
  quint32 a = 0;
  if (s.anchorTop)    a |= QtWayland::zwlr_layer_surface_v1::anchor_top;
  if (s.anchorBottom) a |= QtWayland::zwlr_layer_surface_v1::anchor_bottom;
  if (s.anchorLeft)   a |= QtWayland::zwlr_layer_surface_v1::anchor_left;
  if (s.anchorRight)  a |= QtWayland::zwlr_layer_surface_v1::anchor_right;
  return a;
}

QtWayland::zwlr_layer_surface_v1::keyboard_interactivity toWaylandKeyboard(LayerSurfaceConfig::KeyboardMode k) noexcept {
  switch (k) {
    case LayerSurfaceConfig::KeyboardMode::None:      return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_none;
    case LayerSurfaceConfig::KeyboardMode::Exclusive: return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_exclusive;
    case LayerSurfaceConfig::KeyboardMode::OnDemand:  return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_on_demand;
  }
  return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_none;
}

QSize computeLayerSize(const LayerSurfaceConfig& s, const QWindow* win) noexcept {
  const bool horizStretch = s.anchorLeft && s.anchorRight;
  const bool vertStretch = s.anchorTop && s.anchorBottom;
  const int fallbackW = (s.explicitSize.width() > 0) ? s.explicitSize.width() : std::max(1, win ? win->width() : 1);
  const int fallbackH = (s.explicitSize.height() > 0) ? s.explicitSize.height() : std::max(1, win ? win->height() : 1);
  return QSize(horizStretch ? 0 : fallbackW, vertStretch ? 0 : fallbackH);
}

QScreen* findScreenByName(const QString& name) {
  if (name.isEmpty()) return nullptr;
  for (QScreen* scr : QGuiApplication::screens()) {
    if (scr && scr->name() == name) return scr;
  }
  return nullptr;
}

wl_output* resolveWaylandOutput(QWindow* qwin, const QString& screenName) {
  QScreen* screen = findScreenByName(screenName);
  if (screen && qwin && qwin->screen() != screen) {
    qwin->setScreen(screen);
  }
  if (!screen && qwin) {
    screen = qwin->screen();
  }
  if (!screen) return nullptr;

  if (auto* platformScreen = screen->handle(); platformScreen && platformScreen->isPlaceholder()) {
    return nullptr;
  }
  if (auto* native = screen->nativeInterface<QNativeInterface::QWaylandScreen>()) {
    if (wl_output* out = native->output()) {
      return out;
    }
  }
  if (auto* ws = dynamic_cast<QtWaylandClient::QWaylandScreen*>(screen->handle())) {
    if (!ws->isPlaceholder()) {
      return ws->output();
    }
  }
  return nullptr;
}

class LayerSurface;
class LayerShellIntegration;

LayerShellIntegration* sharedLayerShellIntegration(QtWaylandClient::QWaylandDisplay* display);

class LayerShellBridge final : public QObject {
public:
  explicit LayerShellBridge(QWindow* win)
      : QObject(win)
      , m_window(win) {
    if (win) win->installEventFilter(this);
  }

  LayerSurfaceConfig state;
  LayerSurface* surface = nullptr;

protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == m_window && state.enabled) {
      if (event->type() == QEvent::PlatformSurface) {
        auto* pse = static_cast<QPlatformSurfaceEvent*>(event);
        if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
          ensureShellIntegrationAttached();
        }
      } else if (event->type() == QEvent::Show) {
        ensureShellIntegrationAttached();
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  void ensureShellIntegrationAttached();
  QWindow* m_window = nullptr;
};

class LayerShellIntegration final
    : public QtWaylandClient::QWaylandShellIntegrationTemplate<LayerShellIntegration>
    , public QtWayland::zwlr_layer_shell_v1 {
public:
  LayerShellIntegration()
      : QtWaylandClient::QWaylandShellIntegrationTemplate<LayerShellIntegration>(4) {}

  ~LayerShellIntegration() override {
    if (isInitialized()) destroy();
  }

  QtWaylandClient::QWaylandShellSurface* createShellSurface(QtWaylandClient::QWaylandWindow* window) override;
};

void LayerShellBridge::ensureShellIntegrationAttached() {
  if (!m_window || !state.enabled) return;
  if (QScreen* targetScr = findScreenByName(state.screenName)) {
    if (m_window->screen() != targetScr) {
      m_window->setScreen(targetScr);
    }
  }
  auto* waylandWindow = dynamic_cast<QtWaylandClient::QWaylandWindow*>(m_window->handle());
  if (!waylandWindow) return;
  auto* integration = sharedLayerShellIntegration(waylandWindow->display());
  if (integration && waylandWindow->shellIntegration() != integration) {
    waylandWindow->setShellIntegration(integration);
  }
}

class LayerSurface final
    : public QtWaylandClient::QWaylandShellSurface
    , public QtWayland::zwlr_layer_surface_v1 {
public:
  LayerSurface(LayerShellIntegration* shell, QtWaylandClient::QWaylandWindow* waylandWindow)
      : QtWaylandClient::QWaylandShellSurface(waylandWindow) {
    QWindow* qwin = waylandWindow->window();
    m_bridge = qwin ? qwin->property("_layerShellBridge").value<LayerShellBridge*>() : nullptr;
    const LayerSurfaceConfig s = m_bridge ? m_bridge->state : LayerSurfaceConfig{};

    wl_output* output = resolveWaylandOutput(qwin, s.screenName);
    const QString ns = s.layerNamespace.isEmpty() ? QStringLiteral("lerp-overlay") : s.layerNamespace;
    init(shell->get_layer_surface(waylandWindow->waylandSurface()->object(), output, toWaylandLayer(s.layer), ns));

    const QSize sz = computeLayerSize(s, qwin);
    set_size(static_cast<quint32>(sz.width()), static_cast<quint32>(sz.height()));
    set_anchor(toWaylandAnchors(s));
    set_margin(s.marginTop, s.marginRight, s.marginBottom, s.marginLeft);
    set_exclusive_zone(s.exclusiveZone);
    set_keyboard_interactivity(toWaylandKeyboard(s.keyboard));

    m_committed = s;
    if (m_bridge) m_bridge->surface = this;
  }

  ~LayerSurface() override {
    if (m_bridge && m_bridge->surface == this) {
      m_bridge->surface = nullptr;
    }
    if (isInitialized()) destroy();
  }

  void commitUpdatedState() {
    if (!m_bridge || !isInitialized()) return;
    const LayerSurfaceConfig& p = m_bridge->state;
    const LayerSurfaceConfig& c = m_committed;
    QWindow* qwin = window() ? window()->window() : nullptr;

    const QSize newSz = computeLayerSize(p, qwin);
    const QSize oldSz = computeLayerSize(c, qwin);
    if (newSz != oldSz) {
      set_size(static_cast<quint32>(newSz.width()), static_cast<quint32>(newSz.height()));
    }
    if (toWaylandAnchors(p) != toWaylandAnchors(c)) {
      set_anchor(toWaylandAnchors(p));
    }
    if (p.marginTop != c.marginTop || p.marginRight != c.marginRight ||
        p.marginBottom != c.marginBottom || p.marginLeft != c.marginLeft) {
      set_margin(p.marginTop, p.marginRight, p.marginBottom, p.marginLeft);
    }
    if (p.layer != c.layer &&
        wl_proxy_get_version(reinterpret_cast<wl_proxy*>(object())) >= ZWLR_LAYER_SURFACE_V1_SET_LAYER_SINCE_VERSION) {
      set_layer(toWaylandLayer(p.layer));
    }
    if (p.exclusiveZone != c.exclusiveZone) {
      set_exclusive_zone(p.exclusiveZone);
    }
    if (p.keyboard != c.keyboard) {
      set_keyboard_interactivity(toWaylandKeyboard(p.keyboard));
    }

    m_committed = p;
    if (window() && window()->waylandSurface()) {
      window()->waylandSurface()->commit();
    }
  }

  bool isExposed() const override { return m_configured; }

  void attachPopup(QtWaylandClient::QWaylandShellSurface* popup) override {
    if (!popup) return;
    const std::any anyRole = popup->surfaceRole();
    if (const auto* xdgPopup = std::any_cast<::xdg_popup*>(&anyRole); xdgPopup && *xdgPopup) {
      get_popup(*xdgPopup);
    }
  }

  void applyConfigure() override {
    if (window() && m_size.isValid()) {
      window()->resizeFromApplyConfigure(m_size);
      reapplyWindowInputRegion(window()->window(), /*commitIfReady=*/false);
    }
  }

protected:
  void zwlr_layer_surface_v1_configure(uint32_t serial, uint32_t width, uint32_t height) override {
    ack_configure(serial);
    QWindow* qwin = window() ? window()->window() : nullptr;
    const QSize fallback = computeLayerSize(m_committed, qwin);
    const int w = (width > 0) ? static_cast<int>(width) : std::max(1, fallback.width());
    const int h = (height > 0) ? static_cast<int>(height) : std::max(1, fallback.height());
    m_size = QSize(w, h);
    if (!m_configured) {
      m_configured = true;
      window()->resizeFromApplyConfigure(m_size);
      reapplyWindowInputRegion(qwin, /*commitIfReady=*/false);
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
      window()->handleExpose(QRect(QPoint(), m_size));
#elif QT_VERSION < QT_VERSION_CHECK(6, 9, 0)
      window()->sendRecursiveExposeEvent();
#else
      window()->updateExposure();
#endif
    } else {
      window()->applyConfigureWhenPossible();
    }
  }

  void zwlr_layer_surface_v1_closed() override {
    if (window() && window()->window()) {
      window()->window()->close();
    }
  }

private:
  LayerShellBridge* m_bridge = nullptr;
  LayerSurfaceConfig m_committed;
  QSize m_size;
  bool m_configured = false;
};

QtWaylandClient::QWaylandShellSurface* LayerShellIntegration::createShellSurface(
    QtWaylandClient::QWaylandWindow* window) {
  return new LayerSurface(this, window);
}

LayerShellIntegration* sharedLayerShellIntegration(QtWaylandClient::QWaylandDisplay* display) {
  static LayerShellIntegration* s_integration = nullptr;
  if (!s_integration && display) {
    auto* inst = new LayerShellIntegration();
    if (inst->initialize(display)) {
      s_integration = inst;
    } else {
      delete inst;
    }
  }
  return s_integration;
}

} // namespace

bool applyLayerShell(QWindow* window, const LayerSurfaceConfig& cfg) {
  if (!window || !cfg.enabled) return false;

  if (QScreen* targetScr = findScreenByName(cfg.screenName)) {
    window->setScreen(targetScr);
  }

  auto* bridge = window->property("_layerShellBridge").value<LayerShellBridge*>();
  if (!bridge) {
    bridge = new LayerShellBridge(window);
    window->setProperty("_layerShellBridge", QVariant::fromValue(bridge));
  }

  const bool wasVisible = window->isVisible();
  const bool nsOrScreenChanged =
      (bridge->surface != nullptr &&
       (bridge->state.layerNamespace != cfg.layerNamespace ||
        bridge->state.screenName != cfg.screenName));
  bridge->state = cfg;

  if (!window->handle()) {
    QScreen* scr = window->screen();
    window->create();
    if (scr) window->setScreen(scr);
  }

  auto* waylandWindow = dynamic_cast<QtWaylandClient::QWaylandWindow*>(window->handle());
  if (!waylandWindow) {
    return false;
  }

  auto* integration = sharedLayerShellIntegration(waylandWindow->display());
  if (!integration) {
    return false;
  }

  const bool roleMismatch = wasVisible && (waylandWindow->shellIntegration() != integration);
  const bool needsRemap = wasVisible && (nsOrScreenChanged || roleMismatch);

  if (needsRemap) {
    window->hide();
  }

  if (waylandWindow->shellIntegration() != integration) {
    waylandWindow->setShellIntegration(integration);
  }

  if (bridge->surface && !needsRemap) {
    bridge->surface->commitUpdatedState();
  }

  if (needsRemap) {
    window->show();
  }
  return true;
}

void applyWaylandShellAppId(QWindow* window, const QString& appId) {
  if (!window || appId.isEmpty()) return;
  if (auto* handle = window->handle()) {
    if (auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(handle)) {
      if (auto* ss = ww->shellSurface()) {
        ss->setAppId(appId);
      }
    }
  }
}

#else

bool applyLayerShell(QWindow*, const LayerSurfaceConfig&) { return false; }
void applyWaylandShellAppId(QWindow*, const QString&) {}

#endif

} // namespace lerp::kit::runtime
