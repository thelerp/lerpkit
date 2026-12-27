#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPointF>
#include <QQuickItem>
#include <QString>
#include <QTimer>

#include <memory>
#include <utility>
#include <vector>

class QEvent;
class QFocusEvent;
class QHoverEvent;
class QInputMethodEvent;
class QKeyEvent;
class QMouseEvent;
class QTextLayout;
class QTouchEvent;
class QWheelEvent;

namespace lerp::kit::detail {

class ContinuousRect;
class TextItem;

// Hover, press, click, and double-click pointer surface.
class PointerArea final : public QQuickItem {
  Q_OBJECT
public:
  explicit PointerArea(QQuickItem* parent = nullptr);

  void setHoverEnabled(bool enabled);
  [[nodiscard]] bool hovered() const noexcept { return m_hovered; }
  [[nodiscard]] bool isPressed() const noexcept { return m_pressed; }

  void setAcceptedButtons(Qt::MouseButtons buttons);
  void setCursorShape(Qt::CursorShape shape);
  void unsetCursorShape();
  void setPreventStealing(bool prevent);

signals:
  void hoveredChanged();
  void pressedChanged();
  void pressed(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
  void positionChanged(QPointF pos, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
  void released(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
  void clicked(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
  void doubleClicked(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
  void canceled();

protected:
  void hoverEnterEvent(QHoverEvent* ev) override;
  void hoverMoveEvent(QHoverEvent* ev) override;
  void hoverLeaveEvent(QHoverEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void mouseDoubleClickEvent(QMouseEvent* ev) override;
  void mouseUngrabEvent() override;
  void touchUngrabEvent() override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  void setHoveredState(bool h);
  void setPressedState(bool p);
  void cancelInteraction();

  bool m_hovered = false;
  bool m_pressed = false;
  bool m_preventStealing = false;
  Qt::MouseButtons m_pressedButtons = Qt::NoButton;
  Qt::MouseButtons m_suppressedClickButtons = Qt::NoButton;
};

// Vertical scroll container with accelerated wheel, touchpad, nested scroll
// chaining, and touchscreen kinetic inertia.
class SmoothScrollArea final : public QQuickItem {
  Q_OBJECT
public:
  explicit SmoothScrollArea(QQuickItem* parent = nullptr);

  [[nodiscard]] QQuickItem* contentItem() const noexcept { return m_content; }

  [[nodiscard]] qreal contentY() const noexcept { return m_contentY; }
  void setContentY(qreal y);

  [[nodiscard]] qreal contentWidth() const noexcept { return m_contentW; }
  void setContentWidth(qreal w);

  [[nodiscard]] qreal contentHeight() const noexcept { return m_contentH; }
  void setContentHeight(qreal h);

  void cancelWheelAnim();
  void wheelEvent(QWheelEvent* ev) override;

signals:
  void contentYChanged();

protected:
  bool childMouseEventFilter(QQuickItem* item, QEvent* ev) override;
  void touchEvent(QTouchEvent* ev) override;
  void touchUngrabEvent() override;
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void mouseUngrabEvent() override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  void applyContentY(qreal y);
  void startTouchInertia(qreal maxY);
  void resetTouchState();
  [[nodiscard]] bool exceedsVerticalDragThreshold(QPointF curPos) const;
  void advanceTouchDrag(qreal curY);
  void syncContentPosition();

  QQuickItem* m_content = nullptr;
  qreal m_contentY = 0.0;
  qreal m_contentW = 0.0;
  qreal m_contentH = 0.0;
  qreal m_targetY = 0.0;
  bool m_animActive = false;
  QElapsedTimer m_wheelTimer;
  int m_wheelStreak = 0;
  int m_lastWheelDir = 0;
  qreal m_wheelAngleAccum = 0.0;
  qreal m_wheelPixelRemainder = 0.0;
  bool m_gestureScrolled = false;

  bool m_touchActive = false;
  bool m_touchDragging = false;
  bool m_mouseTouchActive = false;
  int m_touchPointId = -1;
  QPointF m_touchPressPos;
  qreal m_touchLastY = 0.0;
  qreal m_touchVelocityY = 0.0; // dp/sec
  QElapsedTimer m_touchTimer;
};

// Single-line text editor with grapheme/word navigation, coalesced undo/redo,
// Wayland IME preedit, primary selection, and password echo mode.
class TextInputItem final : public QQuickItem {
  Q_OBJECT
public:
  enum EchoMode { Normal = 0, Password = 1 };

  explicit TextInputItem(QQuickItem* parent = nullptr);

  void setText(const QString& text);
  [[nodiscard]] const QString& text() const noexcept { return m_text; }

  void setFont(const QFont& font);
  [[nodiscard]] const QFont& font() const noexcept { return m_font; }

  void setColor(const QColor& color);
  void setSelectionColor(const QColor& color);
  void setSelectedTextColor(const QColor& color);

  void setVAlign(Qt::Alignment align);
  void setEchoMode(EchoMode mode);
  void setSelectByMouse(bool enable) noexcept { m_selectByMouse = enable; }
  void setFocusOnPress(bool enable) noexcept { m_focusOnPress = enable; }
  void setAutoScroll(bool enable) noexcept { m_autoScroll = enable; }

  void select(int start, int end);
  void selectAll();
  void deselect();
  void setCursorPosition(int pos);
  [[nodiscard]] int cursorPosition() const noexcept { return m_cursor; }
  [[nodiscard]] bool canUndo() const noexcept { return m_undoIndex > 0; }
  [[nodiscard]] bool canRedo() const noexcept { return m_undoIndex + 1 < m_undoStack.size(); }
  void undo();
  void redo();
  void copySelection() const;
  void cutSelection();
  void pasteFromClipboard(bool primarySelection = false);
  void clear();

  [[nodiscard]] QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
  void textChanged();
  void accepted();
  void cursorPositionChanged();

protected:
  void keyPressEvent(QKeyEvent* ev) override;
  void inputMethodEvent(QInputMethodEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mouseDoubleClickEvent(QMouseEvent* ev) override;
  void focusInEvent(QFocusEvent* ev) override;
  void focusOutEvent(QFocusEvent* ev) override;
  void geometryChange(const QRectF& newGeo, const QRectF& oldGeo) override;

private:
  enum class EditKind { None, Insert, Delete, Replace };

  struct UndoSnapshot {
    QString text;
    int cursor = 0;
    int anchor = 0;
  };

  [[nodiscard]] QString displayString() const;
  [[nodiscard]] qreal xForPos(int pos) const;
  [[nodiscard]] int posForX(qreal localX) const;
  [[nodiscard]] bool hasSelection() const noexcept { return m_anchor != m_cursor; }
  [[nodiscard]] int selStart() const noexcept { return std::min(m_anchor, m_cursor); }
  [[nodiscard]] int selEnd() const noexcept { return std::max(m_anchor, m_cursor); }
  [[nodiscard]] int prevCharPos(int pos) const;
  [[nodiscard]] int nextCharPos(int pos) const;
  [[nodiscard]] int wordLeft(int pos) const;
  [[nodiscard]] int wordRight(int pos) const;
  void pushUndoState(EditKind kind);
  void resetUndoHistory();
  void applyUndoSnapshot(const UndoSnapshot& snap);
  void updatePrimarySelection() const;
  void updateInputMethod() const;
  void finishCursorMove();
  void replaceSelection(const QString& replacement, EditKind kind = EditKind::Replace);
  void resetCaretBlink();
  void syncVisuals();

  QString m_text;
  QString m_preedit;
  QFont m_font;
  QColor m_color = Qt::white;
  QColor m_selColor = QColor(0x0a, 0x84, 0xff);
  QColor m_selTextColor = Qt::white;
  Qt::Alignment m_vAlign = Qt::AlignVCenter;
  EchoMode m_echoMode = Normal;
  bool m_selectByMouse = true;
  bool m_focusOnPress = true;
  bool m_autoScroll = true;

  int m_cursor = 0;
  int m_anchor = 0;
  qreal m_scrollX = 0.0;
  bool m_caretOn = true;

  std::vector<UndoSnapshot> m_undoStack;
  std::size_t m_undoIndex = 0;
  EditKind m_lastEditKind = EditKind::None;
  QElapsedTimer m_lastEditTimer;

  QElapsedTimer m_clickTimer;
  QPointF m_lastClickPos;
  int m_clickCount = 0;

  ContinuousRect* m_selRect = nullptr;
  TextItem* m_textView = nullptr;
  ContinuousRect* m_preeditLine = nullptr;
  ContinuousRect* m_caretRect = nullptr;
  QTimer* m_blinkTimer = nullptr;
};

} // namespace lerp::kit::detail
