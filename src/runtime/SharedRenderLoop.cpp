#include "SharedRenderLoop.hpp"
#include "SharedRenderLoopApi.hpp"

#include <QtCore/qcoreapplication.h>
#include <QtCore/qpointer.h>
#include <QtCore/qrunnable.h>
#include <QtCore/qscopeguard.h>
#include <QtCore/qtenvironmentvariables.h>
#include <QtCore/qthread.h>
#include <QtCore/qtimer.h>
#include <QtGui/qevent.h>
#include <QtGui/qguiapplication.h>
#include <QtGui/qoffscreensurface.h>
#include <QtGui/qopenglcontext.h>
#include <QtGui/qpixmapcache.h>
#include <QtGui/qsurfaceformat.h>
#include <QtQuick/private/qquickdeliveryagent_p_p.h>
#include <QtQuick/private/qquickpixmap_p.h>
#include <QtQuick/private/qquickwindow_p.h>
#include <QtQuick/private/qsgcontext_p.h>
#include <QtQuick/private/qsgdefaultrendercontext_p.h>
#include <QtQuick/private/qsgrenderer_p.h>
#include <QtQuick/private/qsgrhisupport_p.h>
#include <QtQuick/qquickwindow.h>
#include <malloc.h>
#include <rhi/qrhi.h>

#include <utility>
#include <vector>

