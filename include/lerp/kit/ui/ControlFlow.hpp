#pragma once

#include "lerp/kit/ui/Containers.hpp"
#include "lerp/kit/ui/Core.hpp"

#include <QDebug>

#include <vector>

namespace lerp::kit::ui {

// Declarative structural control flow (When, Show, ForEach)

template <typename Fn>
  requires std::invocable<Fn>
[[nodiscard]] inline Child When(bool cond, Fn&& fn) {
  return cond ? Child(std::invoke(std::forward<Fn>(fn))) : Child::none();
}

class ShowBox final : public NodeBuilder<ShowBox, FlexItem> {
public:
  template <SignalOf<bool> S, typename ThenFn, typename ElseFn>
    requires std::invocable<ThenFn> && std::invocable<ElseFn>
  ShowBox(const S& condSignal, ThenFn&& thenFn, ElseFn&& elseFn, QQuickItem* parent = nullptr)
      : NodeBuilder<ShowBox, FlexItem>(new FlexItem(FlexDirection::Column, parent)) {
    struct ShowState {
      std::optional<bool> activeBranch;
      QPointer<QQuickItem> currentChild;
      std::vector<QPointer<QQuickItem>> pendingDisposed;
      bool updating = false;
      std::optional<bool> pendingCond;
    };

    auto state = std::make_shared<ShowState>();
    auto thenCb = detail::wrapCallable(std::forward<ThenFn>(thenFn));
    auto elseCb = detail::wrapCallable(std::forward<ElseFn>(elseFn));
    QPointer<FlexItem> safeHost(m_item);
    QObject* scope = detail::reactiveScope(m_item);
    QPointer<QObject> safeScope(scope);

    condSignal.observe(scope, [state, thenCb = std::move(thenCb), elseCb = std::move(elseCb),
                               safeHost, safeScope](bool cond) mutable {
      if (!safeScope) return;
      if (state->updating) {
        state->pendingCond = cond;
        return;
      }
      state->updating = true;
      auto resetGuard = onScopeExit([state]() { state->updating = false; });

      constexpr int kMaxPasses = 64;
      bool current = cond;
      for (int pass = 0; pass < kMaxPasses; ++pass) {
        FlexItem* host = safeHost.data();
        if (!host || !safeScope) return;

        if (!state->activeBranch.has_value() || *state->activeBranch != current) {
          state->activeBranch = current;
          if (QQuickItem* prev = state->currentChild.data()) {
            state->pendingDisposed.emplace_back(prev);
            detail::removeAndDisposeFromFlex(host, prev);
          }
          state->currentChild = nullptr;

          std::erase_if(state->pendingDisposed, [](const QPointer<QQuickItem>& p) { return p.isNull(); });

          host = safeHost.data();
          if (!host || !safeScope) return;

          Child next = current ? Child(std::invoke(thenCb)) : Child(std::invoke(elseCb));

          host = safeHost.data();
          if (!host || !safeScope) {
            if (next.valid()) detail::disposeItem(next.item, host);
            return;
          }

          if (next.valid()) {
            const bool isPendingDelete = std::any_of(
                state->pendingDisposed.cbegin(), state->pendingDisposed.cend(),
                [raw = next.item](const QPointer<QQuickItem>& p) { return p.data() == raw; });
            if (isPendingDelete) {
              qCritical() << "[lerpkit] ui::Show factory returned an item queued for disposal;"
                             " construct a fresh item inside the lambda or use ui::KeepAlive() instead.";
              host->setVisibleInLayout(false);
            } else {
              detail::addChildToFlex(host, next);
              state->currentChild = next.item;
              host->setVisibleInLayout(true);
            }
          } else {
            host->setVisibleInLayout(false);
          }
        }

        if (!state->pendingCond.has_value()) break;
        current = *state->pendingCond;
        state->pendingCond.reset();
      }
      state->pendingCond.reset();
    });
  }
};

// Reactive show/hide wrapper that keeps stateful children (e.g. custom QQuickPaintedItem charts
// or maps) alive across visibility toggles without destroying or recreating them.
template <SignalOf<bool> S>
[[nodiscard]] inline VStack KeepAlive(const S& condSignal, Child child) {
  return VStack()
      .spacing(0.0)
      .visible(condSignal)
      .children(std::move(child));
}

template <SignalOf<bool> S, typename ThenFn>
  requires std::invocable<ThenFn>
[[nodiscard]] inline ShowBox Show(const S& condSignal, ThenFn&& thenFn) {
  return ShowBox(condSignal, std::forward<ThenFn>(thenFn), []() { return Child::none(); });
}

template <SignalOf<bool> S, typename ThenFn, typename ElseFn>
  requires std::invocable<ThenFn> && std::invocable<ElseFn>
[[nodiscard]] inline ShowBox Show(const S& condSignal, ThenFn&& thenFn, ElseFn&& elseFn) {
  return ShowBox(condSignal, std::forward<ThenFn>(thenFn), std::forward<ElseFn>(elseFn));
}

namespace detail {

struct ForEachController {
  QPointer<FlexItem> host;
  std::function<Child()> emptyFn;
  QPointer<QQuickItem> emptyItem;
  // Hook holds only weak_ptr back to this controller to prevent reference cycles.
  std::function<void()> syncEmptyView;
};

} // namespace detail

class ForEachBox final : public FlexBuilderBase<ForEachBox> {
public:
  ForEachBox(FlexItem* initialHost, std::shared_ptr<detail::ForEachController> ctrl) noexcept
      : FlexBuilderBase<ForEachBox>(initialHost)
      , m_ctrl(std::move(ctrl)) {}

