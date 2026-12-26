#pragma once

#include "lerp/kit/Glass.hpp"
#include "lerp/kit/Glyphs.hpp"
#include "lerp/kit/Layout.hpp"
#include "lerp/kit/LerpKit.hpp"
#include "lerp/kit/Motion.hpp"
#include "lerp/kit/Reactive.hpp"
#include "lerp/kit/Safety.hpp"
#include "lerp/kit/ShellControls.hpp"

#include <QEasingCurve>
#include <QHashFunctions>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>
#include <concepts>
#include <deque>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lerp::kit::ui {

// Declarative animation specification for reactive property transitions.
struct Anim {
  int durationMs = 180;
  QEasingCurve::Type curve = QEasingCurve::OutCubic;

  [[nodiscard]] static constexpr Anim instant() noexcept {
    return Anim{0, QEasingCurve::Linear};
  }
  [[nodiscard]] static constexpr Anim easeOut(int ms = 180) noexcept {
    return Anim{ms, QEasingCurve::OutCubic};
  }
  [[nodiscard]] static constexpr Anim easeInOut(int ms = 200) noexcept {
    return Anim{ms, QEasingCurve::InOutCubic};
  }
  [[nodiscard]] static constexpr Anim spring(int ms = 240) noexcept {
    return Anim{ms, QEasingCurve::OutBack};
  }
  [[nodiscard]] static constexpr Anim linear(int ms = 140) noexcept {
    return Anim{ms, QEasingCurve::Linear};
  }
  [[nodiscard]] static constexpr Anim custom(int ms, QEasingCurve::Type easing) noexcept {
    return Anim{ms, easing};
  }
};

// Type-erased child descriptor carrying layout metadata (flexGrow, alignSelf, ZAlign, margin)
// straight into parent containers with zero heap allocations.
struct Child {
  QQuickItem* item = nullptr;
  qreal flexGrow = 0.0;
  std::optional<FlexAlign> flexAlign;
  ZAlign zAlign = ZAlign::Fill;
  qreal marginTop = 0.0;
  qreal marginRight = 0.0;
  qreal marginBottom = 0.0;
  qreal marginLeft = 0.0;

  Child() = default;
  Child(std::nullptr_t) noexcept {}
  Child(QQuickItem* raw, qreal grow = 0.0, ZAlign z = ZAlign::Fill) noexcept
      : item(raw), flexGrow(grow), zAlign(z) {}

  static Child none() noexcept { return Child{}; }
  [[nodiscard]] bool valid() const noexcept { return item != nullptr; }
  [[nodiscard]] bool hasMargin() const noexcept {
    return marginTop != 0.0 || marginRight != 0.0 || marginBottom != 0.0 || marginLeft != 0.0;
  }
};

