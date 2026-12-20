// LerpKit FlexItem: Coalesced O(N) Polish Layout, Surface Styling, DnD & Glass Backdrop.
#include "lerp/kit/LerpKit.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImage>
#include <QLineF>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QStyleHints>
#include <QUrl>

#include <QtQuick/private/qquickevents_p_p.h>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

using detail::asCRect;
using detail::asMouse;

// FlexItem (Coalesced O(N) polish-based layout + safe child lifetime)
FlexItem::FlexItem(FlexDirection dir, QQuickItem* parent)
    : QQuickItem(parent)
    , m_dir(dir) {
  connect(&Theme::instance(), &Theme::changed, this, [this]() { syncBackgroundTheme(false); });
}

void FlexItem::ensureBgRect() {
  if (!m_bgRect) {
    auto* r = new detail::ContinuousRect(this);
    r->setZ(-10);
    r->setColor(Qt::transparent);
    r->setRadius(m_bgRadius);
    if (width() > 0 || height() > 0) {
      r->setSize(QSizeF(width(), height()));
    }
    m_bgRect = r;
  }
}

void FlexItem::ensureGlassBg() {
  if (!m_glassBg) {
    auto* g = new LiquidGlassSurface(this);
    g->setZ(-10);
    if (m_bgRect) {
      const auto r4 = asCRect(m_bgRect)->cornerRadii();
      g->setCornerRadii(r4.topLeft, r4.topRight, r4.bottomRight, r4.bottomLeft);
      g->setCornerCurve(asCRect(m_bgRect)->cornerCurve());
    } else {
      g->setCornerRadius(m_bgRadius);
    }
    if (width() > 0 || height() > 0) {
      g->setSize(QSizeF(width(), height()));
    }
    g->setVisible(m_glassStyle != GlassStyle::None);
    m_glassBg = g;
  }
}

static QPixmap buildDragBadgePixmap(const DragPayload& payload, qreal dpr) {
  const qreal effDpr = std::max<qreal>(1.0, dpr);
  const QString label = !payload.badgeText.isEmpty()
      ? payload.badgeText
      : (payload.urls.size() == 1
             ? QFileInfo(payload.urls.first().toLocalFile()).fileName()
             : QStringLiteral("%1 items").arg(payload.urls.size()));

  QFont font(Theme::instance().fontFamily());
  font.setPixelSize(Tokens::Type::BodySm);
  font.setWeight(QFont::Medium);
  const QFontMetrics fm(font);
  const QString elided = fm.elidedText(label, Qt::ElideMiddle, 210);
  const int textW = fm.horizontalAdvance(elided);
  const bool hasImg = !payload.preview.isNull();
  const int thumb = hasImg ? 24 : 0;
  const int gap = hasImg ? 8 : 0;
  const int padH = 12;
  const int w = std::clamp(padH * 2 + thumb + gap + textW, 64, 280);
  const int h = 36;

  QImage img(static_cast<int>(std::ceil(w * effDpr)),
             static_cast<int>(std::ceil(h * effDpr)),
             QImage::Format_ARGB32_Premultiplied);
  img.setDevicePixelRatio(effDpr);
  img.fill(Qt::transparent);

  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  const QRectF r(0.0, 0.0, w, h);
  QColor bg = resolveColor(ColorRole::PopoverBg);
  bg.setAlpha(242);
  p.setBrush(bg);
  p.setPen(Qt::NoPen);
  p.drawPath(detail::buildContinuousRectPath(r, Tokens::Radius::Lg, CornerCurve::Continuous));

  int x = padH;
  if (hasImg) {
    const QRectF tr(x, (h - thumb) * 0.5, thumb, thumb);
    const QPainterPath clip = detail::buildContinuousRectPath(
        tr, Tokens::Radius::concentric(Tokens::Radius::Lg, 6.0), CornerCurve::Continuous);
    p.save();
    p.setClipPath(clip);
    p.drawImage(tr, payload.preview);
    p.restore();
    x += thumb + gap;
  }

  p.setFont(font);
  p.setPen(resolveColor(ColorRole::Text));
  p.drawText(QRectF(x, 0.0, w - x - padH, h), Qt::AlignVCenter | Qt::AlignLeft, elided);
  p.end();

  QPixmap pm = QPixmap::fromImage(img);
  pm.setDevicePixelRatio(effDpr);
  return pm;
}

