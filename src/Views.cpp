// Advanced Desktop Views: SplitView, ImageView, VirtualGrid.
// Direct QtQuick scene-graph views without QQmlEngine or Qt6::Svg.
#include "lerp/kit/LerpKit.hpp"
#include "ContinuousRect.hpp"
#include "MotionAndShadow.hpp"
#include "PrivateHelpers.hpp"

#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSGImageNode>
#include <QSGTexture>
#include <QtQuick/private/qquickevents_p_p.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace lerp::kit {

using detail::asFlick;
using detail::asMouse;
using detail::asRect;

// SplitView (Resizable Sidebar + Main Pane, Collapsible)
SplitView::SplitView(FlexDirection dir, QQuickItem* parent)
    : QQuickItem(parent)
    , m_dir(dir) {
  setClip(true);

  auto* line = new QQuickRectangle(this);
  line->setZ(10);
  m_handleLine = line;

  auto* drag = new QQuickMouseArea(this);
  drag->setHoverEnabled(true);
  drag->setZ(15);
  drag->setCursorShape(dir == FlexDirection::Row ? Qt::SplitHCursor : Qt::SplitVCursor);
  connect(drag, &QQuickMouseArea::hoveredChanged, this, [this]() {
    m_handleHovered = asMouse(m_handleDrag)->hovered();
    syncHandleTheme();
  });
  connect(drag, &QQuickMouseArea::pressed, this, [this](QQuickMouseEvent* ev) {
    if (!ev) return;
    const QPointF p = m_handleDrag->mapToItem(this, QPointF(ev->x(), ev->y()));
    m_dragStartPos = (m_dir == FlexDirection::Row) ? p.x() : p.y();
    m_dragStartSize = m_firstSize;
  });
  connect(drag, &QQuickMouseArea::positionChanged, this, [this](QQuickMouseEvent* ev) {
    if (!ev || !asMouse(m_handleDrag)->isPressed()) return;
    const QPointF p = m_handleDrag->mapToItem(this, QPointF(ev->x(), ev->y()));
    const qreal cur = (m_dir == FlexDirection::Row) ? p.x() : p.y();
    setFirstSize(m_dragStartSize + (cur - m_dragStartPos));
  });
  m_handleDrag = drag;

  connect(&Theme::instance(), &Theme::changed, this, &SplitView::syncHandleTheme);
  syncHandleTheme();
}

void SplitView::setFirstPane(QQuickItem* item, qreal initialSize, qreal minSize, qreal maxSize) {
  if (m_first && m_first != item) {
    m_first->setParentItem(nullptr);
    m_first->deleteLater();
  }
  m_first = item;
  m_minFirst = std::max<qreal>(40.0, minSize);
  m_maxFirst = std::max(m_minFirst, maxSize);
  m_firstSize = std::clamp(initialSize, m_minFirst, m_maxFirst);
  if (m_first) {
    m_first->setParent(this);
    m_first->setParentItem(this);
    m_first->setClip(true);
  }
  layoutPanes();
}

void SplitView::setSecondPane(QQuickItem* item) {
  if (m_second && m_second != item) {
    m_second->setParentItem(nullptr);
    m_second->deleteLater();
  }
  m_second = item;
  if (m_second) {
    m_second->setParent(this);
    m_second->setParentItem(this);
    m_second->setClip(true);
  }
  layoutPanes();
}

void SplitView::setFirstVisible(bool visible) {
  if (m_firstVisible == visible) return;
  m_firstVisible = visible;
  const bool canAnim = isVisible() && width() > 0.0 && height() > 0.0 && m_first != nullptr;
  if (!canAnim) {
    detail::stopTaggedAnim(this, "split_vis");
    m_animProgress = visible ? 1.0 : 0.0;
    layoutPanes();
    return;
  }
  const qreal from = m_animProgress;
  const qreal to = visible ? 1.0 : 0.0;
  QPointer<SplitView> self(this);
  detail::animateScalar(
      this, "split_vis", from, to, 200, QEasingCurve::OutCubic,
      [self](qreal p) {
        if (!self) return;
        self->m_animProgress = p;
        self->layoutPanes();
      },
      [self, to]() {
        if (!self) return;
        self->m_animProgress = to;
        self->layoutPanes();
      });
}

