#pragma once

#include "lerp/kit/ShellSurface.hpp"

#include <QRegion>
#include <QString>

class QWindow;
struct wl_surface;

namespace lerp::kit::runtime {

// Attaches or updates a native Wayland zwlr_layer_shell_v1 surface on a QWindow.
// Safe no-op on non-Wayland platforms (e.g. offscreen tests).
bool applyLayerShell(QWindow* window, const LayerSurfaceConfig& cfg);

// Sets or clears a native Wayland wl_surface input region on a QWindow.
// Safe no-op returning false on non-Wayland platforms.
bool applyWindowInputRegion(QWindow* window, const QRegion& region);
bool clearWindowInputRegion(QWindow* window);

// Returns the native Wayland wl_surface* for a QWindow, or nullptr if not yet
// created or on a non-Wayland platform.
::wl_surface* waylandSurfaceForWindow(QWindow* window);

// Attaches a shared 1x1 transparent wl_shm buffer scaled via wp_viewporter to
// a RasterSurface (QWaylandShmWindow) QWindow so it maps with zero GPU/VRAM.
// Safe no-op returning false on non-Wayland platforms.
bool commitTransparentShmSurface(QWindow* window);

// Updates xdg_toplevel app_id on a QWindow's Wayland shell surface.
void applyWaylandShellAppId(QWindow* window, const QString& appId);

} // namespace lerp::kit::runtime
