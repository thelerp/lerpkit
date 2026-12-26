#pragma once

#include <QEasingCurve>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QRectF>
#include <QVector>

#include <functional>

class QVariantAnimation;

namespace lerp::kit {

namespace motion {

// Pure, allocation-free easing & physics helpers (100% unit-testable).
[[nodiscard]] qreal clamp01(qreal v) noexcept;
[[nodiscard]] qreal lerpVal(qreal a, qreal b, qreal t) noexcept;
[[nodiscard]] QRectF lerpRect(const QRectF& a, const QRectF& b, qreal t) noexcept;
[[nodiscard]] qreal smoothstep(qreal edge0, qreal edge1, qreal x) noexcept;
[[nodiscard]] qreal outCubic(qreal t) noexcept;
[[nodiscard]] qreal outQuint(qreal t) noexcept;
[[nodiscard]] qreal outExpo(qreal t) noexcept;

// Critically / underdamped analytical harmonic spring evaluated at normalized t in [0, 1].
[[nodiscard]] qreal dampedSpring(qreal t, qreal dampingRatio = 0.82, qreal omega = 14.0) noexcept;

// Frame-rate-independent exponential smoothing step.
[[nodiscard]] qreal expSmooth(qreal current, qreal target, qreal dtSec, qreal speedPerSec) noexcept;

struct SmoothScalar {
  qreal value = 0.0;
  qreal target = 0.0;
  qreal speed = 18.0; // exponential rate (1/sec)
  qreal epsilon = 0.002;

  void snap(qreal v) noexcept {
    value = v;
    target = v;
  }

  // Returns true if value is still moving toward target.
  bool step(qreal dtSec, bool reduceMotion = false) noexcept;
};

// Reusable multi-hop launch bounce curve (e.g., Dock icon launch animation).
class BounceTrack final {
public:
  void start(qint64 startMs, int hops = 3, int hopMs = 460, qreal peakPx = 16.0) noexcept;
  void stop() noexcept { m_active = false; }
  [[nodiscard]] bool isActive() const noexcept { return m_active; }

  // Samples vertical lift in [0, peakPx] at nowMs; auto-deactivates when done.
  [[nodiscard]] qreal sample(qint64 nowMs) noexcept;

private:
  bool m_active = false;
  qint64 m_startMs = 0;
  int m_hops = 3;
  int m_hopMs = 460;
  qreal m_peakPx = 16.0;
};

} // namespace motion

// Reusable vsync-locked reveal/dismiss transition controller for shell overlays.
// Handles mid-close reversal (resumeIfClosing), reduceMotion instant snapping,
// and safe teardown without manual QVariantAnimation plumbing in every window.
class OverlayTransition final : public QObject {
  Q_OBJECT

public:
  explicit OverlayTransition(QObject* parent = nullptr);
  ~OverlayTransition() override;

  void setOpenTiming(int durationMs, QEasingCurve::Type easing = QEasingCurve::OutExpo) noexcept;
  void setCloseTiming(int durationMs, QEasingCurve::Type easing = QEasingCurve::OutCubic) noexcept;

  void open(bool reduceMotion, bool resumeIfClosing = true);
  void close(bool reduceMotion);
  void snap(qreal value) noexcept;
  void stop() noexcept;

  [[nodiscard]] qreal value() const noexcept { return m_value; }
  [[nodiscard]] bool isClosing() const noexcept { return m_closing; }
  [[nodiscard]] bool isRunning() const noexcept;

  std::function<void(qreal t, bool closing)> onStep;
  std::function<void()> onCloseFinished;

private:
  QVariantAnimation* m_anim = nullptr;
  int m_openMs = 320;
  int m_closeMs = 150;
  QEasingCurve::Type m_openEase = QEasingCurve::OutExpo;
  QEasingCurve::Type m_closeEase = QEasingCurve::OutCubic;
  qreal m_value = 0.0;
  bool m_closing = false;
};

// Reusable staggered entrance choreography for tiled overlays (e.g. Control Center).
class StaggerChoreographer final : public QObject {
  Q_OBJECT

public:
  struct Entry {
    QPointer<QQuickItem> item;
    qreal baseY = 0.0;
    int delayMs = 0;
    int durationMs = 400;
    qreal slideOffset = 14.0;
    bool scaleEffect = true;
  };

  explicit StaggerChoreographer(QObject* parent = nullptr);
  ~StaggerChoreographer() override;

  void clear();
  void add(const Entry& entry);
  void setRestScale(qreal scale) noexcept { m_restScale = scale; }
  void start(bool reduceMotion);
  void stop();
  void snapToRest();
  [[nodiscard]] bool isRunning() const noexcept;

private:
  void evaluate(qreal elapsedMs);

  QVariantAnimation* m_anim = nullptr;
  QVector<Entry> m_entries;
  qreal m_restScale = 1.0;
};

} // namespace lerp::kit
