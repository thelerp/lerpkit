#include "lerp/kit/Motion.hpp"

#include <QSignalBlocker>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

namespace {

// Changing the endpoints of a stopped animation can still emit valueChanged
// at the old playhead. Keep those intermediate values out of the callbacks.
void configureAnimation(QVariantAnimation* animation, int duration, QEasingCurve::Type easing, qreal from,
                        qreal to) {
  const QSignalBlocker guard(animation);
  animation->setCurrentTime(0);
  animation->setDuration(duration);
  animation->setEasingCurve(easing);
  animation->setStartValue(from);
  animation->setEndValue(to);
}

} // namespace

namespace motion {

qreal clamp01(qreal v) noexcept {
  return std::clamp<qreal>(v, 0.0, 1.0);
}

qreal lerpVal(qreal a, qreal b, qreal t) noexcept {
  return a + (b - a) * t;
}

QRectF lerpRect(const QRectF& a, const QRectF& b, qreal t) noexcept {
  return QRectF(lerpVal(a.x(), b.x(), t), lerpVal(a.y(), b.y(), t), lerpVal(a.width(), b.width(), t),
                lerpVal(a.height(), b.height(), t));
}

qreal smoothstep(qreal edge0, qreal edge1, qreal x) noexcept {
  if (edge1 <= edge0) return x >= edge1 ? 1.0 : 0.0;
  const qreal u = clamp01((x - edge0) / (edge1 - edge0));
  return u * u * (3.0 - 2.0 * u);
}

qreal outCubic(qreal t) noexcept {
  const qreal inv = 1.0 - clamp01(t);
  return 1.0 - inv * inv * inv;
}

qreal outQuint(qreal t) noexcept {
  const qreal inv = 1.0 - clamp01(t);
  const qreal inv2 = inv * inv;
  return 1.0 - inv2 * inv2 * inv;
}

qreal outExpo(qreal t) noexcept {
  const qreal c = clamp01(t);
  return (c >= 1.0) ? 1.0 : (1.0 - std::pow(2.0, -10.0 * c));
}

qreal dampedSpring(qreal t, qreal dampingRatio, qreal omega) noexcept {
  const qreal u = clamp01(t);
  if (u <= 0.0) return 0.0;
  if (u >= 1.0) return 1.0;
  const qreal zeta = std::max<qreal>(0.05, dampingRatio);
  const qreal w = std::max<qreal>(1.0, omega);
  const qreal decay = std::exp(-zeta * w * u);
  if (zeta < 1.0) {
    const qreal wd = w * std::sqrt(1.0 - zeta * zeta);
    const qreal val = 1.0 - decay * (std::cos(wd * u) + (zeta * w / wd) * std::sin(wd * u));
    return val;
  }
  return 1.0 - decay * (1.0 + w * u);
}

qreal expSmooth(qreal current, qreal target, qreal dtSec, qreal speedPerSec) noexcept {
  if (dtSec <= 0.0 || speedPerSec <= 0.0) return current;
  const qreal alpha = 1.0 - std::exp(-speedPerSec * dtSec);
  return current + (target - current) * alpha;
}

bool SmoothScalar::step(qreal dtSec, bool reduceMotion) noexcept {
  if (reduceMotion || std::abs(target - value) <= epsilon) {
    value = target;
    return false;
  }
  value = expSmooth(value, target, dtSec, speed);
  if (std::abs(target - value) <= epsilon) {
    value = target;
    return false;
  }
  return true;
}

void BounceTrack::start(qint64 startMs, int hops, int hopMs, qreal peakPx) noexcept {
  m_active = true;
  m_startMs = startMs;
  m_hops = std::max(1, hops);
  m_hopMs = std::max(80, hopMs);
  m_peakPx = std::max<qreal>(0.0, peakPx);
}

qreal BounceTrack::sample(qint64 nowMs) noexcept {
  if (!m_active) return 0.0;
  const qint64 elapsed = nowMs - m_startMs;
  const qint64 totalMs = static_cast<qint64>(m_hops) * static_cast<qint64>(m_hopMs);
  if (elapsed < 0) return 0.0;
  if (elapsed >= totalMs) {
    m_active = false;
    return 0.0;
  }
  const int hop = static_cast<int>(elapsed / m_hopMs);
  const qreal u = static_cast<qreal>(elapsed % m_hopMs) / static_cast<qreal>(m_hopMs);
  const qreal decay = std::pow(0.68, static_cast<qreal>(hop));
  // Parabolic rise/fall arc per hop (OutQuad up, InQuad down).
  const qreal arc =
      (u < 0.48) ? (1.0 - std::pow(1.0 - (u / 0.48), 2.0)) : (1.0 - std::pow((u - 0.48) / 0.52, 2.0));
  return m_peakPx * decay * std::clamp<qreal>(arc, 0.0, 1.0);
}

} // namespace motion

OverlayTransition::OverlayTransition(QObject* parent) : QObject(parent), m_anim(new QVariantAnimation(this)) {
  connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
    m_value = motion::clamp01(val.toReal());
    if (onStep) onStep(m_value, m_closing);
  });
  connect(m_anim, &QVariantAnimation::finished, this, [this]() {
    if (m_closing) {
      m_closing = false;
      m_value = 0.0;
      if (onCloseFinished) onCloseFinished();
    }
  });
}

