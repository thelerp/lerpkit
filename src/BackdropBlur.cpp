#include "lerp/kit/Glass.hpp"
#include "lerp/kit/ShellSurface.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QPlatformSurfaceEvent>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#if defined(LERP_HAS_BLUR_PROTOCOL)
#include <QtGui/qguiapplication_platform.h>
#include <cstring>
// libstdc++'s C++20+ <math.h> wrapper injects `using std::lerp;` into the global
// namespace, colliding with `namespace lerp`. `<wayland-util.h>` includes `<math.h>`
// solely for `round()`; `<cmath>` is already included above.
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_MATH_H)
#define _GLIBCXX_MATH_H 1
using std::round;
#endif
#include <wayland-client.h>
#include "wayland-lerp-blur-v1-client-protocol.h"
#endif

namespace lerp::kit {

namespace {

bool approxEq(double a, double b) noexcept {
  return std::abs(a - b) < 1e-2;
}

quint32 encodeVariant(const QString& name) {
  const QString v = name.trimmed().toLower();
#if defined(LERP_HAS_BLUR_PROTOCOL)
  constexpr quint32 kDefault = LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT;
#else
  constexpr quint32 kDefault = 0u;
#endif
  if (v.isEmpty()) return kDefault;

  struct VariantEntry {
    const char* name;
    quint32 code;
  };
  static constexpr VariantEntry kTable[] = {
#if defined(LERP_HAS_BLUR_PROTOCOL)
      {"default", LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT},
      {"none", LERP_BLUR_SURFACE_V1_VARIANT_NONE},
      {"kawase", LERP_BLUR_SURFACE_V1_VARIANT_KAWASE},
      {"dual_kawase", LERP_BLUR_SURFACE_V1_VARIANT_KAWASE},
      {"frost", LERP_BLUR_SURFACE_V1_VARIANT_FROST},
      {"ripple", LERP_BLUR_SURFACE_V1_VARIANT_RIPPLE},
      {"drops", LERP_BLUR_SURFACE_V1_VARIANT_DROPS},
      {"water", LERP_BLUR_SURFACE_V1_VARIANT_WATER},
      {"fluid_jar", LERP_BLUR_SURFACE_V1_VARIANT_FLUID_JAR},
      {"prism", LERP_BLUR_SURFACE_V1_VARIANT_PRISM},
      {"heat_shimmer", LERP_BLUR_SURFACE_V1_VARIANT_HEAT_SHIMMER},
      {"acrylic", LERP_BLUR_SURFACE_V1_VARIANT_ACRYLIC},
      {"aurora", LERP_BLUR_SURFACE_V1_VARIANT_AURORA},
      {"haze", LERP_BLUR_SURFACE_V1_VARIANT_HAZE},
      {"liquid", LERP_BLUR_SURFACE_V1_VARIANT_LIQUID},
      {"liquid_regular", LERP_BLUR_SURFACE_V1_VARIANT_LIQUID},
      {"liquid_clear", LERP_BLUR_SURFACE_V1_VARIANT_LIQUID_CLEAR},
      {"liquid_control", LERP_BLUR_SURFACE_V1_VARIANT_LIQUID_CONTROL},
#else
      {"default", 0u},
      {"kawase", 1u},
      {"dual_kawase", 1u},
      {"frost", 2u},
      {"ripple", 3u},
      {"drops", 4u},
      {"water", 5u},
      {"fluid_jar", 6u},
      {"prism", 7u},
      {"heat_shimmer", 8u},
      {"acrylic", 9u},
      {"aurora", 10u},
      {"haze", 11u},
      {"liquid", 12u},
      {"liquid_regular", 12u},
      {"liquid_clear", 13u},
      {"liquid_control", 14u},
      {"none", 255u},
#endif
  };
  for (const auto& entry : kTable) {
    if (v == QLatin1String(entry.name)) return entry.code;
  }
  return kDefault;
}

#if defined(LERP_HAS_BLUR_PROTOCOL)

constexpr std::size_t kMaxShapes = 24;

struct SampledShape {
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;
  double radius = 0.0;
  double alpha = 1.0;
  int order = 0;
  std::size_t seq = 0;