void SplitView::setFirstSize(qreal px) {
  const qreal clamped = std::clamp(px, m_minFirst, m_maxFirst);
  if (std::abs(m_firstSize - clamped) < 1e-4) return;
  m_firstSize = clamped;
  layoutPanes();
}

void SplitView::syncHandleTheme() {
  asRect(m_handleLine)->setColor(resolveColor(m_handleHovered ? ColorRole::Accent : ColorRole::Border));
}

void SplitView::layoutPanes() {
  const qreal w = width();
  const qreal h = height();
  if (w <= 0.0 || h <= 0.0) return;

  const qreal progress = std::clamp<qreal>(m_animProgress, 0.0, 1.0);
  const bool showFirst = (progress > 0.001) && (m_first != nullptr);
  if (m_first) m_first->setVisible(showFirst);
  m_handleLine->setVisible(showFirst);
  m_handleDrag->setVisible(m_firstVisible && showFirst);

  const qreal dpr = (window() && window()->effectiveDevicePixelRatio() > 0.0)
                        ? window()->effectiveDevicePixelRatio()
                        : 1.0;
  auto snapPhys = [dpr](qreal v) noexcept -> qreal {
    return std::round(v * dpr) / dpr;
  };

  if (m_dir == FlexDirection::Row) {
    const qreal fullS1 = snapPhys(std::min(m_firstSize, std::max<qreal>(m_minFirst, w - 120.0)));
    const qreal visS1 = showFirst ? snapPhys(fullS1 * progress) : 0.0;
    if (showFirst) {
      // Slide cleanly out of left edge; abut m_second directly at visS1 (zero transparent gap!)
      // and draw m_handleLine on top of m_second's opaque left edge.
      m_first->setPosition(QPointF(visS1 - fullS1, 0.0));
      m_first->setSize(QSizeF(fullS1, h));
      m_first->setOpacity(std::clamp<qreal>(progress * 1.25, 0.0, 1.0));
      if (auto* fl = qobject_cast<FlexItem*>(m_first)) fl->relayout(false);

      m_handleLine->setPosition(QPointF(visS1, 0.0));
      m_handleLine->setSize(QSizeF(1.0, h));
      m_handleDrag->setPosition(QPointF(visS1 - 3.0, 0.0));
      m_handleDrag->setSize(QSizeF(7.0, h));
    }
    if (m_second) {
      const qreal x2 = showFirst ? visS1 : 0.0;
      m_second->setPosition(QPointF(x2, 0.0));
      m_second->setSize(QSizeF(std::max<qreal>(0.0, w - x2), h));
      if (auto* fl = qobject_cast<FlexItem*>(m_second)) fl->relayout(false);
    }
  } else {
    const qreal fullS1 = snapPhys(std::min(m_firstSize, std::max<qreal>(m_minFirst, h - 120.0)));
    const qreal visS1 = showFirst ? snapPhys(fullS1 * progress) : 0.0;
    if (showFirst) {
      m_first->setPosition(QPointF(0.0, visS1 - fullS1));
      m_first->setSize(QSizeF(w, fullS1));
      m_first->setOpacity(std::clamp<qreal>(progress * 1.25, 0.0, 1.0));
      if (auto* fl = qobject_cast<FlexItem*>(m_first)) fl->relayout(false);

      m_handleLine->setPosition(QPointF(0.0, visS1));
      m_handleLine->setSize(QSizeF(w, 1.0));
      m_handleDrag->setPosition(QPointF(0.0, visS1 - 3.0));
      m_handleDrag->setSize(QSizeF(w, 7.0));
    }
    if (m_second) {
      const qreal y2 = showFirst ? visS1 : 0.0;
      m_second->setPosition(QPointF(0.0, y2));
      m_second->setSize(QSizeF(w, std::max<qreal>(0.0, h - y2)));
      if (auto* fl = qobject_cast<FlexItem*>(m_second)) fl->relayout(false);
    }
  }
}

