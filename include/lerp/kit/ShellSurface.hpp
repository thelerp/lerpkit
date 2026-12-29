#pragma once

#include <QRegion>
#include <QSize>
#include <QString>

#include <functional>

class QScreen;
class QWindow;
struct wl_surface;

namespace lerp::kit {

enum class LayerPlane {
  Background = 0,
  Bottom     = 1,
  Top        = 2,
  Overlay    = 3,
};

enum class LayerKeyboard {
  None      = 0,
  Exclusive = 1,
  OnDemand  = 2,
};

struct LayerSurfaceConfig {
  using Layer = LayerPlane;
  using KeyboardMode = LayerKeyboard;

  bool enabled = false;
  QString layerNamespace;
  QString screenName;
  Layer layer = Layer::Overlay;
  bool anchorTop = true;
  bool anchorBottom = true;
  bool anchorLeft = true;
  bool anchorRight = true;
  int exclusiveZone = -1;
  int marginTop = 0;
  int marginBottom = 0;
  int marginLeft = 0;
  int marginRight = 0;
  KeyboardMode keyboard = KeyboardMode::None;
  QSize explicitSize;
};

// Attaches or updates a native Wayland zwlr_layer_shell_v1 surface on `window`.
// Targets the matching QScreen's wl_output when `cfg.screenName` is non-empty.
// Safe no-op returning false on non-Wayland platforms (e.g. offscreen tests).
bool configureLayerSurface(QWindow* window, const LayerSurfaceConfig& cfg);

// Sets a native Wayland wl_surface input region for click-through margins.
// An empty QRegion creates an empty wl_region (full click-through).
// Safe no-op returning false on non-Wayland platforms.
bool setWindowInputRegion(QWindow* window, const QRegion& region);

// Clears any custom Wayland wl_surface input region (passes nullptr to restore
// full-window input). Safe no-op returning false on non-Wayland platforms.
bool clearWindowInputRegion(QWindow* window);

// Returns the native Wayland wl_surface* for `window`, or nullptr if not yet
// created or running on a non-Wayland platform.
[[nodiscard]] ::wl_surface* waylandSurfaceForWindow(QWindow* window);

// Attaches a shared 1x1 transparent wl_shm buffer scaled via wp_viewporter to
// a non-OpenGL QWindow so it maps on Wayland with zero GPU/VRAM allocation.
// Safe no-op returning false on non-Wayland platforms.
bool commitTransparentShmSurface(QWindow* window);

// Callbacks for Wayland ext-session-lock-v1 lifecycle events (invoked on GUI thread).
struct SessionLockCallbacks {
  std::function<void()> onLocked;
  std::function<void()> onFinished;
};

// Acquires a native Wayland ext-session-lock-v1 lock on the active display.
// Safe no-op returning false on non-Wayland platforms or when unsupported.
bool acquireSessionLock(const SessionLockCallbacks& callbacks = {});

// Returns true when an ext-session-lock-v1 lock object is currently held.
[[nodiscard]] bool isSessionLockActive();

// Returns true when the compositor has confirmed the lock via ext_session_lock_v1.locked.
[[nodiscard]] bool isSessionLocked();

// Attaches a native Wayland ext_session_lock_surface_v1 role to `window` for `screen`
// (defaulting to `window->screen()`). Call before `window->show()` while locked.
// Safe no-op returning false on non-Wayland platforms or when no lock is active.
bool configureSessionLockSurface(QWindow* window, QScreen* screen = nullptr);

// Unlocks the active ext-session-lock-v1 session (unlock_and_destroy when locked,
// destroy otherwise), destroys lock surfaces, and runs wl_display_roundtrip().
// Safe no-op returning false when no lock is active.
bool unlockSessionLock();

// Installs LerpKit's single-threaded shared QRhi/QSGRenderContext render loop.
void installSharedRenderLoop(bool shareRenderContext = true);

// Schedules a deferred GPU/allocator memory trim on the shared render loop.
void scheduleMemoryTrim(int delayMs = 2500);

struct RenderLoopMetrics {
  int windowCount = 0;
  int visibleWindowCount = 0;
  int totalQuickItems = 0;
};

// Walks QGuiApplication::topLevelWindows() and counts QQuickWindows and all
// reachable QQuickItems in their scene trees.
[[nodiscard]] RenderLoopMetrics collectRenderLoopMetrics();

} // namespace lerp::kit