namespace detail {

template <typename S>
using SignalValueT = std::remove_cvref_t<decltype(std::declval<const S&>().get())>;

template <typename S>
concept AnySignal = requires(const S& s) {
  s.get();
} && SignalOf<S, SignalValueT<S>>;

template <typename Key>
concept KeyHashable = std::equality_comparable<Key> &&
    (requires(const Key& k) {
      { std::hash<Key>{}(k) } -> std::convertible_to<std::size_t>;
    } || requires(const Key& k) {
      { qHash(k) } -> std::convertible_to<std::size_t>;
    });

template <typename Key>
struct KeyHash {
  std::size_t operator()(const Key& key) const {
    if constexpr (requires(const Key& k) {
      { std::hash<Key>{}(k) } -> std::convertible_to<std::size_t>;
    }) {
      return std::hash<Key>{}(key);
    } else {
      return static_cast<std::size_t>(qHash(key));
    }
  }
};

template <typename Fn>
auto wrapCallable(Fn&& fn) {
  using DecayFn = std::decay_t<Fn>;
  if constexpr (std::copy_constructible<DecayFn>) {
    return DecayFn(std::forward<Fn>(fn));
  } else {
    auto ptr = std::make_shared<DecayFn>(std::forward<Fn>(fn));
    return [ptr = std::move(ptr)]<typename... CallArgs>(CallArgs&&... args) -> decltype(auto) {
      return std::invoke(*ptr, std::forward<CallArgs>(args)...);
    };
  }
}

// Lightweight child QObject that owns reactive observers for an item so unmounting
// a Show/ForEach subtree can synchronously disconnect every reactive binding before
// Qt processes DeferredDelete.
class ReactiveScope final : public QObject {
public:
  using QObject::QObject;
};

inline QObject* reactiveScope(QObject* owner) {
  if (!owner) return nullptr;
  for (QObject* child : owner->children()) {
    if (auto* scope = dynamic_cast<ReactiveScope*>(child)) {
      return scope;
    }
  }
  return new ReactiveScope(owner);
}

inline void disposeSubtreeScopes(QObject* root) {
  if (!root) return;
  std::vector<QPointer<QObject>> objKids;
  objKids.reserve(static_cast<std::size_t>(root->children().size()));
  for (QObject* child : root->children()) {
    if (child) objKids.emplace_back(child);
  }
  for (const QPointer<QObject>& childRef : objKids) {
    QObject* child = childRef.data();
    if (!child) continue;
    if (auto* scope = dynamic_cast<ReactiveScope*>(child)) {
      delete scope;
    } else {
      disposeSubtreeScopes(child);
    }
  }
  if (auto* quickRoot = qobject_cast<QQuickItem*>(root)) {
    std::vector<QPointer<QQuickItem>> visualKids;
    const QList<QQuickItem*> rawVisualKids = quickRoot->childItems();
    visualKids.reserve(static_cast<std::size_t>(rawVisualKids.size()));
    for (QQuickItem* visualChild : rawVisualKids) {
      if (visualChild && visualChild->parent() != root) {
        visualKids.emplace_back(visualChild);
      }
    }
    for (const QPointer<QQuickItem>& visualRef : visualKids) {
      if (QQuickItem* visualChild = visualRef.data()) {
        disposeSubtreeScopes(visualChild);
      }
    }
  }
}

// Composable multi-listener callback slot used by two-way bindings and user handlers
// so .bind*().on*() and .on*().bind*() compose cleanly in any order.
template <typename... Args>
struct CallbackSlot {
  std::vector<std::function<void(Args...)>> callbacks;

  void add(std::function<void(Args...)> fn) {
    if (fn) callbacks.push_back(std::move(fn));
  }