void SplitView::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  layoutPanes();
}

// ImageView (Zero-QQmlEngine HiDPI QSGImageNode)
ImageView::ImageView(QQuickItem* parent)
    : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
  setClip(true);
  setImplicitWidth(64.0);
  setImplicitHeight(64.0);
}

void ImageView::setImage(const QImage& image) {
  if (image.isNull()) {
    clear();
    return;
  }
  const qint64 key = image.cacheKey();
  if (key != 0 && key == m_sourceCacheKey && !m_image.isNull()) return;
  m_sourceCacheKey = key;
  if (image.hasAlphaChannel()) {
    m_image = (image.format() == QImage::Format_ARGB32_Premultiplied)
        ? image
        : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  } else {
    m_image = (image.format() == QImage::Format_RGB32 || image.format() == QImage::Format_RGBX8888)
        ? image
        : image.convertToFormat(QImage::Format_RGB32);
  }
  m_texDirty = true;
  update();
}

void ImageView::setFilePath(const QString& path) {
  QImageReader reader(path);
  reader.setAutoTransform(true);
  setImage(reader.read());
}

void ImageView::clear() {
  if (m_image.isNull() && m_sourceCacheKey == 0) return;
  m_image = QImage();
  m_sourceCacheKey = 0;
  m_texDirty = true;
  update();
}

void ImageView::setFit(ImageFit fit) {
  if (m_fit == fit) return;
  m_fit = fit;
  m_texDirty = true;
  update();
}

void ImageView::setRadius(qreal r) {
  if (qFuzzyCompare(m_radius, r)) return;
  m_radius = std::max<qreal>(0.0, r);
  m_texDirty = true;
  update();
}

void ImageView::setFixedSize(qreal w, qreal h) {
  setImplicitWidth(w);
  setImplicitHeight(h);
  setSize(QSizeF(w, h));
}

void ImageView::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  if (newGeo.size() != oldGeo.size()) {
    if (m_radius > 0.0) m_texDirty = true;
    update();
  }
}

void ImageView::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
    if (m_radius > 0.0) {
      m_texDirty = true;
      update();
    }
  }
}