  bool operator==(const SampledShape& o) const noexcept {
    return approxEq(x, o.x)
        && approxEq(y, o.y)
        && approxEq(width, o.width)
        && approxEq(height, o.height)
        && approxEq(radius, o.radius)
        && approxEq(alpha, o.alpha);
  }
};

struct SampledFrame {
  std::vector<SampledShape> shapes;
  bool hasActiveShape = false;
  quint32 variant = LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT;
  double strength = 1.0;
  double blendPrimaryK = 0.0;
  double blendGroupK = 0.0;
};

struct BlurGlobal {
  QMutex mutex;
  ::wl_display* display = nullptr;
  ::lerp_blur_manager_v1* manager = nullptr;
  uint32_t protocolVersion = 0;
  bool initialized = false;
};

BlurGlobal& blurGlobal() {
  static BlurGlobal g;
  return g;
}

void tearDownAllBackdropHostsLocked();

void onRegistryGlobal(void* data,
                      ::wl_registry* registry,
                      uint32_t name,
                      const char* interface,
                      uint32_t version) {
  auto* g = static_cast<BlurGlobal*>(data);
  if (!g->manager && std::strcmp(interface, lerp_blur_manager_v1_interface.name) == 0) {
    const uint32_t bindVer = std::min<uint32_t>(version, 2u);
    g->manager = static_cast<::lerp_blur_manager_v1*>(
        wl_registry_bind(registry, name, &lerp_blur_manager_v1_interface, bindVer));
    g->protocolVersion = g->manager ? bindVer : 0u;
  }
}

void onRegistryGlobalRemove(void* /*data*/, ::wl_registry* /*registry*/, uint32_t /*name*/) {}

bool ensureBlurManager() {
  auto& g = blurGlobal();
  QMutexLocker locker(&g.mutex);
  if (g.initialized)
    return g.manager != nullptr;
  if (!qGuiApp)
    return false;
  g.initialized = true;

#if QT_CONFIG(wayland)
  auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
  ::wl_display* display = wayland ? wayland->display() : nullptr;
#else
  ::wl_display* display = nullptr;
#endif
  if (!display)
    return false;

  g.display = display;
  ::wl_registry* registry = wl_display_get_registry(g.display);
  if (!registry)
    return false;

  static const ::wl_registry_listener listener = {
      onRegistryGlobal,
      onRegistryGlobalRemove,
  };
  wl_registry_add_listener(registry, &listener, &g);
  wl_display_roundtrip(g.display);
  wl_registry_destroy(registry);

  QObject::connect(qGuiApp, &QCoreApplication::aboutToQuit, qGuiApp, []() {
    auto& bg = blurGlobal();
    QMutexLocker quitLock(&bg.mutex);
    tearDownAllBackdropHostsLocked();
    if (bg.manager) {
      lerp_blur_manager_v1_destroy(bg.manager);
      bg.manager = nullptr;
    }
  });

  return g.manager != nullptr;
}

#else

bool ensureBlurManager() noexcept {
  return false;
}

#endif

class WindowBackdropHost final : public QObject {
public:
  static WindowBackdropHost* forWindow(QQuickWindow* win, bool create) {
    if (!win)
      return nullptr;
    auto& map = hosts();
    auto it = map.find(win);
    if (it != map.end())
      return it.value();
    if (!create)
      return nullptr;
    auto* host = new WindowBackdropHost(win);
    map.insert(win, host);
    return host;
  }

  void addShape(BackdropBlur* shape) {
    QMutexLocker locker(&m_mutex);
    if (!m_shapes.contains(shape))
      m_shapes.append(shape);
    locker.unlock();
    scheduleUpdate();
  }

  void removeShape(BackdropBlur* shape) {
    QMutexLocker locker(&m_mutex);
    m_shapes.removeOne(shape);
    locker.unlock();
    scheduleUpdate();
  }

  void markDirty() {
    scheduleUpdate();
  }

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == m_window.data() && event->type() == QEvent::PlatformSurface) {
      auto* pe = static_cast<QPlatformSurfaceEvent*>(event);
      if (pe->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        destroyBlurSurface();
      } else if (pe->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
        markDirty();
      }
    }
    return QObject::eventFilter(watched, event);
  }

  ~WindowBackdropHost() override {
    hosts().remove(m_windowKey);
    if (m_window) {
      m_window->removeEventFilter(this);
      disconnect(m_window, nullptr, this, nullptr);
    }
    destroyBlurSurface();
  }

#if defined(LERP_HAS_BLUR_PROTOCOL)
  static void tearDownAllLocked() {
    const auto list = hosts().values();
    for (WindowBackdropHost* host : list) {
      if (host)
        host->destroyBlurSurfaceLocked();
    }
  }
#endif

private:
  explicit WindowBackdropHost(QQuickWindow* win)
      : QObject(win)
      , m_window(win)
      , m_windowKey(win) {
    m_window->installEventFilter(this);
    // DirectConnection runs during sync after polishItems() and before swap.
    connect(m_window, &QQuickWindow::beforeSynchronizing, this, &WindowBackdropHost::syncOnRenderThread,
            Qt::DirectConnection);
    connect(m_window, &QQuickWindow::sceneGraphInvalidated, this, &WindowBackdropHost::destroyBlurSurface,
            Qt::DirectConnection);
  }