namespace lerp::kit::runtime {

namespace {

QPointer<SharedRhiRenderLoop> g_activeSharedRenderLoop; // NOLINT

bool memStatsEnabled() {
  static const bool enabled = qEnvironmentVariableIntValue("LERPKIT_MEM_STATS") == 1;
  return enabled;
}

void ensureGlContextCurrent(QRhi* rhi) {
  if (rhi && (rhi->backend() != QRhi::OpenGLES2 || QOpenGLContext::currentContext() == nullptr)) {
    rhi->makeThreadLocalNativeContextCurrent();
  }
}

void destroyWindowSwapchain(QQuickWindowPrivate* d) {
  if (!d) return;
  delete d->swapchain;
  d->swapchain = nullptr;
  delete d->rpDescForSwapchain;
  d->rpDescForSwapchain = nullptr;
  delete d->depthStencilForSwapchain;
  d->depthStencilForSwapchain = nullptr;
  d->hasActiveSwapchain = false;
  d->hasRenderableSwapchain = false;
  d->swapchainJustBecameRenderable = false;
}

} // namespace

void SharedRhiRenderLoop::teardownActiveOnExit() {
  if (g_activeSharedRenderLoop) {
    g_activeSharedRenderLoop->teardownGraphics(false);
  }
}

SharedRhiRenderLoop::SharedRhiRenderLoop(bool shareRenderContext)
    : m_sg(QSGContext::createDefaultContext())
    , m_shareRenderContext(shareRenderContext) {
  g_activeSharedRenderLoop = this;
  qAddPostRoutine(&SharedRhiRenderLoop::teardownActiveOnExit);
}

SharedRhiRenderLoop::~SharedRhiRenderLoop() {
  if (g_activeSharedRenderLoop == this) {
    g_activeSharedRenderLoop = nullptr;
  }
  teardownGraphics(true);
  delete m_sharedOffscreen;
  m_sharedOffscreen = nullptr;
  delete m_sg;
  m_sg = nullptr;
}

void SharedRhiRenderLoop::registerExitTeardownRoutine() {
  if (m_exitTeardownRegisteredAfterInit) return;
  m_exitTeardownRegisteredAfterInit = true;
  // Post-routines run LIFO; registering after QRhi init guarantees we tear down
  // GPU resources before Qt's QPA display teardown runs.
  qAddPostRoutine(&SharedRhiRenderLoop::teardownActiveOnExit);
}

void SharedRhiRenderLoop::disconnectSharedRcSignals(QQuickWindow* window) {
  if (!m_shareRenderContext || !m_sharedRc) return;
  if (window) {
    QObject::disconnect(m_sharedRc, &QSGRenderContext::initialized, window, &QQuickWindow::sceneGraphInitialized);
    QObject::disconnect(m_sharedRc, &QSGRenderContext::invalidated, window, &QQuickWindow::sceneGraphInvalidated);
    return;
  }
  for (const auto& [win, data] : m_windows) {
    Q_UNUSED(data);
    if (win) {
      QObject::disconnect(m_sharedRc, &QSGRenderContext::initialized, win, &QQuickWindow::sceneGraphInitialized);
      QObject::disconnect(m_sharedRc, &QSGRenderContext::invalidated, win, &QQuickWindow::sceneGraphInvalidated);
    }
  }
}

bool SharedRhiRenderLoop::prepareWindow(QQuickWindow* window, WindowData* data) {
  if (!data->filterInstalled) {
    window->installEventFilter(this);
    data->filterInstalled = true;
  }
  if (!data->preparedForRhi) {
    auto* cd = QQuickWindowPrivate::get(window);
    if (!cd->context) {
      cd->context = createRenderContext(m_sg);
    }
    data->rc = cd->context;
    disconnectSharedRcSignals(window);

    QSGRhiSupport::instance()->prepareWindowForRhi(window);
    if (!window->handle()) {
      window->create();
    }
    if (!window->handle()) return false;
    data->preparedForRhi = true;
  }

  if (!m_attemptedOffscreenCreate) {
    m_attemptedOffscreenCreate = true;
    if (QSGRhiSupport::instance()->rhiBackend() == QRhi::OpenGLES2) {
      auto* offscreen = new QOffscreenSurface();
      offscreen->setFormat(window->requestedFormat());
      offscreen->create();
      if (offscreen->isValid()) {
        m_sharedOffscreen = offscreen;
      } else {
        delete offscreen;
      }
    }
  }
  return true;
}

void SharedRhiRenderLoop::show(QQuickWindow* window) {
  auto it = m_windows.find(window);
  if (it == m_windows.end()) {
    auto data = std::make_unique<WindowData>();
    auto* ptr = data.get();
    m_windows.emplace(window, std::move(data));
    prepareWindow(window, ptr);
    it = m_windows.find(window);
  } else {
    prepareWindow(window, it->second.get());
  }

  if (it != m_windows.end() && window->isExposed()) {
    it->second->exposed = true;
    maybeUpdate(window);
  }
}

void SharedRhiRenderLoop::hide(QQuickWindow* window) {
  auto it = m_windows.find(window);
  if (it != m_windows.end()) {
    it->second->updatePending = false;
    if (!window->isVisible() || !window->isExposed()) {
      it->second->exposed = false;
      it->second->swapchainOutOfDate = false;
      it->second->swapchainJustBecameRenderable = false;
    }
  }
  if (!window->isVisible() || !window->isExposed()) {
    releaseResources(window);
    releaseSwapchain(window);
    scheduleMemoryTrim(8000);
  }
}

void SharedRhiRenderLoop::releaseSwapchain(QQuickWindow* window) {
  if (!window || !m_sharedRhi) return;
  auto* d = QQuickWindowPrivate::get(window);
  if (!d || (!d->swapchain && !d->rpDescForSwapchain && !d->depthStencilForSwapchain)) return;
  ensureGlContextCurrent(m_sharedRhi);
  destroyWindowSwapchain(d);
}

void SharedRhiRenderLoop::releaseWindowResources(QQuickWindow* window, bool releaseContextCaches) {
  if (!window) return;
  auto* d = QQuickWindowPrivate::get(window);
  if (!d) return;

  if (m_sharedRhi) ensureGlContextCurrent(m_sharedRhi);
  d->cleanupNodesOnShutdown();
  delete d->renderer;
  d->renderer = nullptr;

  if (releaseContextCaches && d->context && d->context->isValid()) {
    emit d->context->releaseCachedResourcesRequested();
  }
}

void SharedRhiRenderLoop::windowDestroyed(QQuickWindow* window) {
  auto it = m_windows.find(window);
  if (it == m_windows.end()) return;

  auto data = std::move(it->second);
  m_windows.erase(it);
  if (data->filterInstalled) {
    window->removeEventFilter(this);
  }

  auto* d = QQuickWindowPrivate::get(window);
  if (d) {
    if (m_sharedRhi) ensureGlContextCurrent(m_sharedRhi);
    d->cleanupNodesOnShutdown();
    delete d->renderer;
    d->renderer = nullptr;
    destroyWindowSwapchain(d);
    if (m_shareRenderContext && d->context == m_sharedRc) {
      d->context = nullptr;
    }
    d->rhi = nullptr;
  }

  if (data->signaledInitialized) {
    emit window->sceneGraphInvalidated();
  }

  if (!m_shareRenderContext && data->rc) {
    if (data->rc->isValid()) {
      if (m_sharedRhi) ensureGlContextCurrent(m_sharedRhi);
      data->rc->invalidate();
    }
    m_pendingRenderContexts.remove(data->rc);
    delete data->rc;
  }

  if (m_windows.empty()) {
    scheduleMemoryTrim(1500);
  }
}

void SharedRhiRenderLoop::teardownGraphics(bool deleteRenderContexts) {
  if (!m_sharedRhi && !m_sharedRc && m_pendingRenderContexts.isEmpty()) return;

  if (m_sharedRhi) ensureGlContextCurrent(m_sharedRhi);

  for (auto& [window, data] : m_windows) {
    auto* d = QQuickWindowPrivate::get(window);
    if (d) {
      d->cleanupNodesOnShutdown();
      delete d->renderer;
      d->renderer = nullptr;
      destroyWindowSwapchain(d);
      if (deleteRenderContexts && m_shareRenderContext && d->context == m_sharedRc) {
        d->context = nullptr;
      }
      d->rhi = nullptr;
    }
    if (data->signaledInitialized) {
      data->signaledInitialized = false;
      emit window->sceneGraphInvalidated();
    }
    if (!m_shareRenderContext && data->rc) {
      if (data->rc->isValid()) data->rc->invalidate();
      if (deleteRenderContexts) {
        m_pendingRenderContexts.remove(data->rc);
        delete data->rc;
        data->rc = nullptr;
      }
    }
    data->swapchainOutOfDate = false;
    data->swapchainJustBecameRenderable = false;
  }

  if (m_sharedRc) {
    disconnectSharedRcSignals();
    if (m_sharedRc->isValid()) m_sharedRc->invalidate();
    if (deleteRenderContexts) {
      m_pendingRenderContexts.remove(m_sharedRc);
      delete m_sharedRc;
      m_sharedRc = nullptr;
    }
    m_sharedRcInitialized = false;
  }

  if (deleteRenderContexts) {
    for (QSGRenderContext* rc : std::as_const(m_pendingRenderContexts)) {
      if (rc && rc->isValid()) rc->invalidate();
      delete rc;
    }
    m_pendingRenderContexts.clear();
  }

  if (m_sharedRhi) {
    if (m_ownSharedRhi) {
      QSGRhiSupport::instance()->destroyRhi(m_sharedRhi, m_sharedGraphicsConfig);
    }
    m_sharedRhi = nullptr;
    m_ownSharedRhi = true;
  }
}

void SharedRhiRenderLoop::scheduleUpdateForVisibleWindows() {
  for (auto& [window, data] : m_windows) {
    if (window->isVisible() && window->isExposed()) {
      data->exposed = true;
      data->swapchainJustBecameRenderable = true;
      maybeUpdate(window);
    }
  }
}

void SharedRhiRenderLoop::handleDeviceLoss() {
  qWarning("SharedRhiRenderLoop: graphics device lost, tearing down shared RHI");
  m_rhiDeviceLost = true;
  teardownGraphics(false);
  scheduleUpdateForVisibleWindows();
}

bool SharedRhiRenderLoop::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::PlatformSurface) {
    auto* surfaceEv = static_cast<QPlatformSurfaceEvent*>(event);
    if (surfaceEv->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
      if (auto* w = qobject_cast<QQuickWindow*>(watched)) {
        if (auto it = m_windows.find(w); it != m_windows.end()) {
          it->second->exposed = false;
          it->second->updatePending = false;
          it->second->swapchainOutOfDate = false;
          it->second->swapchainJustBecameRenderable = false;
          it->second->preparedForRhi = false;
        }
        releaseSwapchain(w);
      }
    }
  }
  return QObject::eventFilter(watched, event);
}

