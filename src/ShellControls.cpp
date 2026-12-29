#include "lerp/kit/ShellControls.hpp"

#include "ContinuousRect.hpp"
#include "PrivateHelpers.hpp"
#include "lerp/kit/Glyphs.hpp"

#include <QCursor>
#include <QExposeEvent>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <QSGClipNode>
#include <QSGGeometry>
#include <QSGImageNode>
#include <QSGTexture>
#include <QScreen>
#include <QSurfaceFormat>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace lerp::kit {

namespace {

// A continuous rectangle is convex. Triangulate its contour for the stencil
// clip so resizing a rounded image never requires rasterizing a new texture.
class ImageClip final : public QSGClipNode {
public:
  ImageClip() {
    m_geometry.setDrawingMode(QSGGeometry::DrawTriangles);
    setGeometry(&m_geometry);
    setIsRectangular(false);
  }

  void setShape(const QRectF& rect, qreal radius) {
    if (rect == clipRect() && radius == m_radius) return;
    setClipRect(rect);
    m_radius = radius;
    const auto contour = detail::buildContinuousRectPath(rect, radius).toFillPolygon();
    m_geometry.allocate(3 * std::max<qsizetype>(0, contour.size() - 1));
    auto* vertex = m_geometry.vertexDataAsPoint2D();
    for (qsizetype i = 1; i < contour.size(); ++i) {
      (vertex++)->set(rect.center().x(), rect.center().y());
      (vertex++)->set(contour[i - 1].x(), contour[i - 1].y());
      (vertex++)->set(contour[i].x(), contour[i].y());
    }
    markDirty(DirtyGeometry);
  }

private:
  QSGGeometry m_geometry{QSGGeometry::defaultAttributes_Point2D(), 0};
  qreal m_radius = Tokens::Radius::None;
};

} // namespace

ImageItem::ImageItem(Item* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents);
  setSmooth(true);
  m_dpr = detail::itemDpr(this);
}

void ImageItem::setImage(const QImage& image, bool mipmap) {
  if (m_image.cacheKey() == image.cacheKey() && m_mipmap == mipmap) return;
  m_image = image;
  m_mipmap = mipmap;
  m_textureDirty = true;
  update();
}

void ImageItem::setFillMode(FillMode mode) {
  if (m_mode == mode) return;
  m_mode = mode;
  update();
}

void ImageItem::setCornerRadius(qreal radius) {
  radius = std::max(Tokens::Radius::None, radius);
  if (m_radius == radius) return;
  m_radius = radius;
  update();
}

void ImageItem::geometryChange(const QRectF& next, const QRectF& previous) {
  QQuickItem::geometryChange(next, previous);
  if (next.size() != previous.size()) update();
}

void ImageItem::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  qreal dpr = m_dpr;
  if (change == ItemSceneChange && value.window) {
    dpr = value.window->effectiveDevicePixelRatio();
    m_textureDirty = true;
    update();
  } else if (change == ItemDevicePixelRatioHasChanged) {
    dpr = value.realValue;
  }
  if (dpr > 0 && !qFuzzyCompare(m_dpr, dpr)) {
    m_dpr = dpr;
    update();
    if (m_onDprChanged) m_onDprChanged();
  }
}

