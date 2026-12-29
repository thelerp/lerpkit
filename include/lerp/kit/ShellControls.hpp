#pragma once

#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Motion.hpp"
#include "lerp/kit/ShellSurface.hpp"

#include <QPointer>
#include <QQuickPaintedItem>
#include <QScreen>

#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace lerp::kit {

using Item = QQuickItem;
class SystemGlyph;

class ImageItem final : public QQuickItem {
  Q_OBJECT
public:
  enum class FillMode { Stretch, PreserveAspectFit, PreserveAspectCrop };

  explicit ImageItem(Item* parent = nullptr);
  void setImage(const QImage& image, bool mipmap = false);
  [[nodiscard]] bool hasImage() const noexcept { return !m_image.isNull(); }
  void setFillMode(FillMode mode);
  void setCornerRadius(qreal radius);
  void setOnDprChanged(std::function<void()> cb) { m_onDprChanged = std::move(cb); }

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void geometryChange(const QRectF& next, const QRectF& previous) override;

private:
  QImage m_image;
  FillMode m_mode = FillMode::Stretch;
  qreal m_radius = Tokens::Radius::None;
  qreal m_dpr = 1.0;
  bool m_mipmap = false;
  bool m_textureDirty = true;
  std::function<void()> m_onDprChanged;
};

// Transparent outside-click catcher on a separate compositor layer.
// Backed by a 1x1 transparent wl_shm buffer + wp_viewporter (zero GPU/VRAM).
class DismissLayer final : public QWindow {
  Q_OBJECT
public:
  explicit DismissLayer(QWindow* parent = nullptr);

  void openOn(QScreen* screen, const QString& layerNs = QStringLiteral("lerp-bar-dismiss"));
  void dismissClose();

signals:
  void clickedOutside();

protected:
  void exposeEvent(QExposeEvent* ev) override;
  void resizeEvent(QResizeEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void keyPressEvent(QKeyEvent* ev) override;
};

// Minimal interactive click/hover/wheel item for custom overlay rows & tiles.
class InteractiveArea final : public QQuickItem {
  Q_OBJECT
public:
  explicit InteractiveArea(Item* parent = nullptr);

  std::function<void()> onClick;
  std::function<void()> onRightClick;
  std::function<void(bool hovered)> onHoverChanged;
  std::function<void(int deltaY)> onWheel;

  [[nodiscard]] bool isHovered() const noexcept { return m_hovered; }

protected:
  void hoverEnterEvent(QHoverEvent* ev) override;
  void hoverLeaveEvent(QHoverEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void mouseUngrabEvent() override;
  void wheelEvent(QWheelEvent* ev) override;

private:
  bool m_hovered = false;
  Qt::MouseButton m_pressed = Qt::NoButton;
};

// Base class for all Wayland layer-shell QQuickWindows (Bar, Dock, Desktop, OSD, Overlays).
// Guarantees transparent frameless setup, cached LayerSurfaceConfig + QRegion input mask
// automatically re-applied on QPlatformSurfaceEvent::SurfaceCreated and exposeEvent,
// and deferred swapchain memory trimming on hide.
class LayerWindow : public QQuickWindow {
  Q_OBJECT

public:
  explicit LayerWindow(QWindow* parent = nullptr);
  ~LayerWindow() override;

  void setLayerConfig(const LayerSurfaceConfig& cfg);

  // Empty means click-through. Clear the mask to restore full input.
  void setInputMaskRegion(const QRegion& region);
  void clearInputMaskRegion();
  void hideAndTrim(int delayMs = 1500);

  [[nodiscard]] qreal displayDpr() const noexcept;
  [[nodiscard]] QString currentScreenName() const;

protected:
  bool event(QEvent* ev) override;
  void exposeEvent(QExposeEvent* ev) override;

private:
  void applySurfaceState();
  std::optional<LayerSurfaceConfig> m_layerCfg;
  std::optional<QRegion> m_inputMask;
};

// Subclasses choose the target screen and opening geometry. The base routes
// outside clicks and Escape through the same interruptible close transition.
class OverlayWindow : public LayerWindow {
  Q_OBJECT
public:
  explicit OverlayWindow(QWindow* parent = nullptr);
  explicit OverlayWindow(bool useDismissLayer, QWindow* parent = nullptr);
  ~OverlayWindow() override;

  [[nodiscard]] bool isOpen() const noexcept { return m_open; }

signals:
  void closed();

protected:
  virtual bool handleEscape();
  virtual void onBeforeClose();
  virtual void onFinishClose();
  void openDismissLayer(QScreen* screen, const QString& ns = QStringLiteral("lerp-bar-dismiss"));
  void closeDismissLayer();
  void keyPressEvent(QKeyEvent* ev) override;

