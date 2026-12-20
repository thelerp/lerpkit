#pragma once

#include <memory>
#include <unordered_map>

#include <private/qsgrenderloop_p.h>
#include <qobject.h>
#include <qquickgraphicsconfiguration.h>
#include <qset.h>

QT_BEGIN_NAMESPACE
class QRhi;
class QOffscreenSurface;
class QQuickWindow;
class QRunnable;
class QSGContext;
class QSGRenderContext;
QT_END_NAMESPACE

namespace lerpos::runtime {

// Single-threaded, single-QRhi (and single-QSGRenderContext) Qt Quick render loop.
// All hosted QQuickWindows share one GPU context, texture atlas, glyph cache, and
// shader manager on the GUI thread with QRhiSwapChain::NoVSync paced natively by
// Wayland wl_surface.frame callbacks via window->requestUpdate().
class SharedRhiRenderLoop final : public QSGRenderLoop {
  Q_OBJECT

public:
  explicit SharedRhiRenderLoop(bool shareRenderContext = true);
  ~SharedRhiRenderLoop() override;

  void show(QQuickWindow* window) override;
  void hide(QQuickWindow* window) override;
  void windowDestroyed(QQuickWindow* window) override;

  void exposureChanged(QQuickWindow* window) override;
  QImage grab(QQuickWindow* window) override;

  void maybeUpdate(QQuickWindow* window) override;
  void update(QQuickWindow* window) override { maybeUpdate(window); }
  void handleUpdateRequest(QQuickWindow* window) override;

  void releaseResources(QQuickWindow* window) override;
  void postJob(QQuickWindow* window, QRunnable* job) override;
  void trimSharedContextCaches();
  bool prewarmRhi();

  [[nodiscard]] QAnimationDriver* animationDriver() const override { return nullptr; }
  [[nodiscard]] QSGContext* sceneGraphContext() const override;
  [[nodiscard]] QSGRenderContext* createRenderContext(QSGContext* sg) const override;

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  struct WindowData {
    QSGRenderContext* rc = nullptr;
    bool updatePending : 1 = false;
    bool swapchainOutOfDate : 1 = false;
    bool signaledInitialized : 1 = false;
    bool filterInstalled : 1 = false;
    bool preparedForRhi : 1 = false;
    bool exposed : 1 = false;
    bool swapchainJustBecameRenderable : 1 = false;
  };

  bool prepareWindow(QQuickWindow* window, WindowData* data);
  void disconnectSharedRcSignals(QQuickWindow* window = nullptr);
  static void teardownActiveOnExit();
  void registerExitTeardownRoutine();

  bool ensureRhi(QQuickWindow* window, WindowData* data);
  bool ensureSwapchain(QQuickWindow* window, WindowData* data);
  void renderWindow(QQuickWindow* window, bool inExpose = false);
  void releaseSwapchain(QQuickWindow* window);
  void releaseWindowResources(QQuickWindow* window, bool releaseContextCaches);
  void handleDeviceLoss();
  void scheduleUpdateForVisibleWindows();
  void teardownGraphics(bool deleteRenderContexts = false);

  std::unordered_map<QQuickWindow*, std::unique_ptr<WindowData>> m_windows;
  QSGContext* m_sg = nullptr;
  mutable QSet<QSGRenderContext*> m_pendingRenderContexts;
  QOffscreenSurface* m_sharedOffscreen = nullptr;
  QRhi* m_sharedRhi = nullptr;
  mutable QSGRenderContext* m_sharedRc = nullptr;
  QQuickGraphicsConfiguration m_sharedGraphicsConfig;
  QQuickWindow* m_polishingWindow = nullptr;
  int m_sharedSampleCount = 1;
  bool m_shareRenderContext = true;
  bool m_ownSharedRhi = true;
  bool m_attemptedOffscreenCreate = false;
  bool m_sharedRcInitialized = false;
  bool m_rhiDeviceLost = false;
  bool m_rhiDoomed = false;
  bool m_swRastFallbackDueToSwapchainFailure = false;
  bool m_exitTeardownRegisteredAfterInit = false;
};

SharedRhiRenderLoop* installSharedRenderLoop(bool shareRenderContext = true);
void scheduleMemoryTrim(int delayMs = 2500);

} // namespace lerpos::runtime