QSGNode* ImageView::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  if (m_image.isNull() || !window() || width() <= 0.0 || height() <= 0.0) {
    delete oldNode;
    return nullptr;
  }
  auto* node = static_cast<QSGImageNode*>(oldNode);
  if (!node) {
    node = window()->createImageNode();
    node->setOwnsTexture(true);
    node->setFiltering(QSGTexture::Linear);
    m_texDirty = true;
  }

  const qreal iw = m_image.width();
  const qreal ih = m_image.height();

  if (m_radius > 0.0) {
    const qreal dpr = window()->effectiveDevicePixelRatio();
    const int rawW = std::max(1, static_cast<int>(std::lround(width() * dpr)));
    const int rawH = std::max(1, static_cast<int>(std::lround(height() * dpr)));
    const qreal capScale = std::min<qreal>(1.0, 2048.0 / std::max(rawW, rawH));
    const QSize targetPx(std::max(1, static_cast<int>(std::lround(rawW * capScale))),
                         std::max(1, static_cast<int>(std::lround(rawH * capScale))));
    if (m_texDirty || targetPx != m_lastRenderPx) {
      m_texDirty = false;
      m_lastRenderPx = targetPx;
      QImage rounded(targetPx, QImage::Format_ARGB32_Premultiplied);
      rounded.setDevicePixelRatio(dpr * capScale);
      rounded.fill(Qt::transparent);

      QPainter p(&rounded);
      p.setRenderHint(QPainter::Antialiasing, true);
      p.setRenderHint(QPainter::SmoothPixmapTransform, true);
      const QPainterPath clip = detail::buildContinuousRectPath(
          QRectF(0.0, 0.0, width(), height()), m_radius, CornerCurve::Continuous);
      p.setClipPath(clip);

      QRectF src(0.0, 0.0, iw, ih);
      QRectF dst(0.0, 0.0, width(), height());
      if (m_fit == ImageFit::Contain && iw > 0 && ih > 0) {
        const qreal sc = std::min(width() / iw, height() / ih);
        const qreal dw = iw * sc;
        const qreal dh = ih * sc;
        dst = QRectF((width() - dw) * 0.5, (height() - dh) * 0.5, dw, dh);
      } else if (m_fit == ImageFit::Cover && iw > 0 && ih > 0) {
        const qreal sc = std::max(width() / iw, height() / ih);
        const qreal sw = width() / sc;
        const qreal sh = height() / sc;
        src = QRectF((iw - sw) * 0.5, (ih - sh) * 0.5, sw, sh);
      }
      p.drawImage(dst, m_image, src);
      p.end();

      QQuickWindow::CreateTextureOptions opts = QQuickWindow::TextureHasAlphaChannel;
      if (targetPx.width() <= 256 && targetPx.height() <= 256) opts |= QQuickWindow::TextureCanUseAtlas;
      QSGTexture* tex = window()->createTextureFromImage(rounded, opts);
      if (!tex) {
        delete node;
        return nullptr;
      }
      m_lastMipmapped = false;
      node->setMipmapFiltering(QSGTexture::None);
      node->setTexture(tex);
    }
    node->setSourceRect(QRectF(0.0, 0.0, m_lastRenderPx.width(), m_lastRenderPx.height()));
    node->setRect(QRectF(0.0, 0.0, width(), height()));
    return node;
  }

  QRectF dst(0.0, 0.0, width(), height());
  QRectF src(0.0, 0.0, iw, ih);

  if (m_fit == ImageFit::Contain && iw > 0 && ih > 0) {
    const qreal scale = std::min(width() / iw, height() / ih);
    const qreal dw = iw * scale;
    const qreal dh = ih * scale;
    dst = QRectF((width() - dw) * 0.5, (height() - dh) * 0.5, dw, dh);
  } else if (m_fit == ImageFit::Cover && iw > 0 && ih > 0) {
    const qreal scale = std::max(width() / iw, height() / ih);
    const qreal sw = width() / scale;
    const qreal sh = height() / scale;
    src = QRectF((iw - sw) * 0.5, (ih - sh) * 0.5, sw, sh);
  }

  const qreal dpr = window()->effectiveDevicePixelRatio();
  const int dstPhysW = std::max(1, static_cast<int>(std::lround(dst.width() * dpr)));
  const int dstPhysH = std::max(1, static_cast<int>(std::lround(dst.height() * dpr)));
  const QSize targetPx(dstPhysW, dstPhysH);
  const bool isDownscaled = (src.width() > dstPhysW * 1.02 || src.height() > dstPhysH * 1.02);
  // For small icons/badges (<= 256px) drawn with Contain/Stretch, area-filter once to exact physical pixels
  // for crisp 1:1 HiDPI edges; for larger images, enable GPU trilinear mipmaps to prevent aliasing.
  const bool useExactPrescale =
      isDownscaled && m_fit != ImageFit::Cover && m_image.width() <= 256 && m_image.height() <= 256;
  const bool wantMipmaps = isDownscaled && !useExactPrescale;

  if (m_texDirty || (useExactPrescale && targetPx != m_lastRenderPx) || (wantMipmaps != m_lastMipmapped)) {
    m_texDirty = false;
    m_lastMipmapped = wantMipmaps;
    QImage uploadImg = m_image;
    if (useExactPrescale) {
      m_lastRenderPx = targetPx;
      uploadImg = m_image.scaled(targetPx, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    } else {
      m_lastRenderPx = QSize(m_image.width(), m_image.height());
    }

    QQuickWindow::CreateTextureOptions opts =
        uploadImg.hasAlphaChannel() ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::TextureIsOpaque;
    if (wantMipmaps) {
      opts |= QQuickWindow::TextureHasMipmaps;
    } else if (uploadImg.width() <= 256 && uploadImg.height() <= 256) {
      opts |= QQuickWindow::TextureCanUseAtlas;
    }
    QSGTexture* tex = window()->createTextureFromImage(uploadImg, opts);
    if (!tex) {
      delete node;
      return nullptr;
    }
    node->setMipmapFiltering(wantMipmaps ? QSGTexture::Linear : QSGTexture::None);
    node->setTexture(tex);
  }

  if (useExactPrescale) {
    const QPointF sceneOrigin = mapToScene(QPointF(0.0, 0.0));
    const qreal snappedX = std::round((sceneOrigin.x() + dst.x()) * dpr) / dpr - sceneOrigin.x();
    const qreal snappedY = std::round((sceneOrigin.y() + dst.y()) * dpr) / dpr - sceneOrigin.y();
    node->setSourceRect(QRectF(0.0, 0.0, m_lastRenderPx.width(), m_lastRenderPx.height()));
    node->setRect(QRectF(snappedX, snappedY, static_cast<qreal>(m_lastRenderPx.width()) / dpr,
                         static_cast<qreal>(m_lastRenderPx.height()) / dpr));
  } else {
    node->setSourceRect(src);
    node->setRect(dst);
  }
  return node;
}