  static QHash<QQuickWindow*, WindowBackdropHost*>& hosts() {
    static QHash<QQuickWindow*, WindowBackdropHost*> h;
    return h;
  }

  void scheduleUpdate() {
    if (m_window)
      m_window->update();
  }

#if defined(LERP_HAS_BLUR_PROTOCOL)
  SampledFrame sampleLocked() const {
    SampledFrame out;
    out.variant = LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT;
    if (!m_window)
      return out;

    const QRectF winRect(0.0, 0.0, m_window->width(), m_window->height());
    out.shapes.reserve(std::min<std::size_t>(static_cast<std::size_t>(m_shapes.size()), kMaxShapes));

    for (BackdropBlur* shape : m_shapes) {
      if (out.shapes.size() >= kMaxShapes)
        break;
      if (!shape || !shape->active())
        continue;
      out.hasActiveShape = true;

      const double w = shape->width();
      const double h = shape->height();
      if (!(w > 0.0 && h > 0.0))
        continue;

      double effOpacity = 1.0;
      for (const QQuickItem* cur = shape; cur; cur = cur->parentItem()) {
        if (!cur->isVisible()) {
          effOpacity = 0.0;
          break;
        }
        effOpacity *= cur->opacity();
        if (effOpacity <= 0.01)
          break;
      }
      if (effOpacity <= 0.01)
        continue;

      auto itemSceneRect = [](const QQuickItem* item) {
        const QPointF a = item->mapToScene(QPointF(0.0, 0.0));
        const QPointF b = item->mapToScene(QPointF(item->width(), item->height()));
        return QRectF(
            std::min(a.x(), b.x()),
            std::min(a.y(), b.y()),
            std::abs(b.x() - a.x()),
            std::abs(b.y() - a.y()));
      };

      QRectF sceneRect = itemSceneRect(shape);
      if (!(sceneRect.width() > 0.0 && sceneRect.height() > 0.0))
        continue;

      const double scaleAvg = 0.5 * ((sceneRect.width() / w) + (sceneRect.height() / h));
      const double effRadius = std::max(0.0, shape->radius() * scaleAvg);

      for (const QQuickItem* cur = shape->parentItem(); cur; cur = cur->parentItem()) {
        if (cur->clip() && cur->width() > 0.0 && cur->height() > 0.0) {
          sceneRect = sceneRect.intersected(itemSceneRect(cur));
          if (sceneRect.isEmpty())
            break;
        }
      }
      if (sceneRect.isEmpty())
        continue;

      if (winRect.width() > 0.0 && winRect.height() > 0.0 && !sceneRect.intersects(winRect))
        continue;

      SampledShape sh;
      sh.x = sceneRect.x();
      sh.y = sceneRect.y();
      sh.width = sceneRect.width();
      sh.height = sceneRect.height();
      sh.radius = effRadius;
      sh.alpha = std::clamp(effOpacity, 0.0, 1.0);
      sh.order = shape->order();
      sh.seq = out.shapes.size();
      out.shapes.push_back(sh);

      if (shape->blendPrimaryK() > 0.0)
        out.blendPrimaryK = std::max(out.blendPrimaryK, shape->blendPrimaryK() * scaleAvg);
      if (shape->blendGroupK() > 0.0)
        out.blendGroupK = std::max(out.blendGroupK, shape->blendGroupK() * scaleAvg);

      if (out.variant == LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT
          && shape->variantCode() != LERP_BLUR_SURFACE_V1_VARIANT_DEFAULT) {
        out.variant = shape->variantCode();
      }
      if (shape->strength() < out.strength)
        out.strength = shape->strength();
    }

    if (out.shapes.size() > 1) {
      std::stable_sort(out.shapes.begin(), out.shapes.end(),
                       [](const SampledShape& a, const SampledShape& b) {
                         return a.order != b.order ? a.order < b.order : a.seq < b.seq;
                       });
    }

    return out;
  }
#endif