void FlexItem::ensureClickArea() {
  if (!m_clickArea) {
    auto* ma = new QQuickMouseArea(this);
    ma->setZ(-5);
    ma->setHoverEnabled(true);
    ma->setAcceptedButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    ma->setCursorShape(Qt::PointingHandCursor);
    if (width() > 0 || height() > 0) {
      ma->setSize(QSizeF(width(), height()));
    }
    connect(ma, &QQuickMouseArea::hoveredChanged, this, [this]() {
      m_hovered = asMouse(m_clickArea)->hovered();
      if (!m_hovered && m_glassBg) {
        m_glassBg->setPointerPosition(QPointF(), false);
      }
      syncBackgroundTheme(true);
    });
    connect(ma, &QQuickMouseArea::pressed, this, [this](QQuickMouseEvent* ev) {
      m_draggedThisPress = false;
      if (ev && ev->button() == Qt::LeftButton && m_onDragStart) {
        m_dragPressActive = true;
        m_dragPressPos = QPointF(ev->x(), ev->y());
      } else {
        m_dragPressActive = false;
      }
    });
    connect(ma, &QQuickMouseArea::positionChanged, this, [this](QQuickMouseEvent* ev) {
      if (ev && m_glassBg && m_glassStyle != GlassStyle::None) {
        m_glassBg->setPointerPosition(QPointF(ev->x(), ev->y()), m_hovered);
      }
      if (!m_dragPressActive || !m_onDragStart || !ev) return;
      if (!(ev->buttons() & Qt::LeftButton)) {
        m_dragPressActive = false;
        return;
      }
      const qreal dist = QLineF(m_dragPressPos, QPointF(ev->x(), ev->y())).length();
      const qreal thresh = std::max<qreal>(8.0, QGuiApplication::styleHints()
                                                    ? static_cast<qreal>(QGuiApplication::styleHints()->startDragDistance())
                                                    : 10.0);
      if (dist < thresh) return;
      m_dragPressActive = false;
      m_draggedThisPress = true;

      DragPayload payload = m_onDragStart();
      if (payload.urls.isEmpty()) return;

      auto* mime = new QMimeData();
      mime->setUrls(payload.urls);

      // Standard GTK / Nautilus / Electron / desktop file drag MIME types
      QByteArray gnomeCopied("copy");
      QStringList plainPaths;
      for (const QUrl& u : payload.urls) {
        gnomeCopied.append('\n');
        gnomeCopied.append(u.toEncoded());
        plainPaths.push_back(u.isLocalFile() ? u.toLocalFile() : u.toString());
      }
      mime->setData(QByteArrayLiteral("x-special/gnome-copied-files"), gnomeCopied);
      mime->setText(plainPaths.join(QLatin1Char('\n')));

      QPointer<FlexItem> selfGuard(this);
      QObject* dragSrc = window() ? static_cast<QObject*>(window()) : static_cast<QObject*>(this);
      auto* drag = new QDrag(dragSrc);
      drag->setMimeData(mime);
      const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
      const QPixmap badge = buildDragBadgePixmap(payload, dpr);
      drag->setPixmap(badge);
      drag->setHotSpot(QPoint(16, 18));

      const Qt::DropActions supported = payload.allowMove ? (Qt::CopyAction | Qt::MoveAction) : Qt::CopyAction;
      const Qt::DropAction res = drag->exec(supported, Qt::CopyAction);
      if (selfGuard) {
        selfGuard->m_hovered = false;
        selfGuard->syncBackgroundTheme();
        if (selfGuard->m_onDragFinished) selfGuard->m_onDragFinished(res);
      }
    });
    connect(ma, &QQuickMouseArea::released, this, [this](QQuickMouseEvent*) {
      m_dragPressActive = false;
    });
    connect(ma, &QQuickMouseArea::canceled, this, [this]() {
      m_dragPressActive = false;
    });
    connect(ma, &QQuickMouseArea::clicked, this, [this](QQuickMouseEvent* ev) {
      if (m_draggedThisPress) {
        m_draggedThisPress = false;
        return;
      }
      if (ev && ev->button() == Qt::RightButton) {
        if (m_onContextMenu) {
          m_onContextMenu(mapToScene(QPointF(ev->x(), ev->y())));
        }
        return;
      }
      if (m_onClickEx) {
        const Qt::KeyboardModifiers mods = ev ? static_cast<Qt::KeyboardModifiers>(ev->modifiers()) : Qt::NoModifier;
        const Qt::MouseButton btn = ev ? static_cast<Qt::MouseButton>(ev->button()) : Qt::LeftButton;
        m_onClickEx(mods, btn);
        return;
      }
      if (ev && ev->button() == Qt::MiddleButton) return;
      if (m_onClick) m_onClick();
    });
    connect(ma, &QQuickMouseArea::doubleClicked, this, [this](QQuickMouseEvent* ev) {
      if (ev && ev->button() == Qt::LeftButton && m_onDoubleClick) m_onDoubleClick();
    });
    m_clickArea = ma;
  }
}