// VirtualGrid (O(1) Recycled 2D Grid on QQuickFlickable)
VirtualGrid::VirtualGrid(QQuickItem* parent)
    : QQuickItem(parent) {
  auto* f = new detail::SmoothFlickable(this);
  m_flick = f;

  m_scrollThumb = detail::createOverlayScrollbar(this);

  connect(f, &QQuickFlickable::contentYChanged, this, [this]() {
    syncViewport(false);
    syncScrollbar();
  });
  connect(&Theme::instance(), &Theme::changed, this, [this]() {
    syncScrollbar();
    syncViewport(true);
  });
}

VirtualGrid::~VirtualGrid() { clearCells(true); }

void VirtualGrid::clearCells(bool synchronous) {
  auto destroyCell = [synchronous](std::unique_ptr<VirtualRow>& cell) {
    if (!cell) return;
    if (QQuickItem* item = cell->rootItem()) {
      if (auto* fl = qobject_cast<FlexItem*>(item)) {
        fl->setOnClick({});
        fl->setOnClickEx({});
        fl->setOnDoubleClick({});
        fl->setOnContextMenu({});
        fl->setOnDragStart({});
        fl->setOnDragFinished({});
        fl->setOnDrop({}, {});
      }
      item->setVisible(false);
      item->setParentItem(nullptr);
      if (synchronous) delete item;
      else item->deleteLater();
    }
    cell.reset();
  };
  for (auto& [idx, cell] : m_active) destroyCell(cell);
  m_active.clear();
  for (auto& cell : m_freePool) destroyCell(cell);
  m_freePool.clear();
}

void VirtualGrid::setCellSize(qreal width, qreal height) {
  m_cellW = std::max<qreal>(32.0, width);
  m_cellH = std::max<qreal>(32.0, height);
  updateContentHeight();
  syncViewport(true);
}

void VirtualGrid::setSpacing(qreal px) {
  m_spacing = std::max<qreal>(0.0, px);
  updateContentHeight();
  syncViewport(true);
}

void VirtualGrid::setPadding(qreal px) {
  m_padding = std::max<qreal>(0.0, px);
  updateContentHeight();
  syncViewport(true);
}

void VirtualGrid::setOverscanRows(int rows) {
  m_overscanRows = std::clamp(rows, 1, 6);
  syncViewport(false);
}

void VirtualGrid::setCellFactory(std::function<std::unique_ptr<VirtualRow>(QQuickItem*)> factory) {
  m_factory = std::move(factory);
  clearCells();
  syncViewport(true);
}

void VirtualGrid::setCount(int count) {
  m_count = std::max(0, count);
  updateContentHeight();
  syncViewport(true);
  syncScrollbar();
}

void VirtualGrid::refreshVisible() { syncViewport(true); }