bool SharedRhiRenderLoop::ensureRhi(QQuickWindow* window, WindowData* data) {
  auto* cd = QQuickWindowPrivate::get(window);
  auto* rhiSupport = QSGRhiSupport::instance();

  if (!m_sharedRhi) {
    auto rhiResult = rhiSupport->createRhi(window, m_sharedOffscreen, m_swRastFallbackDueToSwapchainFailure);
    m_sharedRhi = rhiResult.rhi;
    m_ownSharedRhi = rhiResult.own;
    if (!m_sharedRhi) {
      if (!m_rhiDeviceLost) {
        m_rhiDoomed = true;
        handleContextCreationFailure(window);
      }
      return false;
    }
    m_sharedGraphicsConfig = window->graphicsConfiguration();
    m_sharedRhi->makeThreadLocalNativeContextCurrent();
    m_sharedSampleCount = rhiSupport->chooseSampleCountForWindowWithRhi(window, m_sharedRhi);
  }

  const bool needsRcInit = data->rc && !data->rc->isValid();
  if (needsRcInit || !cd->swapchain) {
    m_sharedRhi->makeThreadLocalNativeContextCurrent();
  }
  cd->rhi = m_sharedRhi;

  if (data->rc) {
    if (!data->rc->isValid()) {
      if (m_shareRenderContext) disconnectSharedRcSignals();
      QSGDefaultRenderContext::InitParams rcParams;
      rcParams.rhi = m_sharedRhi;
      rcParams.sampleCount = m_sharedSampleCount;
      rcParams.initialSurfacePixelSize = window->size() * window->effectiveDevicePixelRatio();
      rcParams.maybeSurface = window;
      data->rc->initialize(&rcParams);
      if (m_shareRenderContext) {
        m_sharedRcInitialized = true;
        if (!data->signaledInitialized) {
          data->signaledInitialized = true;
          emit window->sceneGraphInitialized();
        }
      } else {
        data->signaledInitialized = true;
      }
    } else if (!data->signaledInitialized) {
      data->signaledInitialized = true;
      emit window->sceneGraphInitialized();
    }
  }

  // sceneGraphInitialized() may have destroyed/removed the window synchronously.
  if (!m_windows.contains(window)) return false;

  m_rhiDeviceLost = false;
  registerExitTeardownRoutine();

  if (!cd->swapchain) {
    QRhiSwapChain::Flags flags = QRhiSwapChain::UsedAsTransferSource | QRhiSwapChain::NoVSync;
    const bool userOpaque = window->property("_qs_opaque").toBool();
    if (window->requestedFormat().alphaBufferSize() > 0 && !userOpaque) {
      flags |= QRhiSwapChain::SurfaceHasPreMulAlpha;
    }

    cd->swapchain = m_sharedRhi->newSwapChain();
    static const bool depthBufferEnabled = qEnvironmentVariableIsEmpty("QSG_NO_DEPTH_BUFFER");
    if (depthBufferEnabled) {
      cd->depthStencilForSwapchain = m_sharedRhi->newRenderBuffer(
          QRhiRenderBuffer::DepthStencil,
          QSize(),
          m_sharedSampleCount,
          QRhiRenderBuffer::UsedWithSwapChainOnly);
      cd->swapchain->setDepthStencil(cd->depthStencilForSwapchain);
    }
    cd->swapchain->setWindow(window);
    rhiSupport->applySwapChainFormat(cd->swapchain, window);
    cd->swapchain->setSampleCount(m_sharedSampleCount);
    cd->swapchain->setFlags(flags);
    cd->rpDescForSwapchain = cd->swapchain->newCompatibleRenderPassDescriptor();
    cd->swapchain->setRenderPassDescriptor(cd->rpDescForSwapchain);
  }

  return true;
}