QSGNode* ImageItem::updatePaintNode(QSGNode* root, UpdatePaintNodeData*) {
  const QSizeF bounds(detail::snapToDprScale(width(), m_dpr),
                      detail::snapToDprScale(height(), m_dpr));
  if (!window() || !hasImage() || bounds.isEmpty()) {
    delete root;
    return nullptr;
  }

  const bool rounded = m_radius > 0;
  if (root && (root->type() == QSGNode::ClipNodeType) != rounded) {
    delete root;
    root = nullptr;
  }
  if (!root) {
    auto* image = window()->createImageNode();
    if (!image) return nullptr;
    image->setOwnsTexture(true);
    image->setFiltering(QSGTexture::Linear);
    root = image;
    if (rounded) {
      root = new ImageClip;
      root->appendChildNode(image);
    }
    m_textureDirty = true;
  }
  auto* node = static_cast<QSGImageNode*>(rounded ? root->firstChild() : root);
  if (m_textureDirty) {
    const auto flags = m_mipmap ? QQuickWindow::TextureHasMipmaps : QQuickWindow::TextureCanUseAtlas;
    auto* texture = window()->createTextureFromImage(m_image, flags);
    if (!texture) {
      delete root;
      return nullptr;
    }
    node->setTexture(texture);
    node->setMipmapFiltering(m_mipmap ? QSGTexture::Linear : QSGTexture::None);
    m_textureDirty = false;
  }

  QRectF src(QPointF(), node->texture()->textureSize());
  QRectF dst(QPointF(), bounds);
  if (m_mode == FillMode::PreserveAspectFit) {
    dst.setSize(src.size().scaled(bounds, Qt::KeepAspectRatio));
    dst.moveCenter(QPointF(bounds.width(), bounds.height()) * 0.5);
  } else if (m_mode == FillMode::PreserveAspectCrop) {
    const auto center = src.center();
    src.setSize(bounds.scaled(src.size(), Qt::KeepAspectRatio));
    src.moveCenter(center);
  }
  node->setSourceRect(src);
  node->setRect(dst);
  if (rounded) static_cast<ImageClip*>(root)->setShape(dst, m_radius);
  return root;
}

DismissLayer::DismissLayer(QWindow* parent) : QWindow(parent) {
  setSurfaceType(QSurface::RasterSurface);
  QSurfaceFormat fmt = format();
  fmt.setAlphaBufferSize(8);
  setFormat(fmt);
  setFlags(Qt::FramelessWindowHint);
}

void DismissLayer::openOn(QScreen* screen, const QString& layerNs) {
  if (screen) {
    setScreen(screen);
    resize(screen->size());
  }
  LayerSurfaceConfig cfg;
  cfg.layer = LayerSurfaceConfig::Layer::Top;
  cfg.layerNamespace = layerNs;
  cfg.screenName = screen ? screen->name() : QString();
  (void)configureLayerSurface(this, cfg);
  show();
}

void DismissLayer::dismissClose() {
  if (isVisible()) {
    hide();
    scheduleMemoryTrim(1500);
  }
  if (handle()) {
    QPointer<DismissLayer> self(this);
    QTimer::singleShot(0, this, [self]() {
      if (self && !self->isVisible() && self->handle()) {
        self->destroy();
      }
    });
  }
}

void DismissLayer::exposeEvent(QExposeEvent* ev) {
  QWindow::exposeEvent(ev);
  if (isExposed()) {
    (void)commitTransparentShmSurface(this);
  }
}

void DismissLayer::resizeEvent(QResizeEvent* ev) {
  QWindow::resizeEvent(ev);
  if (isExposed()) {
    (void)commitTransparentShmSurface(this);
  }
}

void DismissLayer::mousePressEvent(QMouseEvent* ev) {
  if (ev) ev->accept();
  emit clickedOutside();
}

void DismissLayer::keyPressEvent(QKeyEvent* ev) {
  if (ev && ev->key() == Qt::Key_Escape) {
    ev->accept();
    dismissClose();
    emit clickedOutside();
    return;
  }
  QWindow::keyPressEvent(ev);
}

InteractiveArea::InteractiveArea(Item* parent) : QQuickItem(parent) {
  setAcceptHoverEvents(true);
  setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
}

void InteractiveArea::hoverEnterEvent(QHoverEvent* ev) {
  m_hovered = true;
  if (onHoverChanged) onHoverChanged(true);
  ev->accept();
}

void InteractiveArea::hoverLeaveEvent(QHoverEvent* ev) {
  m_hovered = false;
  if (onHoverChanged) onHoverChanged(false);
  ev->accept();
}

void InteractiveArea::mousePressEvent(QMouseEvent* ev) {
  if (ev->button() == Qt::LeftButton || ev->button() == Qt::RightButton) {
    m_pressed = ev->button();
    ev->accept();
    return;
  }
  ev->ignore();
}