void VirtualGrid::scrollToIndex(int index) {
  if (m_count <= 0) return;
  index = std::clamp(index, 0, m_count - 1);
  const int cols = computeColumns();
  const int row = index / cols;
  const qreal rowStride = m_cellH + m_spacing;
  const qreal itemTop = m_padding + row * rowStride;
  const qreal itemBot = itemTop + m_cellH;
  auto* f = asFlick(m_flick);
  const qreal vh = height();
  const qreal curY = f->contentY();
  const qreal maxScroll = std::max<qreal>(0.0, f->contentHeight() - vh);
  if (vh <= 0.0) {
    f->setContentY(std::clamp(itemTop, 0.0, maxScroll));
    return;
  }
  if (itemTop < curY) {
    f->setContentY(std::clamp(itemTop, 0.0, maxScroll));
  } else if (itemBot > curY + vh) {
    f->setContentY(std::clamp(itemBot - vh, 0.0, maxScroll));
  }
}

int VirtualGrid::visibleRows() const noexcept {
  const qreal stride = std::max<qreal>(1.0, m_cellH + m_spacing);
  return std::max(1, static_cast<int>(std::floor(height() / stride)));
}

void VirtualGrid::ensureBgMouseArea() {
  if (m_bgMouse) return;
  auto* f = asFlick(m_flick);
  auto* ma = new QQuickMouseArea(f->contentItem());
  ma->setZ(-1);
  ma->setAcceptedButtons(Qt::LeftButton | Qt::RightButton);
  ma->setSize(QSizeF(width(), std::max(height(), f->contentHeight())));
  connect(ma, &QQuickMouseArea::clicked, this, [this](QQuickMouseEvent* ev) {
    if (!ev) return;
    if (ev->button() == Qt::RightButton) {
      if (m_onBgContextMenu) m_onBgContextMenu(m_bgMouse->mapToScene(QPointF(ev->x(), ev->y())));
    } else if (ev->button() == Qt::LeftButton) {
      if (m_onBgClick) m_onBgClick();
    }
  });
  m_bgMouse = ma;
}

void VirtualGrid::setOnBackgroundClick(std::function<void()> cb) {
  m_onBgClick = std::move(cb);
  if (m_onBgClick) ensureBgMouseArea();
}

void VirtualGrid::setOnBackgroundContextMenu(std::function<void(QPointF)> cb) {
  m_onBgContextMenu = std::move(cb);
  if (m_onBgContextMenu) ensureBgMouseArea();
}

int VirtualGrid::computeColumns() const noexcept {
  const qreal avail = std::max<qreal>(m_cellW, width() - m_padding * 2.0 - 6.0);
  return std::max(1, static_cast<int>(std::floor((avail + m_spacing) / (m_cellW + m_spacing))));
}

void VirtualGrid::updateContentHeight() {
  auto* f = asFlick(m_flick);
  const int cols = computeColumns();
  const int rows = (m_count + cols - 1) / cols;
  const qreal totalH = rows > 0 ? (m_padding * 2.0 + rows * m_cellH + (rows - 1) * m_spacing) : 0.0;
  f->setContentHeight(totalH);
  if (m_bgMouse) m_bgMouse->setSize(QSizeF(width(), std::max(height(), totalH)));
  const qreal maxScroll = std::max<qreal>(0.0, totalH - height());
  if (f->contentY() > maxScroll) f->setContentY(maxScroll);
}

void VirtualGrid::syncScrollbar() {
  detail::syncOverlayScrollbar(m_flick, m_scrollThumb, width(), height());
}