bool SharedRhiRenderLoop::ensureSwapchain(QQuickWindow* window, WindowData* data) {
  auto* cd = QQuickWindowPrivate::get(window);
  if (!cd->swapchain) return false;

  const QSize effectiveOutputSize = cd->swapchain->surfacePixelSize();
  if (effectiveOutputSize.isEmpty()) {
    cd->hasRenderableSwapchain = false;
    return false;
  }

  const QSize previousOutputSize = cd->swapchain->currentPixelSize();
  if (!cd->hasActiveSwapchain || previousOutputSize != effectiveOutputSize
      || data->swapchainJustBecameRenderable || cd->swapchainJustBecameRenderable
      || data->swapchainOutOfDate) {
    cd->hasActiveSwapchain = cd->swapchain->createOrResize();
    if (!cd->hasActiveSwapchain) {
      cd->hasRenderableSwapchain = false;
      if (m_sharedRhi->isDeviceLost()) {
        handleDeviceLoss();
        return false;
      }
      if (previousOutputSize.isEmpty() && !m_swRastFallbackDueToSwapchainFailure
          && QSGRhiSupport::instance()->attemptReinitWithSwRastUponFail()) {
        m_swRastFallbackDueToSwapchainFailure = true;
        teardownGraphics(false);
        scheduleUpdateForVisibleWindows();
        return false;
      }
      qWarning("SharedRhiRenderLoop: failed to build or resize swapchain for %p", static_cast<void*>(window));
      return false;
    }
    cd->swapchainJustBecameRenderable = false;
    data->swapchainJustBecameRenderable = false;
    data->swapchainOutOfDate = false;
    cd->hasRenderableSwapchain = true;
    if (memStatsEnabled()) {
      qInfo().nospace() << "[shared-rhi] swapchain ready win=" << static_cast<void*>(window)
                        << " title=\"" << window->title() << "\" size=" << effectiveOutputSize.width()
                        << "x" << effectiveOutputSize.height()
                        << " totalWindows=" << m_windows.size();
    }
  }
  return true;
}