  void operator()(Args... args) const {
    auto snapshot = callbacks;
    for (const auto& fn : snapshot) {
      if (fn) fn(args...);
    }
  }
};

template <typename ItemT, AnySignal Sig, typename Fn>
  requires std::derived_from<ItemT, QObject>
inline void bindSignal(ItemT* item, const Sig& sig, Fn&& setter) {
  if (!item) return;
  using ValueT = SignalValueT<Sig>;
  QPointer<ItemT> safe(item);
  auto fn = wrapCallable(std::forward<Fn>(setter));
  sig.observe(reactiveScope(item), [safe, fn = std::move(fn)](const ValueT& val) mutable {
    if (ItemT* raw = safe.data()) {
      std::invoke(fn, raw, val);
    }
  });
}

template <typename T, typename ItemT, SignalOf<T> Sig, typename Fn>
  requires std::derived_from<ItemT, QObject>
inline void bindSignal(ItemT* item, const Sig& sig, Fn&& setter) {
  bindSignal(item, sig, [fn = wrapCallable(std::forward<Fn>(setter))](ItemT* raw, const T& val) mutable {
    std::invoke(fn, raw, val);
  });
}

template <typename ItemT, typename Sig, typename InstallFn, typename ApplyFn,
          typename ExtractFn, typename... SlotArgs>
  requires std::derived_from<ItemT, QObject> &&
           AnySignal<Sig> &&
           lerp::kit::WritableSignalOf<Sig, SignalValueT<Sig>> &&
           std::invocable<ExtractFn&, SlotArgs...>
inline void bindTwoWay(ItemT* item,
                       const Sig& sig,
                       CallbackSlot<SlotArgs...>& slot,
                       InstallFn&& install,
                       ApplyFn&& apply,
                       ExtractFn&& extract) {
  if (!item) return;
  using ValueT = SignalValueT<Sig>;
  QPointer<ItemT> safe(item);
  auto syncing = std::make_shared<bool>(false);
  auto applyFn = wrapCallable(std::forward<ApplyFn>(apply));
  auto extractFn = wrapCallable(std::forward<ExtractFn>(extract));

  // Guard ONLY the signal->widget direction so programmatic updates do not echo back,
  // while leaving widget->signal unguarded so reactive validators/clamping can bounce
  // normalized values back to the widget cleanly.
  sig.observe(reactiveScope(item),
              [safe, syncing, applyFn = std::move(applyFn)](const ValueT& val) mutable {
                ReentrancyGuard guard(*syncing);
                if (!guard) return;
                if (ItemT* raw = safe.data()) {
                  std::invoke(applyFn, raw, val);
                }
              });

  slot.add([sig, syncing, extractFn = std::move(extractFn)](SlotArgs... args) mutable {
    if (*syncing) return;
    sig.set(static_cast<ValueT>(std::invoke(extractFn, args...)));
  });

  std::invoke(std::forward<InstallFn>(install), item, std::function<void(SlotArgs...)>(slot));
}

template <typename ItemT, typename Sig, typename SlotArg,
          typename InstallFn, typename ApplyFn>
  requires std::derived_from<ItemT, QObject> &&
           AnySignal<Sig> &&
           lerp::kit::WritableSignalOf<Sig, SignalValueT<Sig>> &&
           std::convertible_to<SlotArg, SignalValueT<Sig>>
inline void bindTwoWay(ItemT* item,
                       const Sig& sig,
                       CallbackSlot<SlotArg>& slot,
                       InstallFn&& install,
                       ApplyFn&& apply) {
  bindTwoWay(item, sig, slot,
             std::forward<InstallFn>(install),
             std::forward<ApplyFn>(apply),
             [](SlotArg val) -> SignalValueT<Sig> {
               return static_cast<SignalValueT<Sig>>(val);
             });
}

inline void notifyParentLayoutDirty(QQuickItem* item) {
  if (!item) return;
  QQuickItem* p = item->parentItem();
  if (!p) return;
  if (auto* f = qobject_cast<FlexItem*>(p)) f->markLayoutDirty();
  else if (auto* z = qobject_cast<ZStackItem*>(p)) z->markLayoutDirty();
  else if (auto* g = qobject_cast<GridItem*>(p)) g->markLayoutDirty();
}

inline void setItemVisible(QQuickItem* item, bool v) {
  if (!item) return;
  if (auto* f = qobject_cast<FlexItem*>(item)) {
    f->setVisibleInLayout(v);
  } else if (auto* l = qobject_cast<Label*>(item)) {
    l->setVisibleInLayout(v);
  } else if (auto* b = qobject_cast<Button*>(item)) {
    b->setVisibleInLayout(v);
  } else if (auto* ic = qobject_cast<Icon*>(item)) {
    ic->setVisibleInLayout(v);
  } else {
    item->setProperty(lerp::kit::detail::kExplicitVisibleProp, v);
    item->setVisible(v);
  }
  notifyParentLayoutDirty(item);
}

inline void attachToParent(QQuickItem* child, QQuickItem* parent) {
  if (!child || !parent) return;
  child->setParent(parent);
  child->setParentItem(parent);
}

inline QQuickItem* resolveChildItem(QQuickItem* parent, const Child& c) {
  if (!c.item || !c.hasMargin()) return c.item;
  auto* box = new FlexItem(FlexDirection::Column, parent);
  box->setPadding(c.marginTop, c.marginRight, c.marginBottom, c.marginLeft);
  box->setAlign(FlexAlign::Stretch);
  box->addChild(c.item, c.flexGrow > 0.0 ? 1.0 : 0.0);
  const auto syncVis = [safeBox = QPointer<FlexItem>(box), safeInner = QPointer<QQuickItem>(c.item)]() {
    auto* b = safeBox.data();
    auto* inner = safeInner.data();
    if (!b || !inner) return;
    const QVariant explicitVis = inner->property(lerp::kit::detail::kExplicitVisibleProp);
    const bool vis = explicitVis.isValid() ? explicitVis.toBool() : inner->isVisible();
    setItemVisible(b, vis);
  };
  syncVis();
  QObject::connect(c.item, &QQuickItem::visibleChanged, box, syncVis);
  return box;
}

inline void addChildToFlex(FlexItem* flex, const Child& c) {
  if (!flex || !c.item) return;
  QQuickItem* item = resolveChildItem(flex, c);
  if (c.flexAlign.has_value()) {
    flex->addChild(item, c.flexGrow, *c.flexAlign);
  } else {
    flex->addChild(item, c.flexGrow);
  }
}

inline void addChildToZStack(ZStackItem* stack, const Child& c) {
  if (!stack || !c.item) return;
  stack->addChild(resolveChildItem(stack, c), c.zAlign);
}

inline void addChildToGrid(GridItem* grid, const Child& c) {
  if (!grid || !c.item) return;
  grid->addChild(resolveChildItem(grid, c));
}

inline void disposeItem(QQuickItem* item, QObject* fallbackOwner = nullptr) {
  if (!item) return;
  QPointer<QQuickItem> safeItem(item);
  QPointer<QObject> safeFallback(fallbackOwner);
  disposeSubtreeScopes(item);
  QQuickItem* live = safeItem.data();
  if (!live) return;
  live->setVisible(false);
  live->setEnabled(false);
  live->setParentItem(nullptr);
  if (QObject* owner = safeFallback.data(); owner && live != owner) {
    live->setParent(owner);
  }
  live->deleteLater();
}

inline void removeAndDisposeFromFlex(FlexItem* host, QQuickItem* item) {
  if (!item) return;
  if (host) host->removeChild(item);
  disposeItem(item, host);
}

template <typename ItemT, AnySignal S, typename Getter, typename Setter, typename NormalizeFn>
  requires std::derived_from<ItemT, QQuickItem>
inline void bindAnimatedScalar(ItemT* item,
                               const char* tag,
                               const S& sig,
                               Anim anim,
                               Getter&& getCur,
                               Setter&& setVal,
                               NormalizeFn&& normalize) {
  if (!item) return;
  using ValueT = SignalValueT<S>;
  struct AnimState {
    bool initialized = false;
    std::decay_t<Getter> getter;
    std::decay_t<Setter> setter;
    std::decay_t<NormalizeFn> normalize;
  };
  auto st = std::make_shared<AnimState>(
      AnimState{false,
                std::forward<Getter>(getCur),
                std::forward<Setter>(setVal),
                std::forward<NormalizeFn>(normalize)});
  QPointer<ItemT> safeItem(item);
  QObject* scope = reactiveScope(item);
  QPointer<QObject> safeScope(scope);

  sig.observe(scope, [safeItem, safeScope, tag, anim, st](const ValueT& rawNext) {
    ItemT* target = safeItem.data();
    if (!target || !safeScope) return;
    const qreal nextVal = static_cast<qreal>(std::invoke(st->normalize, static_cast<qreal>(rawNext)));
    if (!st->initialized) {
      st->initialized = true;
      std::invoke(st->setter, target, nextVal);
      return;
    }
    if (anim.durationMs <= 0 || Theme::instance().reduceMotion()
        || !target->isVisible() || !target->window() || !target->window()->isVisible()) {
      Motion::stop(target, tag);
      std::invoke(st->setter, target, nextVal);
      return;
    }
    const qreal curVal = static_cast<qreal>(std::invoke(st->getter, target));
    Motion::animateScalar(
        target, tag, curVal, nextVal, anim.durationMs, anim.curve,
        [safeItem, safeScope, st](qreal stepVal) {
          if (!safeScope) return;
          if (ItemT* live = safeItem.data()) {
            std::invoke(st->setter, live, stepVal);
          }
        });
  });
}

template <typename ItemT, AnySignal S, typename Getter, typename Setter>
  requires std::derived_from<ItemT, QQuickItem>
inline void bindAnimatedScalar(ItemT* item,
                               const char* tag,
                               const S& sig,
                               Anim anim,
                               Getter&& getCur,
                               Setter&& setVal) {
  bindAnimatedScalar(item, tag, sig, anim,
                     std::forward<Getter>(getCur),
                     std::forward<Setter>(setVal),
                     [](qreal v) noexcept { return v; });
}

} // namespace detail