void VirtualGrid::syncViewport(bool forceRebind) {
  if (!m_factory || !isVisible() || width() <= 0.0 || height() <= 0.0) return;
  auto* f = asFlick(m_flick);
  if (m_count <= 0) {
    for (auto& [idx, cell] : m_active) {
      cell->boundIndex = -1;
      if (auto* fl = qobject_cast<FlexItem*>(cell->rootItem())) fl->resetHover();
      cell->rootItem()->setVisible(false);
      m_freePool.push_back(std::move(cell));
    }
    m_active.clear();
    return;
  }

  const qreal avail = std::max<qreal>(m_cellW, width() - m_padding * 2.0 - 6.0);
  const int cols = computeColumns();
  const int totalRows = (m_count + cols - 1) / cols;
  const qreal rowStride = m_cellH + m_spacing;
  // Distribute remaining horizontal width evenly across column slots (GNOME GtkGridView behavior)
  // so resizing dynamically adjusts inter-column spacing instead of leaving dead space on the right.
  const qreal slotW = avail / static_cast<qreal>(cols);
  const qreal cellOffsetX = std::max<qreal>(0.0, (slotW - m_cellW) * 0.5);
  const qreal y = std::max<qreal>(0.0, f->contentY() - m_padding);

  const int firstRow = std::clamp(static_cast<int>(std::floor(y / rowStride)) - m_overscanRows, 0, totalRows - 1);
  const int lastRow = std::clamp(static_cast<int>(std::ceil((y + height()) / rowStride)) + m_overscanRows, 0, totalRows - 1);
  const int firstIdx = firstRow * cols;
  const int lastIdx = std::min(m_count - 1, (lastRow + 1) * cols - 1);

  for (auto it = m_active.begin(); it != m_active.end();) {
    if (it->first < firstIdx || it->first > lastIdx) {
      it->second->boundIndex = -1;
      if (auto* fl = qobject_cast<FlexItem*>(it->second->rootItem())) fl->resetHover();
      it->second->rootItem()->setVisible(false);
      m_freePool.push_back(std::move(it->second));
      it = m_active.erase(it);
    } else {
      ++it;
    }
  }

  for (int idx = firstIdx; idx <= lastIdx; ++idx) {
    const int r = idx / cols;
    const int c = idx % cols;
    const QPointF pos(std::floor(m_padding + c * slotW + cellOffsetX), m_padding + r * rowStride);

    auto it = m_active.find(idx);
    if (it != m_active.end()) {
      QQuickItem* item = it->second->rootItem();
      item->setPosition(pos);
      if (!qFuzzyCompare(item->width(), m_cellW) || !qFuzzyCompare(item->height(), m_cellH)) {
        item->setSize(QSizeF(m_cellW, m_cellH));
        if (auto* fl = qobject_cast<FlexItem*>(item)) fl->relayout(false);
      }
      if (forceRebind) {
        it->second->bind(idx);
        if (auto* fl = qobject_cast<FlexItem*>(item)) fl->relayout(false);
      }
      continue;
    }

    std::unique_ptr<VirtualRow> cell;
    if (!m_freePool.empty()) {
      cell = std::move(m_freePool.back());
      m_freePool.pop_back();
    } else {
      cell = m_factory(f->contentItem());
    }
    if (!cell) continue;
    QQuickItem* item = cell->rootItem();
    if (!item) continue;
    item->setPosition(pos);
    item->setSize(QSizeF(m_cellW, m_cellH));
    cell->bind(idx);
    item->setVisible(true);
    if (auto* fl = qobject_cast<FlexItem*>(item)) fl->relayout(false);
    m_active.emplace(idx, std::move(cell));
  }
}

void VirtualGrid::geometryChange(const QRectF& newGeo, const QRectF& oldGeo) {
  QQuickItem::geometryChange(newGeo, oldGeo);
  auto* f = asFlick(m_flick);
  f->setSize(newGeo.size());
  f->setContentWidth(newGeo.width());
  updateContentHeight();
  if (m_bgMouse) m_bgMouse->setSize(QSizeF(newGeo.width(), std::max(newGeo.height(), f->contentHeight())));
  syncViewport(false);
  syncScrollbar();
}

void VirtualGrid::itemChange(ItemChange change, const ItemChangeData& value) {
  QQuickItem::itemChange(change, value);
  if (change == ItemVisibleHasChanged && value.boolValue) {
    updateContentHeight();
    syncViewport(true);
    syncScrollbar();
  }
}

} // namespace lerp::kit