void SharedRhiRenderLoop::renderWindow(QQuickWindow* window, bool /*inExpose*/) {
  if (m_rhiDoomed) return;

  auto it = m_windows.find(window);
  if (it == m_windows.end()) return;
  WindowData* data = it->second.get();

  auto* cd = QQuickWindowPrivate::get(window);
  if (!cd->isRenderable() || !window->isExposed() || !data->exposed) return;

  data->updatePending = false;
  if (!prepareWindow(window, data)) return;

  {
    QQuickWindow* prevPolishing = std::exchange(m_polishingWindow, window);
    auto restore = qScopeGuard([this, prevPolishing]() { m_polishingWindow = prevPolishing; });
    cd->deliveryAgentPrivate()->flushFrameSynchronousEvents(window);
    if (!m_windows.contains(window)) return;
    cd->polishItems();
  }

  emit window->afterAnimating();
  it = m_windows.find(window);
  if (it == m_windows.end()) return;
  data = it->second.get();
  if (!cd->isRenderable() || !window->isExposed() || !data->exposed) return;

  if (!ensureRhi(window, data)) return;
  it = m_windows.find(window);
  if (it == m_windows.end()) return;
  data = it->second.get();
  if (!ensureSwapchain(window, data)) return;

  emit window->beforeFrameBegin();
  if (!m_windows.contains(window)) return;

  const QRhi::FrameOpResult beginRes = m_sharedRhi->beginFrame(cd->swapchain);
  if (beginRes != QRhi::FrameOpSuccess) {
    emit window->afterFrameEnd();
    if (beginRes == QRhi::FrameOpDeviceLost) {
      handleDeviceLoss();
    } else if (beginRes == QRhi::FrameOpSwapChainOutOfDate) {
      data->swapchainOutOfDate = true;
      maybeUpdate(window);
    }
    return;
  }

  ensureGlContextCurrent(m_sharedRhi);
  cd->syncSceneGraph();
  if (data->rc) data->rc->endSync();
  cd->renderSceneGraph();

  const QRhi::FrameOpResult endRes = m_sharedRhi->endFrame(cd->swapchain);
  emit window->afterFrameEnd();
  emit window->frameSwapped();

  if (endRes == QRhi::FrameOpDeviceLost) {
    handleDeviceLoss();
    return;
  }
  if (endRes == QRhi::FrameOpSwapChainOutOfDate) {
    if (auto wit = m_windows.find(window); wit != m_windows.end()) {
      wit->second->swapchainOutOfDate = true;
      maybeUpdate(window);
    }
    return;
  }

  if (auto wit = m_windows.find(window); wit != m_windows.end() && wit->second->updatePending) {
    maybeUpdate(window);
  }
}

void SharedRhiRenderLoop::exposureChanged(QQuickWindow* window) {
  auto it = m_windows.find(window);
  if (it == m_windows.end()) return;
  WindowData* data = it->second.get();

  if (!window->isExposed()) {
    data->exposed = false;
    data->updatePending = false;
    data->swapchainOutOfDate = false;
    data->swapchainJustBecameRenderable = false;
    releaseResources(window);
    releaseSwapchain(window);
    return;
  }

  if (!data->exposed) {
    data->exposed = true;
    data->swapchainJustBecameRenderable = true;
  }
  data->updatePending = true;
  renderWindow(window, true);
}