void InteractiveArea::mouseReleaseEvent(QMouseEvent* ev) {
  const auto b = ev->button();
  const bool ok = (b == m_pressed) && contains(ev->position());
  m_pressed = Qt::NoButton;
  if (ok) {
    if (b == Qt::LeftButton && onClick)
      onClick();
    else if (b == Qt::RightButton && onRightClick)
      onRightClick();
  }
  ev->accept();
}

void InteractiveArea::mouseUngrabEvent() {
  m_pressed = Qt::NoButton;
}

void InteractiveArea::wheelEvent(QWheelEvent* ev) {
  if (onWheel && ev->angleDelta().y() != 0) {
    onWheel(ev->angleDelta().y());
    ev->accept();
    return;
  }
  ev->ignore();
}

LayerWindow::LayerWindow(QWindow* parent) : QQuickWindow(parent) {
  setColor(Qt::transparent);
  setFlags(Qt::FramelessWindowHint);
}

LayerWindow::~LayerWindow() = default;

void LayerWindow::setLayerConfig(const LayerSurfaceConfig& cfg) {
  m_layerCfg = cfg;
  (void)configureLayerSurface(this, cfg);
}

void LayerWindow::setInputMaskRegion(const QRegion& region) {
  m_inputMask = region;
  (void)setWindowInputRegion(this, region);
}

void LayerWindow::clearInputMaskRegion() {
  m_inputMask.reset();
  (void)clearWindowInputRegion(this);
}

void LayerWindow::hideAndTrim(int delayMs) {
  if (isVisible()) hide();
  if (handle()) {
    QPointer<LayerWindow> self(this);
    QTimer::singleShot(0, this, [self]() {
      if (self && !self->isVisible() && self->handle()) {
        self->destroy();
      }
    });
  }
  scheduleMemoryTrim(delayMs);
}

qreal LayerWindow::displayDpr() const noexcept {
  if (const qreal dpr = devicePixelRatio(); dpr > 0.0) return dpr;
  if (QScreen* s = screen(); s && s->devicePixelRatio() > 0.0) return s->devicePixelRatio();
  return 1.0;
}

QString LayerWindow::currentScreenName() const {
  return screen() ? screen()->name() : QString();
}

void LayerWindow::applySurfaceState() {
  if (m_layerCfg) (void)configureLayerSurface(this, *m_layerCfg);
  if (m_inputMask) (void)setWindowInputRegion(this, *m_inputMask);
}

bool LayerWindow::event(QEvent* ev) {
  const bool handled = QQuickWindow::event(ev);
  if (ev && ev->type() == QEvent::PlatformSurface) {
    const auto* pse = static_cast<QPlatformSurfaceEvent*>(ev);
    if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
      applySurfaceState();
    }
  }
  return handled;
}

void LayerWindow::exposeEvent(QExposeEvent* ev) {
  QQuickWindow::exposeEvent(ev);
  if (isExposed()) applySurfaceState();
}

OverlayWindow::OverlayWindow(QWindow* parent) : OverlayWindow(true, parent) {}

OverlayWindow::OverlayWindow(bool useDismissLayer, QWindow* parent)
    : LayerWindow(parent), m_transition(new OverlayTransition(this)) {
  if (useDismissLayer) {
    m_dismiss = std::make_unique<DismissLayer>();
    connect(m_dismiss.get(), &DismissLayer::clickedOutside, this, [this] {
      if (m_open) onBeforeClose();
    });
  }
  m_transition->onCloseFinished = [this] {
    onFinishClose();
  };
}

OverlayWindow::~OverlayWindow() {
  closeDismissLayer();
}

void OverlayWindow::openDismissLayer(QScreen* screen, const QString& ns) {
  if (m_dismiss && (!m_dismiss->isVisible() || m_dismiss->screen() != screen)) {
    m_dismiss->openOn(screen, ns);
  }
}

