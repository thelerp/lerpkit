#include "SessionLock.hpp"

#include <QEvent>
#include <QGuiApplication>
#include <QMetaObject>
#include <QObject>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QScreen>
#include <QVariant>
#include <QWindow>

#if defined(LERP_HAS_SESSION_LOCK) && defined(LERP_HAS_QT_WAYLAND_PRIVATE)
#include <cmath>
// libstdc++'s C++20+ <math.h> wrapper injects `using std::lerp;` into the global
// namespace, colliding with `namespace lerp`. `<wayland-util.h>` includes `<math.h>`
// solely for `round()`; `<cmath>` is already included above.
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_MATH_H)
#define _GLIBCXX_MATH_H 1
using std::round;
#endif
#include <QtGui/private/qguiapplication_p.h>
#include <QtGui/qscreen_platform.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandintegration_p.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <wayland-client.h>

#include "qwayland-ext-session-lock-v1.h"

#include <algorithm>
#include <memory>
#include <vector>
#endif

namespace lerp::kit::runtime {

#if defined(LERP_HAS_SESSION_LOCK) && defined(LERP_HAS_QT_WAYLAND_PRIVATE)

namespace {

bool isWaylandPlatform() {
  return QGuiApplication::instance() != nullptr &&
         QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
}

QtWaylandClient::QWaylandDisplay* activeWaylandDisplay() {
  if (!isWaylandPlatform()) return nullptr;
  auto* integration = dynamic_cast<QtWaylandClient::QWaylandIntegration*>(
      QGuiApplicationPrivate::platformIntegration());
  return integration ? integration->display() : nullptr;
}

wl_output* resolveOutputForScreen(QScreen* screen) {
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

wl_output* resolveLockOutput(QWindow* qwin, QScreen* preferred) {
  if (preferred) {
    if (qwin && qwin->screen() != preferred) {
      qwin->setScreen(preferred);
    }
    if (wl_output* out = resolveOutputForScreen(preferred)) {
      return out;
    }
  }
  if (qwin && qwin->screen()) {
    if (wl_output* out = resolveOutputForScreen(qwin->screen())) {
      return out;
    }
  }
  if (QScreen* primary = QGuiApplication::primaryScreen()) {
    if (wl_output* out = resolveOutputForScreen(primary)) {
      return out;
    }
  }
  for (QScreen* scr : QGuiApplication::screens()) {
    if (wl_output* out = resolveOutputForScreen(scr)) {
      return out;
    }
  }
  return nullptr;
}

class SessionLockSurface;
class SessionLockIntegration;

class ActiveSessionLock final : public QtWayland::ext_session_lock_v1 {
public:
  ActiveSessionLock(::ext_session_lock_v1* raw, SessionLockCallbacks cbs)
      : QtWayland::ext_session_lock_v1(raw)
      , m_callbacks(std::move(cbs)) {}

  ~ActiveSessionLock() override {
    release(/*unlock=*/false);
  }

  [[nodiscard]] bool isLocked() const noexcept { return m_locked && !m_finished; }
  [[nodiscard]] bool isFinished() const noexcept { return m_finished; }
  [[nodiscard]] bool isAlive() const noexcept { return isInitialized() && !m_finished; }

  void release(bool unlock) {
    if (!isInitialized()) return;
    if (unlock && m_locked && !m_finished) {
      unlock_and_destroy();
    } else {
      destroy();
    }
    m_locked = false;
    m_finished = true;
  }

protected:
  void ext_session_lock_v1_locked() override {
    m_locked = true;
    auto cb = m_callbacks.onLocked;
    if (cb) {
      cb();
    }
  }

  void ext_session_lock_v1_finished() override {
    m_finished = true;
    auto cb = m_callbacks.onFinished;
    if (cb) {
      cb();
    }
  }

private:
  SessionLockCallbacks m_callbacks;
  bool m_locked = false;
  bool m_finished = false;
};

SessionLockIntegration* sharedSessionLockIntegration(QtWaylandClient::QWaylandDisplay* display);

class SessionLockBridge final : public QObject {
public:
  explicit SessionLockBridge(QWindow* win)
      : QObject(win)
      , m_window(win) {
    if (win) win->installEventFilter(this);
  }

  QPointer<QScreen> targetScreen;
  SessionLockSurface* surface = nullptr;

protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == m_window) {
      if (event->type() == QEvent::PlatformSurface) {
        const auto* pse = static_cast<const QPlatformSurfaceEvent*>(event);
        if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
          ensureAttached();
        }
      } else if (event->type() == QEvent::Show) {
        ensureAttached();
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  void ensureAttached();
  QWindow* m_window = nullptr;
};

class SessionLockIntegration final
    : public QtWaylandClient::QWaylandShellIntegrationTemplate<SessionLockIntegration>
    , public QtWayland::ext_session_lock_manager_v1 {
public:
  SessionLockIntegration()
      : QtWaylandClient::QWaylandShellIntegrationTemplate<SessionLockIntegration>(1) {}

  ~SessionLockIntegration() override {
    if (m_activeLock) {
      m_activeLock->release(/*unlock=*/false);
      m_activeLock.reset();
    }
    if (isInitialized()) {
      destroy();
    }
  }

  bool acquire(QtWaylandClient::QWaylandDisplay* display, const SessionLockCallbacks& cbs) {
    if (!display || !isInitialized()) return false;
    if (m_activeLock && m_activeLock->isAlive()) {
      return true;
    }
    m_display = display;
    ::ext_session_lock_v1* raw = lock();
    if (!raw) return false;
    m_activeLock = std::make_unique<ActiveSessionLock>(raw, cbs);
    wl_display_flush(display->wl_display());
    return true;
  }

  [[nodiscard]] ActiveSessionLock* activeLock() const noexcept { return m_activeLock.get(); }
  [[nodiscard]] bool hasActiveLock() const noexcept { return m_activeLock && m_activeLock->isAlive(); }
  [[nodiscard]] bool isLocked() const noexcept { return m_activeLock && m_activeLock->isLocked(); }

  void trackSurface(SessionLockSurface* surf) {
    if (surf && std::find(m_surfaces.begin(), m_surfaces.end(), surf) == m_surfaces.end()) {
      m_surfaces.push_back(surf);
    }
  }

  void untrackSurface(SessionLockSurface* surf) {
    std::erase(m_surfaces, surf);
  }

  [[nodiscard]] bool hasSurfaceForOutput(wl_output* output) const noexcept;

  bool unlock();

  QtWaylandClient::QWaylandShellSurface* createShellSurface(
      QtWaylandClient::QWaylandWindow* window) override;

private:
  QtWaylandClient::QWaylandDisplay* m_display = nullptr;
  std::unique_ptr<ActiveSessionLock> m_activeLock;
  std::vector<SessionLockSurface*> m_surfaces;
};

void SessionLockBridge::ensureAttached() {
  if (!m_window) return;
  if (targetScreen && m_window->screen() != targetScreen) {
    m_window->setScreen(targetScreen);
  }
  auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(m_window->handle());
  if (!ww) return;
  auto* integration = sharedSessionLockIntegration(ww->display());
  if (integration && ww->shellIntegration() != integration) {
    ww->setShellIntegration(integration);
  }
}

class SessionLockSurface final
    : public QtWaylandClient::QWaylandShellSurface
    , public QtWayland::ext_session_lock_surface_v1 {
public:
  SessionLockSurface(SessionLockIntegration* shell,
                     QtWaylandClient::QWaylandWindow* waylandWindow)
      : QtWaylandClient::QWaylandShellSurface(waylandWindow)
      , m_shell(shell) {
    QWindow* qwin = waylandWindow ? waylandWindow->window() : nullptr;
    m_bridge = qwin ? qwin->property("_sessionLockBridge").value<SessionLockBridge*>() : nullptr;
    if (m_bridge) m_bridge->surface = this;
    if (m_shell) m_shell->trackSurface(this);

#if defined(LERP_QT_SHELL_SURFACE_HAS_COMMIT_ROLE)
    attachLockSurface();
#else
    // On Qt < 6.10, QWaylandWindow::initWindow() emits a bufferless wl_surface_commit()
    // immediately after createShellSurface(). Defer get_lock_surface() by one event loop
    // tick so that empty commit runs on the unassigned surface before the lock role binds.
    QMetaObject::invokeMethod(
        this,
        [this]() { attachLockSurface(); },
        Qt::QueuedConnection);
#endif
  }

  ~SessionLockSurface() override {
    if (m_shell) m_shell->untrackSurface(this);
    if (m_bridge && m_bridge->surface == this) {
      m_bridge->surface = nullptr;
    }
    destroySurface();
  }

  [[nodiscard]] wl_output* boundOutput() const noexcept { return m_output; }

  void destroySurface() {
    m_configured = false;
    m_hasPendingAck = false;
    m_output = nullptr;
    if (isInitialized()) {
      destroy();
    }
  }

  bool isExposed() const override { return m_configured; }

#if defined(LERP_QT_SHELL_SURFACE_HAS_COMMIT_ROLE)
  bool commitSurfaceRole() const override { return false; }
#endif

  void applyConfigure() override {
    if (m_hasPendingAck && isInitialized()) {
      ack_configure(m_pendingSerial);
      m_hasPendingAck = false;
    }
    if (window() && m_pendingSize.isValid()) {
      m_size = m_pendingSize;
      window()->resizeFromApplyConfigure(m_size);
    }
  }

protected:
  void ext_session_lock_surface_v1_configure(uint32_t serial, uint32_t width, uint32_t height) override {
    const QSize configuredSize(std::max<int>(1, static_cast<int>(width)),
                               std::max<int>(1, static_cast<int>(height)));
    m_pendingSerial = serial;
    m_pendingSize = configuredSize;

    if (!m_configured) {
      if (isInitialized()) {
        ack_configure(serial);
      }
      m_hasPendingAck = false;
      m_configured = true;
      m_size = configuredSize;
      if (window()) {
        window()->resizeFromApplyConfigure(m_size);
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
        window()->handleExpose(QRect(QPoint(), m_size));
#elif QT_VERSION < QT_VERSION_CHECK(6, 9, 0)
        window()->sendRecursiveExposeEvent();
#else
        window()->updateExposure();
#endif
      }
    } else {
      m_hasPendingAck = true;
      if (window()) {
        window()->applyConfigureWhenPossible();
      }
    }
  }

private:
  void attachLockSurface() {
    if (isInitialized() || !m_shell || !window() || !window()->waylandSurface()) return;
    ActiveSessionLock* lock = m_shell->activeLock();
    if (!lock || !lock->isAlive()) return;

    QWindow* qwin = window()->window();
    QScreen* preferred = m_bridge ? m_bridge->targetScreen.data() : nullptr;
    wl_output* output = resolveLockOutput(qwin, preferred);
    if (!output) {
      qWarning("lerpkit: ext-session-lock-v1 could not resolve wl_output for lock surface");
      return;
    }
    if (m_shell->hasSurfaceForOutput(output)) {
      qWarning("lerpkit: skipping duplicate ext_session_lock_surface_v1 for output");
      return;
    }

    m_output = output;
    init(lock->get_lock_surface(window()->waylandSurface()->object(), output));
    if (auto* disp = window()->display(); disp && disp->wl_display()) {
      wl_display_flush(disp->wl_display());
    }
  }

  SessionLockIntegration* m_shell = nullptr;
  SessionLockBridge* m_bridge = nullptr;
  wl_output* m_output = nullptr;
  QSize m_size;
  QSize m_pendingSize;
  uint32_t m_pendingSerial = 0;
  bool m_hasPendingAck = false;
  bool m_configured = false;
};

bool SessionLockIntegration::hasSurfaceForOutput(wl_output* output) const noexcept {
  if (!output) return false;
  for (const SessionLockSurface* surf : m_surfaces) {
    if (surf && surf->isInitialized() && surf->boundOutput() == output) {
      return true;
    }
  }
  return false;
}

bool SessionLockIntegration::unlock() {
  if (!m_activeLock) return false;

  // Protocol order: send unlock_and_destroy while lock surfaces are still mapped
  // (avoiding a solid-color flash), then destroy all lock surfaces and roundtrip.
  m_activeLock->release(/*unlock=*/true);

  const auto surfacesCopy = m_surfaces;
  for (SessionLockSurface* surf : surfacesCopy) {
    if (surf) {
      surf->destroySurface();
    }
  }

  m_activeLock.reset();

  QtWaylandClient::QWaylandDisplay* disp = m_display ? m_display : activeWaylandDisplay();
  if (disp && disp->wl_display()) {
    wl_display_roundtrip(disp->wl_display());
  }
  return true;
}

QtWaylandClient::QWaylandShellSurface* SessionLockIntegration::createShellSurface(
    QtWaylandClient::QWaylandWindow* window) {
  return new SessionLockSurface(this, window);
}

SessionLockIntegration* sharedSessionLockIntegration(QtWaylandClient::QWaylandDisplay* display) {
  static SessionLockIntegration* s_integration = nullptr;
  if (!s_integration && display) {
    auto* inst = new SessionLockIntegration();
    if (!inst->initialize(display)) {
      // One roundtrip in case global registry events haven't been processed yet.
      if (display->wl_display()) {
        wl_display_roundtrip(display->wl_display());
      }
      inst->initialize(display);
    }
    if (inst->isInitialized()) {
      s_integration = inst;
    } else {
      delete inst;
    }
  }
  return s_integration;
}

} // namespace

bool acquireSessionLock(const SessionLockCallbacks& callbacks) {
  QtWaylandClient::QWaylandDisplay* display = activeWaylandDisplay();
  if (!display) return false;
  auto* integration = sharedSessionLockIntegration(display);
  if (!integration) return false;
  return integration->acquire(display, callbacks);
}

bool isSessionLockActive() {
  QtWaylandClient::QWaylandDisplay* display = activeWaylandDisplay();
  if (!display) return false;
  auto* integration = sharedSessionLockIntegration(display);
  return integration && integration->hasActiveLock();
}

bool isSessionLocked() {
  QtWaylandClient::QWaylandDisplay* display = activeWaylandDisplay();
  if (!display) return false;
  auto* integration = sharedSessionLockIntegration(display);
  return integration && integration->isLocked();
}

bool configureSessionLockSurface(QWindow* window, QScreen* screen) {
  if (!window || !isWaylandPlatform()) return false;
  QtWaylandClient::QWaylandDisplay* display = activeWaylandDisplay();
  if (!display) return false;
  auto* integration = sharedSessionLockIntegration(display);
  if (!integration || !integration->hasActiveLock()) return false;

  if (screen && window->screen() != screen) {
    window->setScreen(screen);
  }

  auto* bridge = window->property("_sessionLockBridge").value<SessionLockBridge*>();
  if (!bridge) {
    bridge = new SessionLockBridge(window);
    window->setProperty("_sessionLockBridge", QVariant::fromValue(bridge));
  }
  bridge->targetScreen = screen ? screen : window->screen();

  if (!window->handle()) {
    QScreen* scr = bridge->targetScreen ? bridge->targetScreen.data() : window->screen();
    window->create();
    if (scr) window->setScreen(scr);
  }

  auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(window->handle());
  if (!ww) return false;

  if (ww->shellIntegration() != integration) {
    ww->setShellIntegration(integration);
  }
  return true;
}

bool unlockSessionLock() {
  QtWaylandClient::QWaylandDisplay* display = activeWaylandDisplay();
  if (!display) return false;
  auto* integration = sharedSessionLockIntegration(display);
  if (!integration) return false;
  return integration->unlock();
}

#else

bool acquireSessionLock(const SessionLockCallbacks&) { return false; }
bool isSessionLockActive() { return false; }
bool isSessionLocked() { return false; }
bool configureSessionLockSurface(QWindow*, QScreen*) { return false; }
bool unlockSessionLock() { return false; }

#endif

} // namespace lerp::kit::runtime