  QPointer<QScreen> m_screen;
  std::unique_ptr<DismissLayer> m_dismiss;
  OverlayTransition* m_transition;
  bool m_open = false;
};

namespace ui {

void place(Item* item, qreal x, qreal y, qreal w, qreal h);

FlexItem* makeFlex(Item* parent, qreal x, qreal y, qreal w, qreal h,
                   CornerCurve curve = CornerCurve::Continuous);

InteractiveArea* makeHit(Item* parent, qreal x, qreal y, qreal w, qreal h, qreal z = 3.0);

SystemGlyph* makeGlyph(Item* parent, const QString& kind, qreal x, qreal y, qreal sz, qreal z = 2.0);

Label* makeLabel(Item* parent, const QString& text, int px, QFont::Weight weight, qreal x, qreal y, qreal w,
                 qreal h, TextAlign align = TextAlign::Start, TextElide elide = TextElide::Right,
                 int maxLines = 1, bool wrap = false);

FlexItem* makeHairline(Item* parent, qreal x, qreal y, qreal w, const QColor& color, qreal z = 2.0);

} // namespace ui

// Unified draggable + wheel-adjustable + mouseUngrabEvent-safe slider.
class CapsuleSlider final : public QQuickPaintedItem {
  Q_OBJECT

public:
  enum class Style {
    SlimHorizontal,
    CapsuleHorizontal,
    VerticalCapsule, // Full-tile rounded vertical fill from bottom (Control Center 1x2)
  };

  explicit CapsuleSlider(Style style = Style::SlimHorizontal, Item* parent = nullptr);

  void setValue(double v01);
  [[nodiscard]] double value() const noexcept { return m_value; }
  void setColors(const QColor& trackColor, const QColor& fillColor, const QColor& borderColor = {});
  void setCornerRadius(qreal radius);

  void paint(QPainter* painter) override;

  std::function<void(double)> onChanged;
  std::function<void(bool)> onDragChanged;

protected:
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void mouseUngrabEvent() override;
  void wheelEvent(QWheelEvent* ev) override;

private:
  void applyPointer(const QPointF& pos);
  void applyValue(double value);
  void endDrag();

  Style m_style = Style::SlimHorizontal;
  double m_value = 0.5;
  QColor m_trackColor;
  QColor m_fillColor;
  QColor m_borderColor;
  qreal m_radius = Tokens::Radius::Pill;
  bool m_dragging = false;
};

// Unified thresholded drag-vs-click gesture area with reference-item coordinate mapping,
// hover tracking, right-click support, and mouseUngrabEvent cleanup.
class DragArea final : public QQuickItem {
  Q_OBJECT

public:
  explicit DragArea(Item* referenceItem, Item* parent = nullptr);

  void setThresholdPx(qreal px) noexcept { m_thresholdSq = px * px; }
  void setEnabledForDrag(bool enabled) noexcept { m_dragEnabled = enabled; }
  void setIdleCursor(Qt::CursorShape shape);
  void setDragCursor(Qt::CursorShape shape) noexcept { m_dragCursor = shape; }
  void setAcceptRightClick(bool accept);

  std::function<void(bool hovered, bool pressed)> onVisualState;
  std::function<void(const QPointF& localPos, bool active)> onHoverPos;
  std::function<void()> onRightClick;
  std::function<void(const QPointF& refPos)> onPressed;
  std::function<void(const QPointF& refPos, const QPointF& refDelta)> onDragStart;
  std::function<void(const QPointF& refPos, const QPointF& refDelta)> onDragMove;
  std::function<void(const QPointF& refPos, bool dragged, bool inside)> onReleased;
  std::function<void(bool wasDragged)> onCanceled;

protected:
  void hoverEnterEvent(QHoverEvent* ev) override;
  void hoverMoveEvent(QHoverEvent* ev) override;
  void hoverLeaveEvent(QHoverEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void mouseUngrabEvent() override;

private:
  [[nodiscard]] QPointF toRef(const QPointF& localPos) const;

  QPointer<Item> m_ref;
  qreal m_thresholdSq = 25.0; // 5px default
  bool m_dragEnabled = true;
  bool m_hovered = false;
  bool m_pressed = false;
  bool m_dragging = false;
  QPointF m_pressRef;
  Qt::CursorShape m_idleCursor = Qt::OpenHandCursor;
  Qt::CursorShape m_dragCursor = Qt::ClosedHandCursor;
};

} // namespace lerp::kit