void OverlayWindow::closeDismissLayer() {
  if (m_dismiss) m_dismiss->dismissClose();
}

bool OverlayWindow::handleEscape() {
  if (!m_open) return false;
  onBeforeClose();
  return true;
}

void OverlayWindow::onBeforeClose() {
  m_open = false;
  closeDismissLayer();
  m_transition->close(Theme::instance().reduceMotion() || !isVisible());
}

void OverlayWindow::onFinishClose() {
  hideAndTrim();
  emit closed();
}

void OverlayWindow::keyPressEvent(QKeyEvent* ev) {
  if (ev->key() == Qt::Key_Escape && handleEscape()) {
    ev->accept();
    return;
  }
  LayerWindow::keyPressEvent(ev);
}

namespace ui {

void place(Item* item, qreal x, qreal y, qreal w, qreal h) {
  if (!item) return;
  item->setPosition(QPointF(x, y));
  item->setSize(QSizeF(w, h));
}

FlexItem* makeFlex(Item* parent, qreal x, qreal y, qreal w, qreal h, CornerCurve curve) {
  auto* f = new FlexItem(FlexDirection::Column, parent);
  f->setCornerCurve(curve);
  place(f, x, y, w, h);
  return f;
}

InteractiveArea* makeHit(Item* parent, qreal x, qreal y, qreal w, qreal h, qreal z) {
  auto* hit = new InteractiveArea(parent);
  hit->setZ(z);
  hit->setCursor(Qt::PointingHandCursor);
  place(hit, x, y, w, h);
  return hit;
}

SystemGlyph* makeGlyph(Item* parent, const QString& kind, qreal x, qreal y, qreal sz, qreal z) {
  auto* g = new SystemGlyph(parent);
  g->setKind(kind);
  g->setZ(z);
  place(g, x, y, sz, sz);
  return g;
}

Label* makeLabel(Item* parent, const QString& text, int px, QFont::Weight weight, qreal x, qreal y, qreal w,
                 qreal h, TextAlign align, TextElide elide, int maxLines, bool wrap) {
  auto* l = new Label(parent);
  l->setFontSize(px);
  l->setFontWeight(weight);
  l->setMonospace(false);
  l->setTextAlign(align);
  l->setElide(elide);
  l->setMaxLines(maxLines);
  if (wrap) l->setWrap(true);
  if (!text.isEmpty()) l->setText(text);
  place(l, x, y, w, h);
  return l;
}

FlexItem* makeHairline(Item* parent, qreal x, qreal y, qreal w, const QColor& color, qreal z) {
  auto* line = makeFlex(parent, x, y, w, Tokens::Border::Hairline, CornerCurve::Continuous);
  line->setZ(z);
  line->setCustomBackground(color, Tokens::Border::Hairline * 0.5);
  return line;
}

} // namespace ui

CapsuleSlider::CapsuleSlider(Style style, Item* parent) : QQuickPaintedItem(parent), m_style(style) {
  connect(&Theme::instance(), &Theme::changed, this, [this] { update(); });
  setAntialiasing(true);
  setAcceptedMouseButtons(Qt::LeftButton);
  setAcceptHoverEvents(true);
  setCursor(style == Style::VerticalCapsule ? Qt::SizeVerCursor : Qt::PointingHandCursor);
}

void CapsuleSlider::setValue(double v01) {
  const double clamped = std::clamp(v01, 0.0, 1.0);
  if (std::abs(clamped - m_value) < 1e-4) return;
  m_value = clamped;
  update();
}

void CapsuleSlider::setColors(const QColor& trackColor, const QColor& fillColor, const QColor& borderColor) {
  if (m_trackColor == trackColor && m_fillColor == fillColor && m_borderColor == borderColor) return;
  m_trackColor = trackColor;
  m_fillColor = fillColor;
  m_borderColor = borderColor;
  update();
}

void CapsuleSlider::setCornerRadius(qreal radius) {
  radius = std::max(Tokens::Radius::None, radius);
  if (std::abs(m_radius - radius) < 0.01) return;
  m_radius = radius;
  update();
}

