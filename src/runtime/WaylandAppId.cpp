#include "WaylandAppId.hpp"
#include "LayerShell.hpp"

#include <QEvent>
#include <QGuiApplication>
#include <QObject>
#include <QWindow>

#if defined(LERP_HAS_BLUR_PROTOCOL) || defined(LERP_HAS_QT_WAYLAND_PRIVATE)
#include <cmath>
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_MATH_H)
#define _GLIBCXX_MATH_H 1
using std::round;
#endif
#include <QtGui/qguiapplication_platform.h>
#include <wayland-client.h>
#endif

namespace lerp::kit::runtime {

namespace {

class WaylandAppIdFilter final : public QObject {
public:
  WaylandAppIdFilter(QWindow* window, QString appId)
      : QObject(window)
      , m_window(window)
      , m_appId(std::move(appId)) {
    window->installEventFilter(this);
  }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == m_window) {
      switch (event->type()) {
        case QEvent::PlatformSurface:
        case QEvent::Show:
        case QEvent::Expose:
          applyWaylandAppIdNow(m_window, m_appId);
          break;
        default:
          break;
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  QWindow* m_window = nullptr;
  QString m_appId;
};

} // namespace

void applyWaylandAppIdNow(QWindow* window, const QString& appId) {
  if (!window || appId.isEmpty()) return;
  applyWaylandShellAppId(window, appId);
}

void bindWaylandAppId(QWindow* window, const QString& appId) {
  if (!window || appId.isEmpty()) return;
  new WaylandAppIdFilter(window, appId);
  applyWaylandAppIdNow(window, appId);
}

void applyWaylandOpaqueRegion(QWindow* window, bool opaque) {
  if (!window) return;
#if defined(LERP_HAS_BLUR_PROTOCOL) || defined(LERP_HAS_QT_WAYLAND_PRIVATE)
  ::wl_surface* surf = waylandSurfaceForWindow(window);
  auto* appIface = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
  ::wl_compositor* comp = appIface ? appIface->compositor() : nullptr;
  if (!surf || !comp) return;
  if (opaque && window->width() > 0 && window->height() > 0) {
    if (wl_region* reg = wl_compositor_create_region(comp)) {
      wl_region_add(reg, 0, 0, window->width(), window->height());
      wl_surface_set_opaque_region(surf, reg);
      wl_region_destroy(reg);
    }
  } else {
    wl_surface_set_opaque_region(surf, nullptr);
  }
#else
  Q_UNUSED(opaque);
#endif
}

} // namespace lerp::kit::runtime