QImage SharedRhiRenderLoop::grab(QQuickWindow* window) {
  auto it = m_windows.find(window);
  if (it == m_windows.end() || !window->handle()) return {};
  WindowData* data = it->second.get();

  if (!prepareWindow(window, data)) return {};

  auto* cd = QQuickWindowPrivate::get(window);
  {
    QQuickWindow* prevPolishing = std::exchange(m_polishingWindow, window);
    auto restore = qScopeGuard([this, prevPolishing]() { m_polishingWindow = prevPolishing; });
    cd->polishItems();
  }

  it = m_windows.find(window);
  if (it == m_windows.end() || !window->handle()) return {};
  data = it->second.get();

  if (!ensureRhi(window, data)) return {};
  it = m_windows.find(window);
  if (it == m_windows.end()) return {};
  data = it->second.get();
  if (!ensureSwapchain(window, data)) return {};

  emit window->beforeFrameBegin();
  if (!m_windows.contains(window)) return {};

  const QRhi::FrameOpResult beginRes = m_sharedRhi->beginFrame(cd->swapchain);
  if (beginRes != QRhi::FrameOpSuccess) {
    emit window->afterFrameEnd();
    if (beginRes == QRhi::FrameOpDeviceLost) handleDeviceLoss();
    else if (beginRes == QRhi::FrameOpSwapChainOutOfDate) {
      data->swapchainOutOfDate = true;
      maybeUpdate(window);
    }
    return {};
  }

  ensureGlContextCurrent(m_sharedRhi);
  cd->syncSceneGraph();
  if (data->rc) data->rc->endSync();
  cd->renderSceneGraph();

  QImage img = QSGRhiSupport::instance()->grabAndBlockInCurrentFrame(
      m_sharedRhi, cd->swapchain->currentFrameCommandBuffer());
  const QRhi::FrameOpResult endRes = m_sharedRhi->endFrame(cd->swapchain, QRhi::SkipPresent);
  emit window->afterFrameEnd();
  if (endRes == QRhi::FrameOpDeviceLost) {
    handleDeviceLoss();
    return {};
  }
  if (!img.isNull()) {
    img.setDevicePixelRatio(window->effectiveDevicePixelRatio());
  }
  return img;
}

void SharedRhiRenderLoop::maybeUpdate(QQuickWindow* window) {
  if (QThread::currentThread() != thread()) {
    QPointer<QQuickWindow> guard(window);
    QMetaObject::invokeMethod(
        this,
        [this, guard]() {
          if (guard) maybeUpdate(guard.data());
        },
        Qt::QueuedConnection);
    return;
  }

  auto it = m_windows.find(window);
  if (it == m_windows.end()) return;

  auto* cd = QQuickWindowPrivate::get(window);
  if (!cd->isRenderable() || !window->isExposed() || !it->second->exposed) return;

  it->second->updatePending = true;
  if (m_polishingWindow == window) return;
  window->requestUpdate();
}

void SharedRhiRenderLoop::handleUpdateRequest(QQuickWindow* window) {
  renderWindow(window, false);
}

QSGContext* SharedRhiRenderLoop::sceneGraphContext() const {
  return m_sg;
}

QSGRenderContext* SharedRhiRenderLoop::createRenderContext(QSGContext* sg) const {
  if (m_shareRenderContext) {
    if (!m_sharedRc) {
      m_sharedRc = sg->createRenderContext();
    }
    return m_sharedRc;
  }
  QSGRenderContext* rc = sg->createRenderContext();
  m_pendingRenderContexts.insert(rc);
  return rc;
}

void SharedRhiRenderLoop::releaseResources(QQuickWindow* w) {
  if (!m_windows.contains(w)) return;
  auto* d = QQuickWindowPrivate::get(w);
  if (!d) return;

  bool releaseContextCaches = false;
  if (d->context) {
    if (!m_shareRenderContext) {
      releaseContextCaches = true;
    } else {
      releaseContextCaches = true;
      for (const auto& [win, data] : m_windows) {
        Q_UNUSED(data);
        if (win != w && win->isVisible()) {
          releaseContextCaches = false;
          break;
        }
      }
    }
  }
  releaseWindowResources(w, releaseContextCaches);
}