// Common fluent builder base for every LerpKit item.
// Every modifier compiles directly to calls on the underlying QQuickItem.
template <typename Derived, typename ItemT>
class NodeBuilder {
public:
  explicit NodeBuilder(ItemT* item) noexcept : m_item(item) {}

  [[nodiscard]] ItemT* get() const noexcept { return m_item; }
  operator ItemT*() const noexcept { return m_item; }

  operator Child() const noexcept {
    Child c;
    c.item = m_item;
    c.flexGrow = m_grow;
    c.flexAlign = m_alignSelf;
    c.zAlign = m_zAlign;
    c.marginTop = m_marginTop;
    c.marginRight = m_marginRight;
    c.marginBottom = m_marginBottom;
    c.marginLeft = m_marginLeft;
    return c;
  }

  ItemT* mount(QQuickItem* parent) && {
    detail::attachToParent(m_item, parent);
    return m_item;
  }

  ItemT* mount(QQuickItem* parent) const& {
    detail::attachToParent(m_item, parent);
    return m_item;
  }

  Derived& ref(ItemT*& out) noexcept {
    out = m_item;
    return self();
  }

  Derived& ref(QPointer<ItemT>& out) noexcept {
    out = m_item;
    return self();
  }

  Derived& pos(qreal px, qreal py) {
    m_item->setPosition(QPointF(px, py));
    return self();
  }

