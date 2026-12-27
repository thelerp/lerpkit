#pragma once

#include "lerp/kit/Glass.hpp"
#include "lerp/kit/ui/Containers.hpp"
#include "lerp/kit/ui/Controls.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QColor>
#include <QFont>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace lerp::kit::ui {

// Translucent surface tokens for Liquid Glass shell popovers and plugin panels.
namespace popover {

[[nodiscard]] inline QColor wellBg() {
  return Theme::instance().isDark() ? QColor(255, 255, 255, 13) : QColor(0, 0, 0, 11);
}

[[nodiscard]] inline QColor trackBg() {
  return Theme::instance().isDark() ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 15);
}

[[nodiscard]] inline QColor activeSegmentBg() {
  return Theme::instance().isDark() ? QColor(255, 255, 255, 38) : QColor(255, 255, 255, 220);
}

[[nodiscard]] inline QColor pillOffBg() {
  return Theme::instance().isDark() ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 13);
}

[[nodiscard]] inline QColor sepColor() {
  return overlayPalette(Theme::instance().isDark(), Theme::instance().palette().accent).sep;
}

} // namespace popover

// 1px theme-reactive Liquid Glass hairline divider.
[[nodiscard]] inline Box Hairline() {
  return Box()
      .fixedHeight(Tokens::Border::Hairline)
      .onTheme([](FlexItem* line) {
        line->setCustomBackground(popover::sepColor(), 0.0);
      });
}

// Subtle recessed Liquid Glass well for maps, sparklines, and media previews.
[[nodiscard]] inline Box GlassWell(qreal radius = Tokens::Radius::Lg) {
  return Box()
      .clip(true)
      .onTheme([radius](FlexItem* box) {
        box->setCustomBackground(popover::wellBg(), radius);
      });
}

// Quiet section header aligned with PopoverRow content.
[[nodiscard]] inline HStack PopoverSectionHeader(const QString& title, qreal topPad = 0.0) {
  return HStack()
      .padding(topPad, Tokens::Space::Xs, Tokens::Space::None, Tokens::Space::Xs)
      .children(
          Text(title)
              .font(Tokens::Type::Caption, QFont::DemiBold)
              .color(ColorRole::TextMuted));
}

// Compact popover setting row with title + subtitle + trailing control (Switch, flat Combo, etc.).
// When trailingIsFlatCombo is true, right padding compensates for ComboBox's internal 8px pad so
// dropdown chevrons and Switch controls share the exact same visual right rail.
template <typename SubT>
[[nodiscard]] inline HStack PopoverRow(const QString& title,
                                       SubT&& subtitle,
                                       Child trailing,
                                       bool trailingIsFlatCombo = false,
                                       qreal rowHeight = 46.0) {
  return HStack()
      .align(FlexAlign::Center)
      .spacing(Tokens::Space::Sm)
      .fixedHeight(rowHeight)
      .padding(Tokens::Space::None,
               trailingIsFlatCombo ? Tokens::Space::None : Tokens::Space::Xs,
               Tokens::Space::None,
               Tokens::Space::Xs)
      .children(
          VStack()
              .spacing(1.0)
              .grow(1.0)
              .children(
                  Text(title)
                      .font(Tokens::Type::BodySm, QFont::Medium)
                      .color(ColorRole::Text)
                      .elide(TextElide::Right)
                      .maxLines(1),
                  Text(std::forward<SubT>(subtitle))
                      .font(Tokens::Type::Micro, QFont::Normal)
                      .color(ColorRole::TextMuted)
                      .elide(TextElide::Right)
                      .maxLines(1)),
          std::move(trailing));
}

// Full-width equal-segment Liquid Glass switcher (zero trailing dead space, builder-lifetime safe).
class SegmentedBar final : public FlexBuilderBase<SegmentedBar> {
public:
  struct Segment {
    QString id;
    QString label;
  };

  explicit SegmentedBar(std::vector<Segment> segments, QQuickItem* parent = nullptr)
      : FlexBuilderBase<SegmentedBar>(new FlexItem(FlexDirection::Row, parent))
      , m_ctrl(std::make_shared<Controller>()) {
    m_ctrl->track = m_item;
    m_ctrl->segments = std::move(segments);

    m_item->setAlign(FlexAlign::Center);
    m_item->setSpacing(2.0);
    m_item->setPadding(3.0, 3.0);

    auto ctrl = m_ctrl;
    lerp::kit::onTheme(detail::reactiveScope(m_item), [ctrl]() {
      if (FlexItem* track = ctrl->track.data()) {
        track->setCustomBackground(popover::trackBg(), Tokens::Radius::Md);
      }
      ctrl->syncVisuals();
    });

    buildSegments();
  }

  SegmentedBar& segmentHeight(qreal h) {
    m_ctrl->segHeight = h;
    for (const auto& seg : m_ctrl->segItems) {
      if (FlexItem* raw = seg.data()) raw->setFixedHeight(h);
    }
    return *this;
  }

