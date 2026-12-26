#pragma once

#include <QColor>
#include <QImage>
#include <QQuickItem>
#include <QString>
#include <QStringList>

namespace lerp::kit {

// HiDPI vector-rendered system & status bar glyph item (GPU-atlased QSGTexture).
class SystemGlyph final : public QQuickItem {
  Q_OBJECT
public:
  explicit SystemGlyph(QQuickItem* parent = nullptr);
  ~SystemGlyph() override = default;

  [[nodiscard]] QString kind() const { return m_kind; }
  void setKind(const QString& kind);

  [[nodiscard]] QColor color() const noexcept { return m_color; }
  void setColor(const QColor& color);

  [[nodiscard]] qreal level() const noexcept { return m_level; }
  void setLevel(qreal level);

  using QQuickItem::setFlag;
  [[nodiscard]] bool flag() const noexcept { return m_flag; }
  void setFlag(bool flag);

  [[nodiscard]] QStringList kinds() const { return allKinds(); }
  [[nodiscard]] bool knownKind() const noexcept { return m_knownKind; }

  [[nodiscard]] static const QStringList& allKinds();
  [[nodiscard]] static bool isKnownKind(const QString& kind);
  [[nodiscard]] static QImage renderGlyph(const QString& kind,
                                          int pixW,
                                          int pixH,
                                          const QColor& color,
                                          qreal level = 3.0,
                                          bool flag = false);

signals:
  void kindChanged();
  void colorChanged();
  void levelChanged();
  void flagChanged();

protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* updatePaintNodeData) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
  QString m_kind;
  QColor m_color = QColor(Qt::white);
  qreal m_level = 3.0;
  bool m_flag = false;
  bool m_knownKind = false;
};

} // namespace lerp::kit