void CapsuleSlider::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickPaintedItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged) update();
}

void CapsuleSlider::paint(QPainter* painter) {
  const qreal dpr = detail::itemDpr(this);
  const qreal w = detail::snapToDprScale(width(), dpr);
  const qreal h = detail::snapToDprScale(height(), dpr);
  if (w <= 0 || h <= 0) return;

  const auto fill = m_fillColor.isValid() ? m_fillColor : resolveColor(ColorRole::Accent);
  painter->setRenderHint(QPainter::Antialiasing);
  painter->setPen(Qt::NoPen);
  if (m_style == Style::VerticalCapsule) {
    // The parent tile provides the track beneath the bottom-up fill.
    if (m_value <= 0) return;
    const qreal fh = detail::snapToDprScale(h * m_value, dpr);
    painter->save();
    painter->setClipPath(detail::buildContinuousRectPath({0, 0, w, h}, m_radius));
    painter->fillRect(QRectF(0, h - fh, w, fh), fill);
    painter->restore();
    return;
  }

  const bool slim = m_style == Style::SlimHorizontal;
  const qreal trackH = slim ? std::min(Tokens::Space::Xs, h) : h;
  const qreal top = detail::snapToDprScale((h - trackH) * 0.5, dpr);
  const qreal diameter = std::min(w, trackH);
  const qreal r = diameter * 0.5;
  painter->setBrush(m_trackColor.isValid() ? m_trackColor : resolveColor(ColorRole::ControlTrack));
  if (!slim && m_borderColor.isValid()) {
    painter->setPen(QPen(m_borderColor, Tokens::Border::Hairline / dpr));
  }
  painter->drawRoundedRect(QRectF(0, top, w, trackH), r, r);
  const qreal fw = std::clamp(detail::snapToDprScale(w * m_value, dpr), diameter, w);
  if (m_value > 0) {
    painter->setPen(Qt::NoPen);
    painter->setBrush(fill);
    painter->drawRoundedRect(QRectF(0, top, fw, trackH), r, r);
  }
  if (slim) return;

  const qreal inset = std::min(detail::snapToDprScale(Tokens::Space::Xxs, dpr), diameter * 0.25);
  const qreal knobD = diameter - 2 * inset;
  painter->setBrush(resolveColor(ColorRole::ControlThumb));
  painter->setPen(QPen(resolveColor(ColorRole::KeyRim), Tokens::Border::Hairline / dpr));
  painter->drawEllipse(QRectF(fw - diameter + inset, (h - knobD) * 0.5, knobD, knobD));
}

void CapsuleSlider::mousePressEvent(QMouseEvent* ev) {
  if (ev->button() == Qt::LeftButton) {
    m_dragging = true;
    if (onDragChanged) onDragChanged(true);
    applyPointer(ev->position());
    ev->accept();
    return;
  }
  ev->ignore();
}

void CapsuleSlider::mouseMoveEvent(QMouseEvent* ev) {
  if (m_dragging) {
    applyPointer(ev->position());
    ev->accept();
    return;
  }
  ev->ignore();
}

void CapsuleSlider::mouseReleaseEvent(QMouseEvent* ev) {
  if (m_dragging && ev->button() == Qt::LeftButton) {
    applyPointer(ev->position());
    endDrag();
    ev->accept();
    return;
  }
  ev->ignore();
}

void CapsuleSlider::mouseUngrabEvent() {
  endDrag();
}

void CapsuleSlider::wheelEvent(QWheelEvent* ev) {
  const int dy = ev->angleDelta().y();
  ev->setAccepted(dy != 0);
  if (dy != 0) applyValue(m_value + (dy > 0 ? 0.04 : -0.04));
}

void CapsuleSlider::applyPointer(const QPointF& pos) {
  if (m_style == Style::VerticalCapsule) {
    applyValue(1.0 - pos.y() / std::max(1.0, height()));
  } else {
    applyValue(pos.x() / std::max(1.0, width()));
  }
}