  SegmentedBar& fontSize(int px) {
    m_ctrl->fontSize = px;
    for (const auto& lbl : m_ctrl->labels) {
      if (kit::Label* raw = lbl.data()) raw->setFontSize(px);
    }
    return *this;
  }

  SegmentedBar& compact() {
    m_item->setPadding(2.0, 2.0);
    m_ctrl->inset = 2.0;
    segmentHeight(26.0);
    fontSize(Tokens::Type::Caption);
    m_ctrl->syncVisuals();
    return *this;
  }

  SegmentedBar& selectedIndex(int idx) {
    m_ctrl->select(idx, false);
    return *this;
  }

  template <WritableSignalOf<int> S>
  SegmentedBar& bindIndex(const S& sig) {
    auto ctrl = m_ctrl;
    sig.observe(detail::reactiveScope(m_item), [ctrl](int idx) {
      ctrl->select(idx, false);
    });
    m_ctrl->onIndexChanged.add([sig](int idx) mutable {
      if (sig.peek() != idx) sig.set(idx);
    });
    return *this;
  }

  template <WritableSignalOf<QString> S>
  SegmentedBar& bindId(const S& sig) {
    auto ctrl = m_ctrl;
    sig.observe(detail::reactiveScope(m_item), [ctrl](const QString& id) {
      const int idx = ctrl->indexOfId(id);
      if (idx >= 0) ctrl->select(idx, false);
    });
    m_ctrl->onIdChanged.add([sig](const QString& id) mutable {
      if (sig.peek() != id) sig.set(id);
    });
    return *this;
  }

  SegmentedBar& onChanged(std::function<void(int)> cb) {
    m_ctrl->onIndexChanged.add(std::move(cb));
    return *this;
  }

  SegmentedBar& onIdChanged(std::function<void(const QString&)> cb) {
    m_ctrl->onIdChanged.add(std::move(cb));
    return *this;
  }

private:
  struct Controller {
    QPointer<FlexItem> track;
    std::vector<Segment> segments;
    std::vector<QPointer<FlexItem>> segItems;
    std::vector<QPointer<kit::Label>> labels;
    qreal segHeight = 28.0;
    qreal inset = 3.0;
    int fontSize = Tokens::Type::Label;
    int selected = 0;
    detail::CallbackSlot<int> onIndexChanged;
    detail::CallbackSlot<const QString&> onIdChanged;

    [[nodiscard]] int indexOfId(const QString& id) const {
      for (std::size_t i = 0; i < segments.size(); ++i) {
        if (segments[i].id == id) return static_cast<int>(i);
      }
      return -1;
    }

    void select(int idx, bool notify) {
      if (idx < 0 || idx >= static_cast<int>(segments.size())) return;
      const bool changed = (selected != idx);
      selected = idx;
      syncVisuals();
      if (notify && changed) {
        onIndexChanged(idx);
        onIdChanged(segments[static_cast<std::size_t>(idx)].id);
      }
    }

    void syncVisuals() const {
      const QColor activeBg = popover::activeSegmentBg();
      const qreal innerR = Tokens::Radius::concentric(Tokens::Radius::Md, inset);
      for (std::size_t i = 0; i < segItems.size(); ++i) {
        const bool active = static_cast<int>(i) == selected;
        if (FlexItem* seg = segItems[i].data()) {
          seg->setCustomBackground(active ? activeBg : QColor(Qt::transparent), innerR);
          seg->setHoverRole(active ? ColorRole::Transparent : ColorRole::HoverOverlay);
        }
        if (kit::Label* lbl = labels[i].data()) {
          lbl->setColorRole(active ? ColorRole::Text : ColorRole::TextMuted);
        }
      }
    }
  };

  void buildSegments() {
    m_ctrl->segItems.reserve(m_ctrl->segments.size());
    m_ctrl->labels.reserve(m_ctrl->segments.size());

    for (std::size_t i = 0; i < m_ctrl->segments.size(); ++i) {
      const int idx = static_cast<int>(i);
      auto* seg = new FlexItem(FlexDirection::Row);
      seg->setAlign(FlexAlign::Center);
      seg->setJustify(FlexJustify::Center);
      seg->setFixedHeight(m_ctrl->segHeight);
      seg->setCursor(Qt::PointingHandCursor);

      auto* lbl = new kit::Label();
      lbl->setText(m_ctrl->segments[i].label);
      lbl->setFontSize(m_ctrl->fontSize);
      lbl->setFontWeight(QFont::Medium);
      lbl->setElide(TextElide::Right);
      lbl->setMaxLines(1);
      seg->addChild(lbl, 0.0);

      auto ctrl = m_ctrl;
      seg->setOnClick([ctrl, idx]() { ctrl->select(idx, true); });

      m_item->addChild(seg, 1.0);
      m_ctrl->segItems.emplace_back(seg);
      m_ctrl->labels.emplace_back(lbl);
    }
    m_ctrl->syncVisuals();
  }

  std::shared_ptr<Controller> m_ctrl;
};

} // namespace lerp::kit::ui
