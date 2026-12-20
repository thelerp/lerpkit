#include "WaylandAppId.hpp"

#include <QEvent>
#include <QGuiApplication>
#include <QObject>
#include <QWindow>

#if defined(LERP_HAS_QT_WAYLAND_PRIVATE)
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#endif

namespace lerpos::runtime {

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
#if defined(LERP_HAS_QT_WAYLAND_PRIVATE)
  if (auto* handle = window->handle()) {
    if (auto* ww = dynamic_cast<QtWaylandClient::QWaylandWindow*>(handle)) {
      if (auto* ss = ww->shellSurface()) {
        ss->setAppId(appId);
      }
    }
  }
#else
  Q_UNUSED(window);
  Q_UNUSED(appId);
#endif
}

void bindWaylandAppId(QWindow* window, const QString& appId) {
  if (!window || appId.isEmpty()) return;
  new WaylandAppIdFilter(window, appId);
  applyWaylandAppIdNow(window, appId);
}

} // namespace lerpos::runtime