  void syncOnRenderThread() {
#if defined(LERP_HAS_BLUR_PROTOCOL)
    auto& g = blurGlobal();
    QMutexLocker globalLock(&g.mutex);
    if (!g.manager || !m_window)
      return;

    QMutexLocker locker(&m_mutex);
    ::wl_surface* surf = lerp::kit::waylandSurfaceForWindow(m_window);
    if (!surf)
      return;

    const SampledFrame frame = sampleLocked();
    if (!frame.hasActiveShape) {
      // Release the controller when all shapes are inactive so the compositor can fall back to key-color blur.
      resetBlurSurfaceLocked();
      return;
    }
    // Keep MODE_SHAPES bound even with zero visible shapes so the compositor skips key-color scanning.

    if (surf != m_boundSurface) {
      if (m_blurSurface) {
        lerp_blur_surface_v1_destroy(m_blurSurface);
        m_blurSurface = nullptr;
      }
      m_boundSurface = surf;
      m_blurSurface = lerp_blur_manager_v1_get_blur(g.manager, surf);
      m_hasSent = false;
    }

    if (!m_blurSurface)
      return;

    const quint32 resolvedVariant = frame.variant;
    const double resolvedStrength = frame.strength;

    if (m_hasSent && frame.shapes == m_lastSent && resolvedVariant == m_lastVariant
        && approxEq(resolvedStrength, m_lastStrength)
        && approxEq(frame.blendPrimaryK, m_lastBlendPrimaryK)
        && approxEq(frame.blendGroupK, m_lastBlendGroupK)) {
      return;
    }

    lerp_blur_surface_v1_set_variant(m_blurSurface, resolvedVariant);
    lerp_blur_surface_v1_set_mode(m_blurSurface, LERP_BLUR_SURFACE_V1_MODE_SHAPES);
    lerp_blur_surface_v1_set_strength(m_blurSurface, wl_fixed_from_double(resolvedStrength));
    lerp_blur_surface_v1_clear_shapes(m_blurSurface);
    for (const SampledShape& sh : frame.shapes) {
      lerp_blur_surface_v1_add_shape(
          m_blurSurface,
          wl_fixed_from_double(sh.x),
          wl_fixed_from_double(sh.y),
          wl_fixed_from_double(sh.width),
          wl_fixed_from_double(sh.height),
          wl_fixed_from_double(sh.radius),
          wl_fixed_from_double(sh.alpha));
    }
#ifdef LERP_BLUR_SURFACE_V1_SET_SHAPE_BLEND_SINCE_VERSION
    if (g.protocolVersion >= LERP_BLUR_SURFACE_V1_SET_SHAPE_BLEND_SINCE_VERSION) {
      lerp_blur_surface_v1_set_shape_blend(
          m_blurSurface,
          wl_fixed_from_double(frame.blendPrimaryK),
          wl_fixed_from_double(frame.blendGroupK));
    }
#endif

    // Let eglSwapBuffers commit both the frame and pending blur state together.
    m_lastSent = frame.shapes;
    m_lastVariant = resolvedVariant;
    m_lastStrength = resolvedStrength;
    m_lastBlendPrimaryK = frame.blendPrimaryK;
    m_lastBlendGroupK = frame.blendGroupK;
    m_hasSent = true;
#endif
  }

#if defined(LERP_HAS_BLUR_PROTOCOL)
  void resetBlurSurfaceLocked() {
    if (m_blurSurface) {
      lerp_blur_surface_v1_destroy(m_blurSurface);
      m_blurSurface = nullptr;
    }
    m_boundSurface = nullptr;
    m_hasSent = false;
    m_lastSent.clear();
  }

  void destroyBlurSurfaceLocked() {
    QMutexLocker locker(&m_mutex);
    resetBlurSurfaceLocked();
  }
#endif

  void destroyBlurSurface() {
#if defined(LERP_HAS_BLUR_PROTOCOL)
    QMutexLocker globalLock(&blurGlobal().mutex);
    destroyBlurSurfaceLocked();
#endif
  }

  QPointer<QQuickWindow> m_window;
  QQuickWindow* m_windowKey = nullptr;
  QMutex m_mutex;
  QList<BackdropBlur*> m_shapes;
#if defined(LERP_HAS_BLUR_PROTOCOL)
  ::wl_surface* m_boundSurface = nullptr;
  ::lerp_blur_surface_v1* m_blurSurface = nullptr;
  std::vector<SampledShape> m_lastSent;
  quint32 m_lastVariant = 0;
  double m_lastStrength = 1.0;
  double m_lastBlendPrimaryK = 0.0;
  double m_lastBlendGroupK = 0.0;
  bool m_hasSent = false;
#endif
};

