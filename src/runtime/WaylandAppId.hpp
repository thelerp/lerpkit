#pragma once

#include <QString>

QT_BEGIN_NAMESPACE
class QWindow;
QT_END_NAMESPACE

namespace lerp::kit::runtime {

// Attaches an event filter to `window` so its Wayland xdg_toplevel receives
// `appId` (instead of the shared host's desktopFileName) both on initial
// creation and whenever its platform surface is recreated.
void bindWaylandAppId(QWindow* window, const QString& appId);

// Applies `appId` immediately if `window` already has a Wayland shell surface.
void applyWaylandAppIdNow(QWindow* window, const QString& appId);

// Sets or clears the Wayland wl_surface opaque region to match `window` size.
void applyWaylandOpaqueRegion(QWindow* window, bool opaque);

} // namespace lerp::kit::runtime