void FlexItem::setSpacing(qreal gap) {
  if (qFuzzyCompare(m_gap, gap)) return;
  m_gap = gap;
  markLayoutDirty();
}

void FlexItem::setPadding(qreal all) { setPadding(all, all); }

void FlexItem::setPadding(qreal vertical, qreal horizontal) {
  if (qFuzzyCompare(m_padV, vertical) && qFuzzyCompare(m_padH, horizontal)) return;
  m_padV = vertical;
  m_padH = horizontal;
  markLayoutDirty();
}

void FlexItem::setAlign(FlexAlign align) {
  if (m_align == align) return;
  m_align = align;
  markLayoutDirty();
}

void FlexItem::setJustify(FlexJustify justify) {
  if (m_justify == justify) return;
  m_justify = justify;
  markLayoutDirty();
}

void FlexItem::setBackground(ColorRole role, qreal radius) {
  m_customBg = QColor();
  m_bgRole = role;
  m_bgRadius = radius;
  ensureBgRect();
  asCRect(m_bgRect)->setRadius(radius);
  if (m_glassBg) m_glassBg->setCornerRadius(radius);
  syncBackgroundTheme();
  if (width() > 0 || height() > 0) {
    m_bgRect->setSize(QSizeF(width(), height()));
  }
}

void FlexItem::setBackgroundRole(ColorRole role) {
  const bool hadCustom = m_customBg.isValid();
  m_customBg = QColor();
  if (!hadCustom && m_bgRole == role) return;
  m_bgRole = role;
  ensureBgRect();
  syncBackgroundTheme(false);
}

void FlexItem::animateBackgroundRole(ColorRole role, int durationMs) {
  const bool hadCustom = m_customBg.isValid();
  m_customBg = QColor();
  if (!hadCustom && m_bgRole == role) return;
  m_bgRole = role;
  ensureBgRect();
  if (!isVisible() || !window() || Theme::instance().reduceMotion() || durationMs <= 0) {
    syncBackgroundTheme(false);
    return;
  }
  auto* r = asCRect(m_bgRect);
  QColor target = resolveColor(m_bgRole);
  if (m_dropHovered) target = resolveColor(ColorRole::AccentSubtle);
  else if (m_hovered && m_hoverRole != ColorRole::Transparent) target = resolveColor(m_hoverRole);
  if (r->color() == target) return;
  QPointer<detail::ContinuousRect> rGuard(r);
  detail::animateColor(this, "flex_bg", r->color(), target, durationMs, [rGuard](const QColor& c) {
    if (rGuard) rGuard->setColor(c);
  });
}

void FlexItem::setCustomBackground(const QColor& color, qreal radius) {
  m_customBg = color;
  if (radius >= 0.0) m_bgRadius = radius;
  ensureBgRect();
  asCRect(m_bgRect)->setRadius(m_bgRadius);
  if (m_glassBg) m_glassBg->setCornerRadius(m_bgRadius);
  syncBackgroundTheme();
}

void FlexItem::animateCustomBackground(const QColor& color, int durationMs) {
  if (m_customBg == color) return;
  m_customBg = color;
  ensureBgRect();
  if (!isVisible() || !window() || Theme::instance().reduceMotion() || durationMs <= 0) {
    syncBackgroundTheme(false);
    return;
  }
  auto* r = asCRect(m_bgRect);
  QColor target = m_customBg;
  if (m_dropHovered) target = resolveColor(ColorRole::AccentSubtle);
  else if (m_hovered && m_hoverRole != ColorRole::Transparent) target = resolveColor(m_hoverRole);
  if (r->color() == target) return;
  QPointer<detail::ContinuousRect> rGuard(r);
  detail::animateColor(this, "flex_bg", r->color(), target, durationMs, [rGuard](const QColor& c) {
    if (rGuard) rGuard->setColor(c);
  });
}

