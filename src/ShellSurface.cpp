#include "lerp/kit/ShellSurface.hpp"

#include "LayerShell.hpp"
#include "SessionLock.hpp"
#include "SharedRenderLoopApi.hpp"

#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QWindow>

namespace lerp::kit {

namespace {

int countQuickItemsRecursive(const QQuickItem* item) {
  if (!item) return 0;
  int count = 1;
  const QList<QQuickItem*> children = item->childItems();
  for (const QQuickItem* child : children) {
    count += countQuickItemsRecursive(child);
  }
  return count;
}

} // namespace

bool configureLayerSurface(QWindow* window, const LayerSurfaceConfig& cfg) {
  if (!window) return false;
  LayerSurfaceConfig params = cfg;
  params.enabled = true;
  return runtime::applyLayerShell(window, params);
}

bool setWindowInputRegion(QWindow* window, const QRegion& region) {
  return runtime::applyWindowInputRegion(window, region);
}

bool clearWindowInputRegion(QWindow* window) {
  return runtime::clearWindowInputRegion(window);
}

::wl_surface* waylandSurfaceForWindow(QWindow* window) {
  return runtime::waylandSurfaceForWindow(window);
}

bool commitTransparentShmSurface(QWindow* window) {
  return runtime::commitTransparentShmSurface(window);
}

bool acquireSessionLock(const SessionLockCallbacks& callbacks) {
  return runtime::acquireSessionLock(callbacks);
}

bool isSessionLockActive() {
  return runtime::isSessionLockActive();
}

bool isSessionLocked() {
  return runtime::isSessionLocked();
}

bool configureSessionLockSurface(QWindow* window, QScreen* screen) {
  return runtime::configureSessionLockSurface(window, screen);
}

bool unlockSessionLock() {
  return runtime::unlockSessionLock();
}

void installSharedRenderLoop(bool shareRenderContext) {
  runtime::installSharedRenderLoopShim(shareRenderContext, false);
}

void scheduleMemoryTrim(int delayMs) {
  runtime::scheduleMemoryTrim(delayMs);
}

RenderLoopMetrics collectRenderLoopMetrics() {
  RenderLoopMetrics metrics;
  if (!QGuiApplication::instance()) return metrics;
  const QWindowList windows = QGuiApplication::topLevelWindows();
  for (QWindow* win : windows) {
    auto* qw = qobject_cast<QQuickWindow*>(win);
    if (!qw) continue;
    ++metrics.windowCount;
    if (qw->isVisible()) {
      ++metrics.visibleWindowCount;
    }
    if (QQuickItem* root = qw->contentItem()) {
      metrics.totalQuickItems += countQuickItemsRecursive(root);
    }
  }
  return metrics;
}

} // namespace lerp::kit
