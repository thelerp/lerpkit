#include "LayerShell.hpp"

#include <QGuiApplication>
#include <QObject>
#include <QScreen>
#include <QVariant>
#include <QWindow>

#if defined(LERP_HAS_LAYER_SHELL)

#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include "qwayland-wlr-layer-shell-unstable-v1.h"

#include <algorithm>
#include <any>

namespace lerpos::runtime {

namespace {

QtWayland::zwlr_layer_shell_v1::layer toWaylandLayer(int plane) noexcept {
  switch (plane) {
    case 0: return QtWayland::zwlr_layer_shell_v1::layer_background;
    case 1: return QtWayland::zwlr_layer_shell_v1::layer_bottom;
    case 2: return QtWayland::zwlr_layer_shell_v1::layer_top;
    case 3: return QtWayland::zwlr_layer_shell_v1::layer_overlay;
    default: return QtWayland::zwlr_layer_shell_v1::layer_overlay;
  }
}

quint32 toWaylandAnchors(const LayerShellParams& s) noexcept {
  quint32 a = 0;
  if (s.anchorTop)    a |= QtWayland::zwlr_layer_surface_v1::anchor_top;
  if (s.anchorBottom) a |= QtWayland::zwlr_layer_surface_v1::anchor_bottom;
  if (s.anchorLeft)   a |= QtWayland::zwlr_layer_surface_v1::anchor_left;
  if (s.anchorRight)  a |= QtWayland::zwlr_layer_surface_v1::anchor_right;
  return a;
}

QtWayland::zwlr_layer_surface_v1::keyboard_interactivity toWaylandKeyboard(int k) noexcept {
  switch (k) {
    case 0: return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_none;
    case 1: return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_exclusive;
    case 2: return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_on_demand;
    default: return QtWayland::zwlr_layer_surface_v1::keyboard_interactivity_none;
  }
}

QSize computeLayerSize(const LayerShellParams& s, const QWindow* win) noexcept {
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

class LayerSurface;
class LayerShellIntegration;

class LayerShellBridge final : public QObject {
public:
  explicit LayerShellBridge(QWindow* win) : QObject(win) {}
  LayerShellParams state;
  LayerSurface* surface = nullptr;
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

class LayerSurface final
    : public QtWaylandClient::QWaylandShellSurface
    , public QtWayland::zwlr_layer_surface_v1 {
public:
  LayerSurface(LayerShellIntegration* shell, QtWaylandClient::QWaylandWindow* waylandWindow)
      : QtWaylandClient::QWaylandShellSurface(waylandWindow) {
    QWindow* qwin = waylandWindow->window();
    m_bridge = qwin ? qwin->property("_lerp_layershell_bridge").value<LayerShellBridge*>() : nullptr;
    const LayerShellParams s = m_bridge ? m_bridge->state : LayerShellParams{};

    wl_output* output = nullptr;
    if (QScreen* targetScr = findScreenByName(s.screenName)) {
      qwin->setScreen(targetScr);
    }
    if (qwin && qwin->screen()) {
      if (auto* ws = dynamic_cast<QtWaylandClient::QWaylandScreen*>(qwin->screen()->handle())) {
        if (!ws->isPlaceholder() && ws->output()) {
          output = ws->output();
        }
      }
    }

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
    const LayerShellParams& p = m_bridge->state;
    const LayerShellParams& c = m_committed;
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
    }
  }

protected:
  void zwlr_layer_surface_v1_configure(uint32_t serial, uint32_t width, uint32_t height) override {
    ack_configure(serial);
    m_size = QSize(static_cast<int>(width), static_cast<int>(height));
    if (!m_configured) {
      m_configured = true;
      window()->resizeFromApplyConfigure(m_size);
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
  LayerShellParams m_committed;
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

bool applyLayerShell(QWindow* window, const LayerShellParams& cfg) {
  if (!window || !cfg.enabled) return false;

  if (QScreen* targetScr = findScreenByName(cfg.screenName)) {
    window->setScreen(targetScr);
  }

  auto* bridge = window->property("_lerp_layershell_bridge").value<LayerShellBridge*>();
  if (!bridge) {
    bridge = new LayerShellBridge(window);
    window->setProperty("_lerp_layershell_bridge", QVariant::fromValue(bridge));
  }

  const bool wasVisible = window->isVisible();
  const bool nsChanged = (bridge->surface != nullptr && bridge->state.layerNamespace != cfg.layerNamespace);
  bridge->state = cfg;

  if (nsChanged && wasVisible) {
    window->hide();
  }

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

  if (waylandWindow->shellIntegration() != integration) {
    waylandWindow->setShellIntegration(integration);
  }

  if (bridge->surface) {
    bridge->surface->commitUpdatedState();
  }

  if (nsChanged && wasVisible) {
    window->show();
  }
  return true;
}

} // namespace lerpos::runtime

#else

namespace lerpos::runtime {

bool applyLayerShell(QWindow*, const LayerShellParams&) { return false; }

} // namespace lerpos::runtime

#endif
