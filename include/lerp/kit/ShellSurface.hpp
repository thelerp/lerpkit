#pragma once

#include <QRegion>
#include <QSize>
#include <QString>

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