void SharedRhiRenderLoop::postJob(QQuickWindow* /*window*/, QRunnable* job) {
  if (!job) return;
  if (m_sharedRhi) ensureGlContextCurrent(m_sharedRhi);
  job->run();
  if (job->autoDelete()) delete job;
}

void SharedRhiRenderLoop::trimSharedContextCaches() {
  if (!m_shareRenderContext || !m_sharedRc || !m_sharedRcInitialized) return;
  for (const auto& [win, data] : m_windows) {
    Q_UNUSED(win);
    if (data && data->updatePending) return;
  }
  if (m_sharedRhi) ensureGlContextCurrent(m_sharedRhi);
  if (m_sharedRc->isValid()) {
    emit m_sharedRc->releaseCachedResourcesRequested();
  }
}

bool SharedRhiRenderLoop::prewarmRhi() {
  if (m_rhiDoomed || m_sharedRhi) return m_sharedRhi != nullptr;

  auto* rhiSupport = QSGRhiSupport::instance();
  const bool needsOffscreen = (rhiSupport->rhiBackend() == QRhi::OpenGLES2);
  if (!m_attemptedOffscreenCreate) {
    m_attemptedOffscreenCreate = true;
    if (needsOffscreen) {
      auto* offscreen = new QOffscreenSurface();
      offscreen->setFormat(m_sg->defaultSurfaceFormat());
      offscreen->create();
      if (offscreen->isValid()) {
        m_sharedOffscreen = offscreen;
      } else {
        delete offscreen;
      }
    }
  }
  if (needsOffscreen && !m_sharedOffscreen) return false;

  QQuickWindow dummy;
  dummy.setFormat(m_sg->defaultSurfaceFormat());
  rhiSupport->prepareWindowForRhi(&dummy);
  disconnectSharedRcSignals(&dummy);

  if (m_shareRenderContext && !m_sharedRc) {
    m_sharedRc = m_sg->createRenderContext();
    m_pendingRenderContexts.insert(m_sharedRc);
  }

  auto rhiResult = rhiSupport->createRhi(&dummy, m_sharedOffscreen, false);
  m_sharedRhi = rhiResult.rhi;
  m_ownSharedRhi = rhiResult.own;
  if (!m_sharedRhi) return false;

  m_sharedGraphicsConfig = dummy.graphicsConfiguration();
  m_sharedRhi->makeThreadLocalNativeContextCurrent();
  m_sharedSampleCount = rhiSupport->chooseSampleCountForWindowWithRhi(&dummy, m_sharedRhi);

  if (m_sharedRc && !m_sharedRc->isValid()) {
    QSGDefaultRenderContext::InitParams rcParams;
    rcParams.rhi = m_sharedRhi;
    rcParams.sampleCount = m_sharedSampleCount;
    rcParams.initialSurfacePixelSize = QSize(1024, 1024);
    rcParams.maybeSurface = m_sharedOffscreen;
    m_sharedRc->initialize(&rcParams);
  }

  m_sharedRcInitialized = (m_sharedRc && m_sharedRc->isValid());
  m_pendingRenderContexts.remove(m_sharedRc);
  registerExitTeardownRoutine();
  return true;
}

SharedRhiRenderLoop* installSharedRenderLoop(bool shareRenderContext) {
  auto* loop = new SharedRhiRenderLoop(shareRenderContext);
  QSGRenderLoop::setInstance(loop);
  return loop;
}

void installSharedRenderLoopShim(bool shareRenderContext, bool prewarm) {
  if (!g_activeSharedRenderLoop) {
    (void)installSharedRenderLoop(shareRenderContext);
  }
  if (prewarm && g_activeSharedRenderLoop) {
    g_activeSharedRenderLoop->prewarmRhi();
  }
}

void scheduleMemoryTrim(int delayMs) {
  QObject* owner = QCoreApplication::instance();
  if (!owner) return;
  static QTimer* trimTimer = nullptr;
  if (!trimTimer) {
    trimTimer = new QTimer(owner);
    trimTimer->setSingleShot(true);
    QObject::connect(trimTimer, &QTimer::timeout, owner, []() {
      QPixmapCache::clear();
      QQuickPixmap::purgeCache();
      if (g_activeSharedRenderLoop) {
        g_activeSharedRenderLoop->trimSharedContextCaches();
      }
      ::malloc_trim(0);
    });
  }
  trimTimer->start(delayMs);
}

} // namespace lerp::kit::runtime