  ForEachBox& horizontal() {
    this->m_item->setDirection(FlexDirection::Row);
    return *this;
  }

  template <typename Fn>
    requires std::invocable<Fn>
  ForEachBox& empty(Fn&& fn) {
    if (m_ctrl) {
      auto cb = detail::wrapCallable(std::forward<Fn>(fn));
      m_ctrl->emptyFn = [cb = std::move(cb)]() mutable { return Child(std::invoke(cb)); };
      if (m_ctrl->syncEmptyView) m_ctrl->syncEmptyView();
    }
    return *this;
  }

private:
  std::shared_ptr<detail::ForEachController> m_ctrl;
};

template <typename S, typename KeyFn, typename BuildFn>
  requires detail::AnySignal<S> &&
           std::ranges::forward_range<detail::SignalValueT<S>>
[[nodiscard]] inline ForEachBox ForEach(const S& itemsSignal, KeyFn&& keyFn, BuildFn&& buildFn) {
  using ContainerT = detail::SignalValueT<S>;
  using Item = std::ranges::range_value_t<ContainerT>;
  using KeyFnT = std::decay_t<KeyFn>;
  using BuildFnT = std::decay_t<BuildFn>;
  using Key = std::decay_t<std::invoke_result_t<KeyFnT&, const Item&>>;

  static_assert(detail::KeyHashable<Key>,
                "ForEach key type must satisfy std::equality_comparable and be hashable via std::hash or qHash");

  // Check plain Item signatures first because State<Item> converts implicitly to const Item&.
  constexpr bool kPlain2 = std::invocable<BuildFnT&, const Item&, int>;
  constexpr bool kPlain1 = !kPlain2 && std::invocable<BuildFnT&, const Item&>;
  constexpr bool kReactive2 = !kPlain2 && !kPlain1
      && std::invocable<BuildFnT&, const State<Item>&, const State<int>&>;
  constexpr bool kReactive1 = !kPlain2 && !kPlain1 && !kReactive2
      && std::invocable<BuildFnT&, const State<Item>&>;
  static_assert(kPlain2 || kPlain1 || kReactive2 || kReactive1,
                "ForEach buildFn must accept (const State<Item>&, const State<int>&), "
                "(const State<Item>&), (const Item&, int), or (const Item&)");

  constexpr bool kIsReactive = kReactive2 || kReactive1;

  struct ReactiveEntry {
    Key key;
    State<Item> itemState;
    State<int> indexState;
    QPointer<QQuickItem> item;
    qreal flexGrow = 0.0;
    std::optional<FlexAlign> flexAlign;
  };

  struct PlainEntry {
    Key key;
    Item lastItem;
    int lastIndex = -1;
    QPointer<QQuickItem> item;
    qreal flexGrow = 0.0;
    std::optional<FlexAlign> flexAlign;
  };

  using Entry = std::conditional_t<kIsReactive, ReactiveEntry, PlainEntry>;

  struct ListState {
    std::vector<Entry> entries;
    bool updating = false;
    std::optional<ContainerT> pending;
  };

  auto* initialHost = new FlexItem(FlexDirection::Column);
  auto ctrl = std::make_shared<detail::ForEachController>();
  ctrl->host = initialHost;

  QObject* scope = detail::reactiveScope(initialHost);
  QPointer<QObject> safeScope(scope);

  auto listState = std::make_shared<ListState>();
  auto keyCb = std::make_shared<KeyFnT>(std::forward<KeyFn>(keyFn));
  auto buildCb = std::make_shared<BuildFnT>(std::forward<BuildFn>(buildFn));

  auto clearEmpty = [](FlexItem* host, detail::ForEachController& c) {
    if (QQuickItem* emptyRaw = c.emptyItem.data()) {
      detail::removeAndDisposeFromFlex(host, emptyRaw);
    }
    c.emptyItem = nullptr;
  };

  auto mountEmpty = [](detail::ForEachController& c, const QPointer<QObject>& scopeGuard) {
    FlexItem* host = c.host.data();
    if (!host || !scopeGuard) return;
    if (!c.emptyFn || c.emptyItem) {
      host->setVisibleInLayout(c.emptyItem != nullptr);
      return;
    }
    Child ec = c.emptyFn();
    host = c.host.data();
    if (!host || !scopeGuard) {
      if (ec.valid()) detail::disposeItem(ec.item, host);
      return;
    }
    if (ec.valid()) {
      detail::addChildToFlex(host, ec);
      c.emptyItem = ec.item;
      host->setVisibleInLayout(true);
    } else {
      host->setVisibleInLayout(false);
    }
  };

  auto runReconcile = [weakCtrl = std::weak_ptr<detail::ForEachController>(ctrl),
                       weakList = std::weak_ptr<ListState>(listState),
                       safeScope, keyCb, buildCb, clearEmpty, mountEmpty](const ContainerT& items) {
    auto c = weakCtrl.lock();
    auto ls = weakList.lock();
    if (!c || !ls || !safeScope) return;

    if (ls->updating) {
      ls->pending = items;
      return;
    }
    ls->updating = true;
    auto resetGuard = onScopeExit([ls]() { ls->updating = false; });

    const ContainerT* activePtr = &items;
    std::optional<ContainerT> queuedStorage;

    constexpr int kMaxPasses = 64;
    for (int pass = 0; pass < kMaxPasses; ++pass) {
      FlexItem* host = c->host.data();
      if (!host || !safeScope) return;

      const ContainerT& curItems = *activePtr;
      if (std::ranges::empty(curItems)) {
        for (auto& e : ls->entries) {
          if (QQuickItem* raw = e.item.data()) {
            detail::removeAndDisposeFromFlex(host, raw);
          }
          host = c->host.data();
          if (!host || !safeScope) {
            ls->entries.clear();
            return;
          }
        }
        ls->entries.clear();
        mountEmpty(*c, safeScope);
        host = c->host.data();
        if (!host || !safeScope) return;
        host->markLayoutDirty();
      } else {
        clearEmpty(host, *c);
        host = c->host.data();
        if (!host || !safeScope) return;
        host->setVisibleInLayout(true);

        const std::size_t count = [&]() -> std::size_t {
          if constexpr (std::ranges::sized_range<ContainerT>) {
            return static_cast<std::size_t>(std::ranges::size(curItems));
          } else {
            return static_cast<std::size_t>(std::ranges::distance(curItems));
          }
        }();
        std::vector<Key> newKeys;
        newKeys.reserve(count);
        for (const auto& item : curItems) {
          newKeys.push_back(std::invoke(*keyCb, item));
        }

        host = c->host.data();
        if (!host || !safeScope) return;

        bool sameKeys = (newKeys.size() == ls->entries.size());
        if (sameKeys) {
          for (std::size_t i = 0; i < count; ++i) {
            if (!(ls->entries[i].key == newKeys[i])) {
              sameKeys = false;
              break;
            }
          }
        }

        bool handledFastPath = false;
        if (sameKeys) {
          if constexpr (kIsReactive) {
            {
              BatchScope batch;
              std::size_t idx = 0;
              for (const auto& item : curItems) {
                Entry& e = ls->entries[idx];
                e.itemState.set(item);
                e.indexState.set(static_cast<int>(idx));
                ++idx;
              }
            }
            host = c->host.data();
            if (!host || !safeScope) return;
            handledFastPath = true;
          } else {
            bool allReusable = true;
            std::size_t idx = 0;
            for (const auto& item : curItems) {
              const Entry& e = ls->entries[idx];
              if (!e.item || !lerp::kit::detail::equalsValue(e.lastItem, item)) {
                allReusable = false;
                break;
              }
              if constexpr (kPlain2) {
                if (e.lastIndex != static_cast<int>(idx)) {
                  allReusable = false;
                  break;
                }
              }
              ++idx;
            }
            handledFastPath = allReusable;
          }
        }

        if (!handledFastPath) {
          std::unordered_map<Key, std::deque<Entry>, detail::KeyHash<Key>> existing;
          existing.reserve(ls->entries.size());
          for (auto& e : ls->entries) {
            Key mapKey = e.key;
            existing[std::move(mapKey)].push_back(std::move(e));
          }
          ls->entries.clear();

          std::vector<Entry> nextEntries;
          nextEntries.reserve(count);
          bool needsReorder = !sameKeys;

          auto abortAndDispose = [&c, &ls](
                                     std::vector<Entry>& builtEntries,
                                     std::unordered_map<Key, std::deque<Entry>, detail::KeyHash<Key>>& remaining,
                                     QQuickItem* extraItem) {
            FlexItem* liveHost = c->host.data();
            if (extraItem) detail::disposeItem(extraItem, liveHost);
            for (auto& ne : builtEntries) {
              if (QQuickItem* raw = ne.item.data()) {
                detail::removeAndDisposeFromFlex(liveHost, raw);
              }
            }
            for (auto& kv : remaining) {
              for (auto& staleEntry : kv.second) {
                if (QQuickItem* raw = staleEntry.item.data()) {
                  detail::removeAndDisposeFromFlex(liveHost, raw);
                }
              }
            }
            ls->entries.clear();
          };

          bool aborted = false;
          {
            BatchScope batch;
            std::size_t idx = 0;
            for (const auto& item : curItems) {
              Key k = std::move(newKeys[idx]);
              auto it = existing.find(k);
              if (it != existing.end() && !it->second.empty()) {
                Entry survived = std::move(it->second.front());
                it->second.pop_front();
                if (it->second.empty()) existing.erase(it);

                if constexpr (kIsReactive) {
                  survived.itemState.set(item);
                  survived.indexState.set(static_cast<int>(idx));
                  nextEntries.push_back(std::move(survived));
                } else {
                  const bool itemSame = lerp::kit::detail::equalsValue(survived.lastItem, item);
                  const bool idxSame = kPlain1 || (survived.lastIndex == static_cast<int>(idx));
                  if (itemSame && idxSame && survived.item) {
                    nextEntries.push_back(std::move(survived));
                  } else {
                    if (QQuickItem* oldRaw = survived.item.data()) {
                      detail::removeAndDisposeFromFlex(host, oldRaw);
                    }
                    host = c->host.data();
                    if (!host || !safeScope) {
                      abortAndDispose(nextEntries, existing, nullptr);
                      aborted = true;
                      break;
                    }
                    Child built = [&]() -> Child {
                      if constexpr (kPlain2) {
                        return Child(std::invoke(*buildCb, item, static_cast<int>(idx)));
                      } else {
                        return Child(std::invoke(*buildCb, item));
                      }
                    }();
                    host = c->host.data();
                    if (!host || !safeScope) {
                      abortAndDispose(nextEntries, existing, built.item);
                      aborted = true;
                      break;
                    }
                    nextEntries.push_back(PlainEntry{
                        std::move(k), item, static_cast<int>(idx),
                        built.item, built.flexGrow, built.flexAlign});
                    needsReorder = true;
                  }
                }
              } else {
                if constexpr (kIsReactive) {
                  State<Item> itemState(item);
                  State<int> indexState(static_cast<int>(idx));
                  Child built = [&]() -> Child {
                    if constexpr (kReactive2) {
                      return Child(std::invoke(*buildCb, itemState, indexState));
                    } else {
                      return Child(std::invoke(*buildCb, itemState));
                    }
                  }();
                  host = c->host.data();
                  if (!host || !safeScope) {
                    abortAndDispose(nextEntries, existing, built.item);
                    aborted = true;
                    break;
                  }
                  nextEntries.push_back(ReactiveEntry{
                      std::move(k), std::move(itemState), std::move(indexState),
                      built.item, built.flexGrow, built.flexAlign});
                } else {
                  Child built = [&]() -> Child {
                    if constexpr (kPlain2) {
                      return Child(std::invoke(*buildCb, item, static_cast<int>(idx)));
                    } else {
                      return Child(std::invoke(*buildCb, item));
                    }
                  }();
                  host = c->host.data();
                  if (!host || !safeScope) {
                    abortAndDispose(nextEntries, existing, built.item);
                    aborted = true;
                    break;
                  }
                  nextEntries.push_back(PlainEntry{
                      std::move(k), item, static_cast<int>(idx),
                      built.item, built.flexGrow, built.flexAlign});
                }
                needsReorder = true;
              }
              ++idx;
            }
          }

          if (aborted) return;

          host = c->host.data();
          if (!host || !safeScope) {
            abortAndDispose(nextEntries, existing, nullptr);
            return;
          }

          for (auto& kv : existing) {
            for (auto& staleEntry : kv.second) {
              if (QQuickItem* stale = staleEntry.item.data()) {
                detail::removeAndDisposeFromFlex(host, stale);
              }
            }
          }
          existing.clear();

          host = c->host.data();
          if (!host || !safeScope) {
            abortAndDispose(nextEntries, existing, nullptr);
            return;
          }

          if (needsReorder) {
            for (auto& e : nextEntries) {
              if (QQuickItem* raw = e.item.data()) {
                if (raw->parentItem() == host) host->removeChild(raw);
              }
            }
            for (auto& e : nextEntries) {
              if (QQuickItem* raw = e.item.data()) {
                Child meta(raw, e.flexGrow);
                meta.flexAlign = e.flexAlign;
                detail::addChildToFlex(host, meta);
              }
            }
          }

          ls->entries = std::move(nextEntries);
          host->markLayoutDirty();
        }
      }

      if (!ls->pending.has_value()) break;
      queuedStorage = std::move(*ls->pending);
      ls->pending.reset();
      activePtr = &(*queuedStorage);
    }
    ls->pending.reset();
  };

  std::weak_ptr<detail::ForEachController> weakCtrl(ctrl);
  std::weak_ptr<ListState> weakList(listState);

  ctrl->syncEmptyView = [weakCtrl, weakList, safeScope, clearEmpty, mountEmpty]() {
    auto c = weakCtrl.lock();
    auto ls = weakList.lock();
    if (!c || !ls || !safeScope) return;
    FlexItem* host = c->host.data();
    if (!host || !ls->entries.empty()) return;
    clearEmpty(host, *c);
    host = c->host.data();
    if (!host || !safeScope) return;
    mountEmpty(*c, safeScope);
    host = c->host.data();
    if (host) host->markLayoutDirty();
  };

  itemsSignal.observe(scope, [ctrl, listState, runReconcile](const ContainerT& next) {
    runReconcile(next);
  });
  return ForEachBox(initialHost, std::move(ctrl));
}

// 2-arg self-keyed reactive ForEach for equality-comparable & hashable item types.
template <typename S, typename BuildFn>
  requires detail::AnySignal<S> &&
           std::ranges::forward_range<detail::SignalValueT<S>> &&
           detail::KeyHashable<std::ranges::range_value_t<detail::SignalValueT<S>>>
[[nodiscard]] inline ForEachBox ForEach(const S& itemsSignal, BuildFn&& buildFn) {
  using Item = std::ranges::range_value_t<detail::SignalValueT<S>>;
  return ForEach(itemsSignal,
                 [](const Item& item) -> Item { return item; },
                 std::forward<BuildFn>(buildFn));
}

// Static non-signal ForEach over any input range.
template <typename Range, typename BuildFn>
  requires (!detail::AnySignal<std::remove_cvref_t<Range>>) &&
           std::ranges::input_range<Range>
[[nodiscard]] inline ForEachBox ForEach(Range&& items, BuildFn&& buildFn) {
  using Item = std::ranges::range_value_t<Range>;
  using BuildFnT = std::decay_t<BuildFn>;
  constexpr bool kWithIndex = std::invocable<BuildFnT&, const Item&, int>;
  constexpr bool kItemOnly = !kWithIndex && std::invocable<BuildFnT&, const Item&>;
  static_assert(kWithIndex || kItemOnly,
                "Static ForEach buildFn must accept (const Item&, int) or (const Item&)");

  auto* host = new FlexItem(FlexDirection::Column);
  auto ctrl = std::make_shared<detail::ForEachController>();
  ctrl->host = host;

  bool hasChildren = false;
  int idx = 0;
  for (const auto& item : items) {
    Child built = [&]() -> Child {
      if constexpr (kWithIndex) {
        return Child(std::invoke(buildFn, item, idx));
      } else {
        return Child(std::invoke(buildFn, item));
      }
    }();
    if (built.valid()) {
      detail::addChildToFlex(host, built);
      hasChildren = true;
    }
    ++idx;
  }

  host->setVisibleInLayout(hasChildren);
  if (!hasChildren) {
    std::weak_ptr<detail::ForEachController> weakCtrl(ctrl);
    QPointer<QObject> safeScope(detail::reactiveScope(host));
    ctrl->syncEmptyView = [weakCtrl, safeScope]() {
      auto c = weakCtrl.lock();
      if (!c || !safeScope) return;
      FlexItem* h = c->host.data();
      if (!h) return;
      if (QQuickItem* prev = c->emptyItem.data()) {
        detail::removeAndDisposeFromFlex(h, prev);
      }
      c->emptyItem = nullptr;
      h = c->host.data();
      if (!h || !safeScope) return;
      if (!c->emptyFn) {
        h->setVisibleInLayout(false);
        return;
      }
      Child ec = c->emptyFn();
      h = c->host.data();
      if (!h || !safeScope) {
        if (ec.valid()) detail::disposeItem(ec.item, h);
        return;
      }
      if (ec.valid()) {
        detail::addChildToFlex(h, ec);
        c->emptyItem = ec.item;
        h->setVisibleInLayout(true);
      } else {
        h->setVisibleInLayout(false);
      }
      h->markLayoutDirty();
    };
  }

  return ForEachBox(host, std::move(ctrl));
}

// Declarative list reconcilers

// Reconciles a homogeneous pool of UI rows/tiles against `data` in O(N).
template <typename Handle, typename DataRange, typename CreateFn, typename UpdateFn, typename DestroyFn>
void reconcilePool(std::vector<Handle>& pool,
                   const DataRange& data,
                   CreateFn&& createFn,
                   UpdateFn&& updateFn,
                   DestroyFn&& destroyFn) {
  const std::size_t target = [&]() -> std::size_t {
    if constexpr (std::ranges::sized_range<DataRange>) {
      return static_cast<std::size_t>(std::ranges::size(data));
    } else {
      return static_cast<std::size_t>(std::ranges::distance(data));
    }
  }();
  while (pool.size() < target) {
    pool.push_back(std::invoke(createFn, pool.size()));
  }
  while (pool.size() > target) {
    std::invoke(destroyFn, pool.back());
    pool.pop_back();
  }
  std::size_t idx = 0;
  for (const auto& item : data) {
    std::invoke(updateFn, pool[idx], item, idx);
    ++idx;
  }
}

// Keyed reconciler preserving identity/state across reorders, insertions, and removals.
template <typename Key, typename Handle, typename DataRange, typename KeyFn,
          typename CreateFn, typename UpdateFn, typename DestroyFn>
void reconcileKeyed(std::vector<std::pair<Key, Handle>>& entries,
                    const DataRange& data,
                    KeyFn&& keyFn,
                    CreateFn&& createFn,
                    UpdateFn&& updateFn,
                    DestroyFn&& destroyFn) {
  std::unordered_map<Key, std::deque<Handle>, detail::KeyHash<Key>> existing;
  existing.reserve(entries.size());
  for (auto& [k, h] : entries) {
    existing[std::move(k)].push_back(std::move(h));
  }

  std::vector<std::pair<Key, Handle>> nextEntries;
  if constexpr (std::ranges::sized_range<DataRange>) {
    nextEntries.reserve(static_cast<std::size_t>(std::ranges::size(data)));
  }

  std::size_t idx = 0;
  for (const auto& item : data) {
    Key k = std::invoke(keyFn, item);
    auto it = existing.find(k);
    Handle h = [&]() -> Handle {
      if (it != existing.end() && !it->second.empty()) {
        Handle reused = std::move(it->second.front());
        it->second.pop_front();
        if (it->second.empty()) existing.erase(it);
        return reused;
      }
      return std::invoke(createFn, item);
    }();
    std::invoke(updateFn, h, item, idx);
    nextEntries.emplace_back(std::move(k), std::move(h));
    ++idx;
  }

  entries = std::move(nextEntries);

  for (auto& kv : existing) {
    for (auto& staleHandle : kv.second) {
      std::invoke(destroyFn, staleHandle);
    }
  }
}

} // namespace lerp::kit::ui