void FlexItem::setHoverRole(ColorRole role) {
  if (m_hoverRole == role) return;
  m_hoverRole = role;
  ensureBgRect();
  ensureClickArea();
  syncBackgroundTheme();
}

void FlexItem::setRadius(qreal radius) {
  m_bgRadius = std::max<qreal>(0.0, radius);
  ensureBgRect();
  asCRect(m_bgRect)->setRadius(m_bgRadius);
  if (m_glassBg) m_glassBg->setCornerRadius(m_bgRadius);
}

void FlexItem::setCornerRadii(qreal topLeft, qreal topRight, qreal bottomRight, qreal bottomLeft) {
  ensureBgRect();
  asCRect(m_bgRect)->setCornerRadii(topLeft, topRight, bottomRight, bottomLeft);
  if (m_glassBg) m_glassBg->setCornerRadii(topLeft, topRight, bottomRight, bottomLeft);
}

void FlexItem::setCornerCurve(CornerCurve curve) {
  ensureBgRect();
  asCRect(m_bgRect)->setCornerCurve(curve);
  if (m_glassBg) m_glassBg->setCornerCurve(curve);
}

CornerCurve FlexItem::cornerCurve() const noexcept {
  return m_bgRect ? asCRect(m_bgRect)->cornerCurve() : CornerCurve::Continuous;
}

void FlexItem::setGlass(GlassStyle style) {
  m_glassStyle = style;
  m_glassCustomConfig = false;
  if (style == GlassStyle::None) {
    if (m_glassBg) m_glassBg->setStyle(GlassStyle::None);
    if (m_bgRect) m_bgRect->setVisible(true);
    setAcceptHoverEvents(false);
    syncBackgroundTheme(false);
    return;
  }
  ensureGlassBg();
  m_glassBg->setStyle(style);
  setAcceptHoverEvents(true);
  if (width() > 0 || height() > 0) {
    m_glassBg->setSize(QSizeF(width(), height()));
  }
  syncBackgroundTheme(false);
}

void FlexItem::setGlassConfig(const LiquidGlassConfig& cfg) {
  m_glassStyle = cfg.enabled ? cfg.style : GlassStyle::None;
  m_glassCustomConfig = cfg.enabled;
  if (!cfg.enabled) {
    if (m_glassBg) m_glassBg->setStyle(GlassStyle::None);
    if (m_bgRect) m_bgRect->setVisible(true);
    setAcceptHoverEvents(false);
    syncBackgroundTheme(false);
    return;
  }
  ensureGlassBg();
  m_glassBg->setConfig(cfg);
  setAcceptHoverEvents(cfg.interactiveLight);
  if (width() > 0 || height() > 0) {
    m_glassBg->setSize(QSizeF(width(), height()));
  }
  syncBackgroundTheme(false);
}

void FlexItem::setGlassBackdrop(QQuickItem* backdrop) {
  if (!backdrop && !m_glassBg) return;
  ensureGlassBg();
  m_glassBg->setBackdropSource(backdrop);
}

void FlexItem::setBorder(ColorRole role, qreal width) {
  m_customBorder = QColor();
  m_borderRole = role;
  m_borderWidth = width;
  ensureBgRect();
  syncBackgroundTheme();
  if (this->width() > 0 || this->height() > 0) {
    m_bgRect->setSize(QSizeF(this->width(), this->height()));
  }
}

void FlexItem::setCustomBorder(const QColor& color, qreal width) {
  m_customBorder = color;
  m_borderWidth = width;
  ensureBgRect();
  syncBackgroundTheme();
}