void CapsuleSlider::applyValue(double value) {
  const double previous = m_value;
  setValue(value);
  if (previous != m_value && onChanged) onChanged(m_value);
}

void CapsuleSlider::endDrag() {
  if (!m_dragging) return;
  m_dragging = false;
  if (onDragChanged) onDragChanged(false);
}

DragArea::DragArea(Item* referenceItem, Item* parent) : QQuickItem(parent), m_ref(referenceItem) {
  setAcceptHoverEvents(true);
  setAcceptedMouseButtons(Qt::LeftButton);
  setCursor(m_idleCursor);
}

void DragArea::setIdleCursor(Qt::CursorShape shape) {
  m_idleCursor = shape;
  if (!m_dragging) setCursor(m_idleCursor);
}

void DragArea::setAcceptRightClick(bool accept) {
  setAcceptedMouseButtons(accept ? (Qt::LeftButton | Qt::RightButton) : Qt::LeftButton);
}

QPointF DragArea::toRef(const QPointF& localPos) const {
  return m_ref ? mapToItem(m_ref, localPos) : localPos;
}

void DragArea::hoverEnterEvent(QHoverEvent* ev) {
  m_hovered = true;
  if (onVisualState) onVisualState(m_hovered, m_pressed);
  if (onHoverPos) onHoverPos(ev->position(), true);
  ev->accept();
}

void DragArea::hoverMoveEvent(QHoverEvent* ev) {
  if (onHoverPos) onHoverPos(ev->position(), true);
  ev->accept();
}

void DragArea::hoverLeaveEvent(QHoverEvent* ev) {
  m_hovered = false;
  if (onVisualState) onVisualState(m_hovered, m_pressed);
  if (onHoverPos) onHoverPos(QPointF(), false);
  ev->accept();
}

void DragArea::mousePressEvent(QMouseEvent* ev) {
  if (ev->button() == Qt::RightButton && acceptedMouseButtons().testFlag(Qt::RightButton)) {
    if (onRightClick) onRightClick();
    ev->accept();
    return;
  }
  if (ev->button() != Qt::LeftButton || !m_dragEnabled) {
    ev->ignore();
    return;
  }
  m_pressed = true;
  m_dragging = false;
  m_pressRef = toRef(ev->position());
  if (onVisualState) onVisualState(m_hovered, m_pressed);
  if (onPressed) onPressed(m_pressRef);
  ev->accept();
}

void DragArea::mouseMoveEvent(QMouseEvent* ev) {
  if (!m_pressed || !m_dragEnabled) {
    ev->ignore();
    return;
  }
  const QPointF cur = toRef(ev->position());
  const QPointF delta = cur - m_pressRef;
  if (!m_dragging) {
    if (delta.x() * delta.x() + delta.y() * delta.y() <= m_thresholdSq) {
      ev->accept();
      return;
    }
    m_dragging = true;
    setCursor(m_dragCursor);
    if (onDragStart) onDragStart(cur, delta);
  }
  if (onDragMove) onDragMove(cur, delta);
  ev->accept();
}

void DragArea::mouseReleaseEvent(QMouseEvent* ev) {
  if (!m_pressed || ev->button() != Qt::LeftButton) {
    ev->ignore();
    return;
  }
  const QPointF cur = toRef(ev->position());
  const bool wasDragged = m_dragging;
  const bool inside = contains(ev->position());
  m_pressed = false;
  m_dragging = false;
  setCursor(m_idleCursor);
  if (onVisualState) onVisualState(m_hovered, m_pressed);
  if (onReleased) onReleased(cur, wasDragged, inside);
  ev->accept();
}

void DragArea::mouseUngrabEvent() {
  if (!m_pressed && !m_dragging) return;
  const bool wasDragged = m_dragging;
  m_pressed = false;
  m_dragging = false;
  setCursor(m_idleCursor);
  if (onVisualState) onVisualState(m_hovered, m_pressed);
  if (onCanceled) onCanceled(wasDragged);
}

} // namespace lerp::kit