#if defined(LERP_HAS_BLUR_PROTOCOL)
void tearDownAllBackdropHostsLocked() {
  WindowBackdropHost::tearDownAllLocked();
}
#endif

} // namespace

bool BackdropBlur::protocolAvailable() {
  return ensureBlurManager();
}

bool BackdropBlur::protocolBlendSupported() {
#if defined(LERP_HAS_BLUR_PROTOCOL) && defined(LERP_BLUR_SURFACE_V1_SET_SHAPE_BLEND_SINCE_VERSION)
  if (!ensureBlurManager())
    return false;
  auto& g = blurGlobal();
  QMutexLocker locker(&g.mutex);
  return g.protocolVersion >= LERP_BLUR_SURFACE_V1_SET_SHAPE_BLEND_SINCE_VERSION;
#else
  return false;
#endif
}

BackdropBlur::BackdropBlur(QQuickItem* parent)
    : QQuickItem(parent) {
  m_available = protocolAvailable();
  m_blendSupported = protocolBlendSupported();
  connect(this, &QQuickItem::visibleChanged, this, &BackdropBlur::notifyHostDirty);
  connect(this, &QQuickItem::opacityChanged, this, &BackdropBlur::notifyHostDirty);
  if (window() && m_active)
    syncRegistration();
}

BackdropBlur::~BackdropBlur() {
  if (m_registeredWindow) {
    if (auto* host = WindowBackdropHost::forWindow(m_registeredWindow, false))
      host->removeShape(this);
    m_registeredWindow = nullptr;
  }
}

void BackdropBlur::setActive(bool on) {
  if (m_active == on)
    return;
  m_active = on;
  syncRegistration();
  emit activeChanged();
}

void BackdropBlur::setRadius(qreal r) {
  const qreal clamped = std::max<qreal>(0.0, r);
  if (approxEq(m_radius, clamped))
    return;
  m_radius = clamped;
  notifyHostDirty();
  emit radiusChanged();
}

void BackdropBlur::setVariant(const QString& name) {
  const quint32 code = encodeVariant(name);
  if (m_variant == name && m_variantCode == code)
    return;
  m_variant = name;
  m_variantCode = code;
  notifyHostDirty();
  emit variantChanged();
}

void BackdropBlur::setStrength(qreal value) {
  const qreal clamped = std::clamp<qreal>(value, 0.0, 1.0);
  if (approxEq(m_strength, clamped))
    return;
  m_strength = clamped;
  notifyHostDirty();
  emit strengthChanged();
}

void BackdropBlur::setBlendPrimaryK(qreal value) {
  const qreal clamped = std::clamp<qreal>(value, 0.0, 128.0);
  if (approxEq(m_blendPrimaryK, clamped))
    return;
  m_blendPrimaryK = clamped;
  notifyHostDirty();
  emit blendPrimaryKChanged();
}

void BackdropBlur::setBlendGroupK(qreal value) {
  const qreal clamped = std::clamp<qreal>(value, 0.0, 128.0);
  if (approxEq(m_blendGroupK, clamped))
    return;
  m_blendGroupK = clamped;
  notifyHostDirty();
  emit blendGroupKChanged();
}

void BackdropBlur::setOrder(int value) {
  if (m_order == value)
    return;
  m_order = value;
  notifyHostDirty();
  emit orderChanged();
}

void BackdropBlur::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemSceneChange) {
    syncRegistration();
  } else if (change == ItemVisibleHasChanged || change == ItemOpacityHasChanged) {
    notifyHostDirty();
  }
}

void BackdropBlur::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  if (newGeometry != oldGeometry)
    notifyHostDirty();
}

void BackdropBlur::syncRegistration() {
  if (!m_available)
    return;

  QQuickWindow* wantWin = m_active ? window() : nullptr;
  if (m_registeredWindow == wantWin) {
    notifyHostDirty();
    return;
  }

  if (m_registeredWindow) {
    if (auto* oldHost = WindowBackdropHost::forWindow(m_registeredWindow, false))
      oldHost->removeShape(this);
    m_registeredWindow = nullptr;
  }

  if (wantWin) {
    if (auto* newHost = WindowBackdropHost::forWindow(wantWin, true)) {
      newHost->addShape(this);
      m_registeredWindow = wantWin;
    }
  }
}

void BackdropBlur::notifyHostDirty() {
  if (!m_available || !m_registeredWindow)
    return;
  if (auto* host = WindowBackdropHost::forWindow(m_registeredWindow, false))
    host->markDirty();
}

} // namespace lerp::kit