void FlexItem::setOnClick(std::function<void()> cb) {
  m_onClick = std::move(cb);
  if (m_onClick || m_clickArea) {
    ensureClickArea();
    const bool clickable = static_cast<bool>(m_onClick) || static_cast<bool>(m_onClickEx) || static_cast<bool>(m_onDoubleClick);
    asMouse(m_clickArea)->setCursorShape(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
    asMouse(m_clickArea)->setVisible(clickable || static_cast<bool>(m_onContextMenu) || static_cast<bool>(m_onDragStart) || m_hoverRole != ColorRole::Transparent);
  }
}

void FlexItem::setOnClickEx(std::function<void(Qt::KeyboardModifiers, Qt::MouseButton)> cb) {
  m_onClickEx = std::move(cb);
  ensureClickArea();
}

void FlexItem::setOnDoubleClick(std::function<void()> cb) {
  m_onDoubleClick = std::move(cb);
  ensureClickArea();
}

void FlexItem::setOnContextMenu(std::function<void(QPointF)> cb) {
  m_onContextMenu = std::move(cb);
  ensureClickArea();
}

void FlexItem::setOnDragStart(std::function<DragPayload()> cb) {
  m_onDragStart = std::move(cb);
  if (m_onDragStart) {
    ensureClickArea();
    asMouse(m_clickArea)->setPreventStealing(true);
  } else if (m_clickArea) {
    asMouse(m_clickArea)->setPreventStealing(false);
  }
}

void FlexItem::setOnDragFinished(std::function<void(Qt::DropAction)> cb) {
  m_onDragFinished = std::move(cb);
}

void FlexItem::setOnDrop(std::function<void(const QList<QUrl>&, Qt::DropAction)> cb,
                         std::function<bool(const QList<QUrl>&)> canAccept) {
  m_onDrop = std::move(cb);
  m_canAcceptDrop = std::move(canAccept);
  setFlag(QQuickItem::ItemAcceptsDrops, static_cast<bool>(m_onDrop));
  if (m_onDrop) ensureBgRect();
}

static Qt::DropAction resolveDropAction(const QDropEvent* ev) {
  if (!ev) return Qt::CopyAction;
  const Qt::KeyboardModifiers mods = ev->modifiers();
  if (mods & Qt::ControlModifier) return Qt::CopyAction;
  if (mods & Qt::ShiftModifier) return Qt::MoveAction;
  if (ev->possibleActions() & Qt::MoveAction) return ev->proposedAction();
  return Qt::CopyAction;
}

void FlexItem::dragEnterEvent(QDragEnterEvent* ev) {
  if (!m_onDrop || !ev || !ev->mimeData() || !ev->mimeData()->hasUrls()) {
    if (ev) ev->ignore();
    return;
  }
  const QList<QUrl> urls = ev->mimeData()->urls();
  if (urls.isEmpty() || (m_canAcceptDrop && !m_canAcceptDrop(urls))) {
    ev->ignore();
    return;
  }
  ev->setDropAction(resolveDropAction(ev));
  ev->accept();
  if (!m_dropHovered) {
    m_dropHovered = true;
    syncBackgroundTheme();
  }
}

void FlexItem::dragMoveEvent(QDragMoveEvent* ev) {
  if (!m_onDrop || !ev || !ev->mimeData() || !ev->mimeData()->hasUrls()) {
    if (ev) ev->ignore();
    return;
  }
  const QList<QUrl> urls = ev->mimeData()->urls();
  if (urls.isEmpty() || (m_canAcceptDrop && !m_canAcceptDrop(urls))) {
    ev->ignore();
    return;
  }
  ev->setDropAction(resolveDropAction(ev));
  ev->accept();
}

void FlexItem::dragLeaveEvent(QDragLeaveEvent*) {
  if (m_dropHovered) {
    m_dropHovered = false;
    syncBackgroundTheme();
  }
}

void FlexItem::dropEvent(QDropEvent* ev) {
  if (m_dropHovered) {
    m_dropHovered = false;
    syncBackgroundTheme();
  }
  if (!m_onDrop || !ev || !ev->mimeData() || !ev->mimeData()->hasUrls()) {
    if (ev) ev->ignore();
    return;
  }
  const QList<QUrl> urls = ev->mimeData()->urls();
  if (urls.isEmpty() || (m_canAcceptDrop && !m_canAcceptDrop(urls))) {
    ev->ignore();
    return;
  }
  const Qt::DropAction act = resolveDropAction(ev);
  ev->setDropAction(act);
  ev->accept();
  m_onDrop(urls, act);
}

void FlexItem::hoverEnterEvent(QHoverEvent* ev) {
  if (ev && m_glassBg && m_glassStyle != GlassStyle::None) {
    m_glassBg->setPointerPosition(ev->position(), true);
  }
  QQuickItem::hoverEnterEvent(ev);
}

void FlexItem::hoverMoveEvent(QHoverEvent* ev) {
  if (ev && m_glassBg && m_glassStyle != GlassStyle::None) {
    m_glassBg->setPointerPosition(ev->position(), true);
  }
  QQuickItem::hoverMoveEvent(ev);
}

void FlexItem::hoverLeaveEvent(QHoverEvent* ev) {
  if (m_glassBg && m_glassStyle != GlassStyle::None) {
    m_glassBg->setPointerPosition(QPointF(), false);
  }
  QQuickItem::hoverLeaveEvent(ev);
}

void FlexItem::resetHover() {
  if (!m_hovered) return;
  m_hovered = false;
  if (m_glassBg) m_glassBg->setPointerPosition(QPointF(), false);
  syncBackgroundTheme();
}

void FlexItem::syncBackgroundTheme(bool animate) {
  if (m_glassBg && m_glassStyle != GlassStyle::None) {
    m_glassBg->setVisible(true);
    if (m_bgRect) {
      auto* r = asCRect(m_bgRect);
      if (m_dropHovered) {
        m_bgRect->setVisible(true);
        r->setColor(Qt::transparent);
        r->setBorderColor(resolveColor(ColorRole::FocusRing));
        r->setBorderWidth(Tokens::Border::Focus);
      } else {
        m_bgRect->setVisible(false);
        r->setColor(Qt::transparent);
        r->setBorderWidth(0.0);
      }
    }
    if (m_dropHovered) {
      m_glassBg->setTintColor(resolveColor(ColorRole::AccentSubtle));
    } else if (m_customBg.isValid()) {
      m_glassBg->setTintColor(m_customBg);
    } else if (m_bgRole != ColorRole::Transparent) {
      m_glassBg->setTintColor(resolveColor(m_bgRole));
    } else if (!m_glassCustomConfig) {
      m_glassBg->setTintColor(QColor());
    }
    const qreal targetHover = m_hovered ? 1.0 : 0.0;
    if (animate && isVisible() && window()) {
      QPointer<LiquidGlassSurface> gGuard(m_glassBg);
      detail::animateScalar(this, "flex_glass_hover", m_glassBg->hoverFactor(), targetHover, 105,
                            QEasingCurve::OutCubic, [gGuard](qreal v) {
                              if (gGuard) gGuard->setHoverFactor(v);
                            });
    } else {
      detail::stopTaggedAnim(this, "flex_glass_hover");
      m_glassBg->setHoverFactor(targetHover);
    }
    return;
  }
  if (!m_bgRect) return;
  m_bgRect->setVisible(true);
  auto* r = asCRect(m_bgRect);
  QColor bg = m_customBg.isValid() ? m_customBg : resolveColor(m_bgRole);
  if (m_dropHovered) {
    bg = resolveColor(ColorRole::AccentSubtle);
  } else if (m_hovered && m_hoverRole != ColorRole::Transparent) {
    bg = resolveColor(m_hoverRole);
  }
  if (animate && isVisible() && window() != nullptr && r->color() != bg) {
    QPointer<detail::ContinuousRect> rGuard(r);
    detail::animateColor(this, "flex_bg", r->color(), bg, 95, [rGuard](const QColor& c) {
      if (rGuard) rGuard->setColor(c);
    });
  } else {
    detail::stopTaggedAnim(this, "flex_bg");
    r->setColor(bg);
  }
  if (m_dropHovered) {
    r->setBorderColor(resolveColor(ColorRole::FocusRing));
    r->setBorderWidth(Tokens::Border::Focus);
  } else if (m_borderWidth > 0.0 && (m_customBorder.isValid() || m_borderRole != ColorRole::Transparent)) {
    r->setBorderColor(m_customBorder.isValid() ? m_customBorder : resolveColor(m_borderRole));
    r->setBorderWidth(m_borderWidth);
  } else {
    r->setBorderWidth(0.0);
  }
}

void FlexItem::setMinHeight(qreal h) {
  if (qFuzzyCompare(m_minHeight, h)) return;
  m_minHeight = h;
  markLayoutDirty();
}

void FlexItem::setFixedWidth(qreal w) {
  if (qFuzzyCompare(m_fixedWidth, w)) return;
  m_fixedWidth = w;
  setImplicitWidth(w);
  setWidth(w);
  markLayoutDirty();
}

void FlexItem::setFixedHeight(qreal h) {
  if (qFuzzyCompare(m_fixedHeight, h)) return;
  m_fixedHeight = h;
  setImplicitHeight(h);
  setHeight(h);
  markLayoutDirty();
}

void FlexItem::setVisibleInLayout(bool vis) {
  setVisible(vis);
  markLayoutDirty();
}

void FlexItem::addChild(QQuickItem* child, qreal flexGrow) {
  if (!child) return;
  for (Entry& e : m_entries) {
    if (e.item == child) {
      e.grow = flexGrow;
      markLayoutDirty();
      return;
    }
  }
  child->setParent(this);      // QObject ownership -> zero widget tree leaks!
  child->setParentItem(this);  // QQuickItem visual parent
  m_entries.push_back(Entry{child, flexGrow});
  markLayoutDirty();
}

void FlexItem::removeChild(QQuickItem* child) {
  if (!child) return;
  auto it = std::remove_if(m_entries.begin(), m_entries.end(),
                           [child](const Entry& e) { return e.item == child; });
  if (it != m_entries.end()) {
    m_entries.erase(it, m_entries.end());
    child->setParentItem(nullptr);
    if (child->parent() == this) child->setParent(nullptr);
    markLayoutDirty();
  }
}

void FlexItem::clearChildren() {
  auto copy = std::move(m_entries);
  m_entries.clear();
  for (const Entry& e : copy) {
    if (e.item) {
      e.item->setVisible(false);
      e.item->setParentItem(nullptr);
      e.item->deleteLater();
    }
  }
  markLayoutDirty();
}

void FlexItem::markLayoutDirty() {
  m_layoutDirty = true;
  polish();
  if (auto* p = qobject_cast<FlexItem*>(parentItem())) {
    if (!p->m_layoutDirty) p->markLayoutDirty();
  }
}

void FlexItem::measureSubtree() {
  qreal mainSum = 0.0;
  qreal crossMax = 0.0;
  int visibleCount = 0;

  for (const Entry& e : m_entries) {
    if (!e.item || !e.item->isVisible()) continue;
    if (auto* sub = qobject_cast<FlexItem*>(e.item)) {
      if (sub->m_layoutDirty) sub->measureSubtree();
    }
    const qreal w = e.item->implicitWidth() > 0 ? e.item->implicitWidth() : (e.grow > 0.0 && m_dir == FlexDirection::Row ? 0.0 : e.item->width());
    const qreal h = e.item->implicitHeight() > 0 ? e.item->implicitHeight() : (e.grow > 0.0 && m_dir == FlexDirection::Column ? 0.0 : e.item->height());
    if (m_dir == FlexDirection::Column) {
      mainSum += h;
      crossMax = std::max(crossMax, w);
    } else {
      mainSum += w;
      crossMax = std::max(crossMax, h);
    }
    ++visibleCount;
  }
  if (visibleCount > 1) mainSum += m_gap * (visibleCount - 1);

  if (m_dir == FlexDirection::Column) {
    setImplicitWidth(m_fixedWidth > 0 ? m_fixedWidth : (crossMax + m_padH * 2.0));
    setImplicitHeight(m_fixedHeight > 0 ? m_fixedHeight : std::max(m_minHeight, mainSum + m_padV * 2.0));
  } else {
    setImplicitWidth(m_fixedWidth > 0 ? m_fixedWidth : (mainSum + m_padH * 2.0));
    setImplicitHeight(m_fixedHeight > 0 ? m_fixedHeight : std::max(m_minHeight, crossMax + m_padV * 2.0));
  }
}

void FlexItem::arrangeSubtree() {
  m_inArrange = true;
  m_layoutDirty = false;

  if (m_bgRect) {
    m_bgRect->setX(0);
    m_bgRect->setY(0);
    m_bgRect->setWidth(width());
    m_bgRect->setHeight(height());
  }
  if (m_glassBg) {
    m_glassBg->setX(0);
    m_glassBg->setY(0);
    m_glassBg->setWidth(width());
    m_glassBg->setHeight(height());
  }
  if (m_clickArea) {
    m_clickArea->setX(0);
    m_clickArea->setY(0);
    m_clickArea->setWidth(width());
    m_clickArea->setHeight(height());
  }

  const qreal availW = std::max<qreal>(0.0, width() - m_padH * 2.0);
  const qreal availH = std::max<qreal>(0.0, height() - m_padV * 2.0);
  const bool isCol = (m_dir == FlexDirection::Column);
  const qreal mainAvail = isCol ? availH : availW;
  const qreal crossAvail = isCol ? availW : availH;

  std::vector<Entry> vis;
  vis.reserve(m_entries.size());
  qreal fixedMain = 0.0;
  qreal totalGrow = 0.0;
  for (const Entry& e : m_entries) {
    if (!e.item || !e.item->isVisible()) continue;
    vis.push_back(e);
    if (e.grow > 0.0) {
      totalGrow += e.grow;
    } else {
      const qreal base = isCol
          ? (e.item->implicitHeight() > 0 ? e.item->implicitHeight() : e.item->height())
          : (e.item->implicitWidth() > 0 ? e.item->implicitWidth() : e.item->width());
      fixedMain += base;
    }
  }

  const qreal totalGap = vis.size() > 1 ? m_gap * static_cast<qreal>(vis.size() - 1) : 0.0;
  const qreal freeMain = std::max<qreal>(0.0, mainAvail - fixedMain - totalGap);

  qreal cursor = isCol ? m_padV : m_padH;
  if (totalGrow <= 0.0 && freeMain > 0.0) {
    if (m_justify == FlexJustify::Center) cursor += freeMain * 0.5;
    else if (m_justify == FlexJustify::End) cursor += freeMain;
  }
  const qreal extraBetween =
      (totalGrow <= 0.0 && m_justify == FlexJustify::SpaceBetween && vis.size() > 1)
          ? (freeMain / static_cast<qreal>(vis.size() - 1))
          : 0.0;

  for (const Entry& e : vis) {
    const qreal baseMain = isCol
        ? (e.item->implicitHeight() > 0 ? e.item->implicitHeight() : e.item->height())
        : (e.item->implicitWidth() > 0 ? e.item->implicitWidth() : e.item->width());
    const qreal baseCross = isCol
        ? (e.item->implicitWidth() > 0 ? e.item->implicitWidth() : e.item->width())
        : (e.item->implicitHeight() > 0 ? e.item->implicitHeight() : e.item->height());

    const qreal childMain = (e.grow > 0.0 && totalGrow > 0.0) ? (freeMain * (e.grow / totalGrow)) : baseMain;
    qreal childCross = (m_align == FlexAlign::Stretch) ? crossAvail : baseCross;
    if (m_align == FlexAlign::Stretch) {
      if (auto* subFlex = qobject_cast<FlexItem*>(e.item)) {
        const qreal fixedCross = isCol ? subFlex->fixedWidth() : subFlex->fixedHeight();
        if (fixedCross > 0.0) childCross = fixedCross;
      }
    }

    const qreal dpr = (window() && window()->effectiveDevicePixelRatio() > 0.0)
        ? window()->effectiveDevicePixelRatio()
        : 1.0;
    auto snapPhys = [dpr](qreal v) noexcept -> qreal {
      return std::round(v * dpr) / dpr;
    };

    qreal crossPos = isCol ? m_padH : m_padV;
    if (m_align == FlexAlign::Center) crossPos += (crossAvail - childCross) * 0.5;
    else if (m_align == FlexAlign::End) crossPos += (crossAvail - childCross);
    crossPos = snapPhys(crossPos);
    const qreal snappedCursor = snapPhys(cursor);
    const qreal snappedMain = snapPhys(cursor + childMain) - snappedCursor;
    const qreal snappedCross = snapPhys(crossPos + childCross) - crossPos;

    if (isCol) {
      e.item->setPosition(QPointF(crossPos, snappedCursor));
      e.item->setSize(QSizeF(snappedCross, snappedMain));
    } else {
      e.item->setPosition(QPointF(snappedCursor, crossPos));
      e.item->setSize(QSizeF(snappedMain, snappedCross));
    }
    if (auto* sub = qobject_cast<FlexItem*>(e.item)) {
      sub->arrangeSubtree();
    }
    cursor += childMain + m_gap + extraBetween;
  }

  m_inArrange = false;
}

void FlexItem::relayout(bool force) {
  if (!force && !m_layoutDirty) return;
  measureSubtree();
  arrangeSubtree();
}

void FlexItem::updatePolish() {
  if (m_layoutDirty && !qobject_cast<FlexItem*>(parentItem())) {
    relayout(false);
  }
}

void FlexItem::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  // Only root FlexItems trigger relayout on geometryChange; nested FlexItems are
  // arranged top-down in a single O(N) pass by their parent FlexItem::arrangeSubtree()!
  if (!m_inArrange && !qobject_cast<FlexItem*>(parentItem()) && newGeo.size() != oldGeo.size()) {
    relayout(true);
  }
}

void FlexItem::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
    markLayoutDirty();
  }
  if (change == ItemChildRemovedChange && value.item) {
    // Prevent dangling pointers if a child is deleted or reparented directly.
    auto it = std::remove_if(m_entries.begin(), m_entries.end(),
                             [dead = value.item](const Entry& e) { return e.item == dead; });
    if (it != m_entries.end()) {
      m_entries.erase(it, m_entries.end());
      markLayoutDirty();
    }
  }
}


} // namespace lerp::kit