OverlayTransition::~OverlayTransition() {
  if (m_anim) m_anim->stop();
}

void OverlayTransition::setOpenTiming(int durationMs, QEasingCurve::Type easing) noexcept {
  m_openMs = std::max(0, durationMs);
  m_openEase = easing;
}

void OverlayTransition::setCloseTiming(int durationMs, QEasingCurve::Type easing) noexcept {
  m_closeMs = std::max(0, durationMs);
  m_closeEase = easing;
}

void OverlayTransition::open(bool reduceMotion, bool resumeIfClosing) {
  const qreal startVal = (resumeIfClosing && m_closing) ? motion::clamp01(m_value) : 0.0;
  m_anim->stop();
  m_closing = false;

  if (reduceMotion || m_openMs <= 0) {
    m_value = 1.0;
    if (onStep) onStep(1.0, false);
    return;
  }

  m_value = startVal;
  if (onStep) onStep(m_value, false);

  configureAnimation(m_anim, std::max(1, qRound(static_cast<qreal>(m_openMs) * (1.0 - startVal))), m_openEase,
                     startVal, 1.0);
  m_anim->start();
}

void OverlayTransition::close(bool reduceMotion) {
  const qreal startVal = motion::clamp01(m_value);
  m_anim->stop();

  if (reduceMotion || m_closeMs <= 0 || startVal <= 0.001) {
    m_closing = false;
    m_value = 0.0;
    if (onStep) onStep(0.0, true);
    if (onCloseFinished) onCloseFinished();
    return;
  }

  m_closing = true;
  configureAnimation(m_anim, std::max(1, qRound(static_cast<qreal>(m_closeMs) * startVal)), m_closeEase,
                     startVal, 0.0);
  m_anim->start();
}

void OverlayTransition::snap(qreal value) noexcept {
  m_anim->stop();
  m_closing = false;
  m_value = motion::clamp01(value);
  if (onStep) onStep(m_value, false);
}

void OverlayTransition::stop() noexcept {
  m_anim->stop();
  m_closing = false;
}

bool OverlayTransition::isRunning() const noexcept {
  return m_anim && m_anim->state() == QAbstractAnimation::Running;
}

StaggerChoreographer::StaggerChoreographer(QObject* parent)
    : QObject(parent), m_anim(new QVariantAnimation(this)) {
  connect(m_anim, &QVariantAnimation::valueChanged, this,
          [this](const QVariant& val) { evaluate(val.toReal()); });
  connect(m_anim, &QVariantAnimation::finished, this, [this]() { snapToRest(); });
}

StaggerChoreographer::~StaggerChoreographer() {
  if (m_anim) m_anim->stop();
}

void StaggerChoreographer::clear() {
  stop();
  m_entries.clear();
}

void StaggerChoreographer::add(const Entry& entry) {
  m_entries.push_back(entry);
}

void StaggerChoreographer::start(bool reduceMotion) {
  stop();
  if (reduceMotion || m_entries.isEmpty()) {
    snapToRest();
    return;
  }
  int totalMs = 0;
  for (const Entry& e : m_entries) {
    totalMs = std::max(totalMs, e.delayMs + e.durationMs);
  }
  if (totalMs <= 0) {
    snapToRest();
    return;
  }
  evaluate(0.0);
  configureAnimation(m_anim, totalMs, QEasingCurve::Linear, 0.0, static_cast<qreal>(totalMs));
  m_anim->start();
}

void StaggerChoreographer::stop() {
  if (m_anim && m_anim->state() == QAbstractAnimation::Running) {
    m_anim->stop();
  }
}

void StaggerChoreographer::snapToRest() {
  for (const Entry& e : m_entries) {
    if (!e.item) continue;
    e.item->setY(e.baseY);
    e.item->setOpacity(1.0);
    e.item->setScale(e.scaleEffect ? m_restScale : 1.0);
  }
}

bool StaggerChoreographer::isRunning() const noexcept {
  return m_anim && m_anim->state() == QAbstractAnimation::Running;
}

void StaggerChoreographer::evaluate(qreal elapsedMs) {
  for (const Entry& e : m_entries) {
    if (!e.item) continue;
    qreal t = 0.0;
    if (elapsedMs >= static_cast<qreal>(e.delayMs + e.durationMs)) {
      t = 1.0;
    } else if (elapsedMs > static_cast<qreal>(e.delayMs) && e.durationMs > 0) {
      const qreal p = (elapsedMs - static_cast<qreal>(e.delayMs)) / static_cast<qreal>(e.durationMs);
      t = motion::outExpo(p);
    }
    e.item->setY(e.baseY + e.slideOffset * (1.0 - t));
    e.item->setOpacity(t);
    if (e.scaleEffect) {
      e.item->setScale((0.96 + 0.04 * t) * m_restScale);
    } else {
      e.item->setScale(1.0);
    }
  }
}

} // namespace lerp::kit