  Derived& x(qreal px) {
    m_item->setX(px);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& x(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal px) { raw->setX(px); });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& x(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_x", sig, anim,
        [](ItemT* raw) { return raw->x(); },
        [](ItemT* raw, qreal px) { raw->setX(px); });
    return self();
  }

  Derived& y(qreal py) {
    m_item->setY(py);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& y(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal py) { raw->setY(py); });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& y(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_y", sig, anim,
        [](ItemT* raw) { return raw->y(); },
        [](ItemT* raw, qreal py) { raw->setY(py); });
    return self();
  }

  Derived& rotation(qreal deg) {
    m_item->setRotation(deg);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& rotation(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal deg) { raw->setRotation(deg); });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& rotation(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_rotation", sig, anim,
        [](ItemT* raw) { return raw->rotation(); },
        [](ItemT* raw, qreal deg) { raw->setRotation(deg); });
    return self();
  }

  Derived& size(qreal w, qreal h) {
    m_item->setImplicitWidth(w);
    m_item->setImplicitHeight(h);
    m_item->QQuickItem::setSize(QSizeF(w, h));
    return self();
  }

  Derived& width(qreal w) {
    m_item->setImplicitWidth(w);
    m_item->setWidth(w);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& width(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal w) {
      raw->setImplicitWidth(w);
      raw->setWidth(w);
      detail::notifyParentLayoutDirty(raw);
    });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& width(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_width", sig, anim,
        [](ItemT* raw) { return raw->width(); },
        [](ItemT* raw, qreal w) {
          raw->setImplicitWidth(w);
          raw->setWidth(w);
          detail::notifyParentLayoutDirty(raw);
        });
    return self();
  }

  Derived& height(qreal h) {
    m_item->setImplicitHeight(h);
    m_item->setHeight(h);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& height(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal h) {
      raw->setImplicitHeight(h);
      raw->setHeight(h);
      detail::notifyParentLayoutDirty(raw);
    });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& height(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_height", sig, anim,
        [](ItemT* raw) { return raw->height(); },
        [](ItemT* raw, qreal h) {
          raw->setImplicitHeight(h);
          raw->setHeight(h);
          detail::notifyParentLayoutDirty(raw);
        });
    return self();
  }

  Derived& rect(qreal px, qreal py, qreal w, qreal h) {
    m_item->setPosition(QPointF(px, py));
    return size(w, h);
  }

  Derived& z(qreal zVal) {
    m_item->setZ(zVal);
    return self();
  }

  Derived& opacity(qreal a) {
    m_item->setOpacity(a);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& opacity(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal a) { raw->setOpacity(a); });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& opacity(const S& sig, Anim anim) {
    detail::bindAnimatedScalar(
        m_item, "ui_anim_opacity", sig, anim,
        [](ItemT* raw) { return raw->opacity(); },
        [](ItemT* raw, qreal a) { raw->setOpacity(a); });
    return self();
  }

  Derived& scale(qreal s, QQuickItem::TransformOrigin origin = QQuickItem::Center) {
    m_item->setTransformOrigin(origin);
    m_item->setScale(s);
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& scale(const S& sig, QQuickItem::TransformOrigin origin = QQuickItem::Center) {
    m_item->setTransformOrigin(origin);
    detail::bindSignal(m_item, sig, [](ItemT* raw, qreal s) { raw->setScale(s); });
    return self();
  }

  template <SignalOf<qreal> S>
  Derived& scale(const S& sig, Anim anim, QQuickItem::TransformOrigin origin = QQuickItem::Center) {
    m_item->setTransformOrigin(origin);
    detail::bindAnimatedScalar(
        m_item, "ui_anim_scale", sig, anim,
        [](ItemT* raw) { return raw->scale(); },
        [](ItemT* raw, qreal s) { raw->setScale(s); });
    return self();
  }

  Derived& clip(bool enabled = true) {
    m_item->setClip(enabled);
    return self();
  }

  Derived& visible(bool v) {
    detail::setItemVisible(m_item, v);
    return self();
  }

  template <SignalOf<bool> S>
  Derived& visible(const S& sig) {
    detail::bindSignal(m_item, sig, [](ItemT* raw, bool v) { detail::setItemVisible(raw, v); });
    return self();
  }

  Derived& cursor(Qt::CursorShape shape) {
    m_item->setCursor(QCursor(shape));
    return self();
  }

  // Layout hints consumed by parent FlexItem / ZStackItem.
  Derived& grow(qreal g = 1.0) noexcept {
    m_grow = g;
    return self();
  }

  Derived& alignSelf(FlexAlign a) noexcept {
    m_alignSelf = a;
    return self();
  }

  Derived& zAlign(ZAlign a) noexcept {
    m_zAlign = a;
    return self();
  }

  Derived& centerInParent() noexcept {
    m_alignSelf = FlexAlign::Center;
    m_zAlign = ZAlign::Center;
    return self();
  }

  Derived& margin(qreal all) noexcept { return margin(all, all, all, all); }
  Derived& margin(qreal vertical, qreal horizontal) noexcept {
    return margin(vertical, horizontal, vertical, horizontal);
  }
  Derived& margin(qreal top, qreal right, qreal bottom, qreal left) noexcept {
    m_marginTop = top;
    m_marginRight = right;
    m_marginBottom = bottom;
    m_marginLeft = left;
    return self();
  }

  // Reactive inline binding scoped to the item's lifetime.
  template <detail::AnySignal S, typename Fn>
  Derived& bind(const S& sig, Fn&& fn) {
    detail::bindSignal(m_item, sig, std::forward<Fn>(fn));
    return self();
  }

  // Theme reaction scoped to the item's lifetime (fires immediately + on Theme::changed).
  template <typename Fn>
  Derived& onTheme(Fn&& fn) {
    QPointer<ItemT> safe(m_item);
    auto cb = detail::wrapCallable(std::forward<Fn>(fn));
    lerp::kit::onTheme(detail::reactiveScope(m_item), [safe, cb = std::move(cb)](const Palette& pal) mutable {
      ItemT* raw = safe.data();
      if (!raw) return;
      if constexpr (std::invocable<decltype(cb)&, ItemT*, const Palette&>) {
        std::invoke(cb, raw, pal);
      } else {
        std::invoke(cb, raw);
      }
    });
    return self();
  }

  // Escape hatch for imperative tweaks without breaking fluent chaining.
  template <typename Fn>
  Derived& also(Fn&& fn) {
    std::forward<Fn>(fn)(m_item);
    return self();
  }

protected:
  Derived& self() noexcept { return static_cast<Derived&>(*this); }

  ItemT* m_item = nullptr;
  qreal m_grow = 0.0;
  std::optional<FlexAlign> m_alignSelf;
  ZAlign m_zAlign = ZAlign::Fill;
  qreal m_marginTop = 0.0;
  qreal m_marginRight = 0.0;
  qreal m_marginBottom = 0.0;
  qreal m_marginLeft = 0.0;
};

} // namespace lerp::kit::ui
