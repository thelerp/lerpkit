#pragma once

#include "lerp/kit/LerpKit.hpp"

#include <QObject>
#include <QPointer>
#include <QtGlobal>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace lerp::kit {

template <typename T>
class State;

template <typename T>
class Computed;

template <typename T>
class Binding;

template <typename S, typename T>
concept SignalOf = requires(const S& s, QObject* owner, std::function<void(const T&)> fn) {
  { s.peek() } -> std::convertible_to<T>;
  { s.get() } -> std::convertible_to<T>;
  s.observe(owner, fn, true);
};

template <typename S, typename T>
concept WritableSignalOf =
    SignalOf<S, T> && std::copy_constructible<std::remove_cvref_t<S>> &&
    requires(const std::remove_cvref_t<S>& s, const T& v) {
      s.set(v);
    };

namespace detail {

struct BindingFactory;

template <typename T>
struct IsDeeplyEq : std::bool_constant<std::equality_comparable<T>> {};

template <typename T>
inline constexpr bool kIsDeeplyEq = IsDeeplyEq<std::remove_cvref_t<T>>::value;

template <typename T>
  requires std::ranges::input_range<T> &&
           (!std::same_as<std::remove_cvref_t<std::ranges::range_value_t<T>>,
                          std::remove_cvref_t<T>>)
struct IsDeeplyEq<T>
    : std::bool_constant<std::equality_comparable<T> &&
                         kIsDeeplyEq<std::ranges::range_value_t<T>>> {};

template <typename T>
struct IsDeeplyEq<std::optional<T>>
    : std::bool_constant<std::equality_comparable<std::optional<T>> && kIsDeeplyEq<T>> {};

template <typename A, typename B>
struct IsDeeplyEq<std::pair<A, B>> : std::bool_constant<kIsDeeplyEq<A> && kIsDeeplyEq<B>> {};

template <typename... Ts>
struct IsDeeplyEq<std::tuple<Ts...>> : std::bool_constant<(kIsDeeplyEq<Ts> && ...)> {};

template <typename T>
constexpr bool equalsValue(const T& a, const T& b) {
  if constexpr (kIsDeeplyEq<T>) {
    return a == b;
  } else {
    (void)a;
    (void)b;
    return false;
  }
}

struct BoolGuard final {
  bool& flag;
  explicit BoolGuard(bool& f) noexcept : flag(f) { flag = true; }
  ~BoolGuard() { flag = false; }
  BoolGuard(const BoolGuard&) = delete;
  BoolGuard& operator=(const BoolGuard&) = delete;
};

template <typename Fn, typename T>
concept MapperFn =
    std::invocable<std::decay_t<Fn>&, const T&> &&
    (!std::is_void_v<std::invoke_result_t<std::decay_t<Fn>&, const T&>>);

template <typename Fn, typename T>
using MapResultT = std::decay_t<std::invoke_result_t<std::decay_t<Fn>&, const T&>>;

template <typename ToU, typename FromU, typename T>
concept LensPair =
    MapperFn<ToU, T> &&
    (std::invocable<std::decay_t<FromU>&, MapResultT<ToU, T>> ||
     std::invocable<std::decay_t<FromU>&, T&, MapResultT<ToU, T>>);

template <typename S>
using SignalValueT =
    std::decay_t<decltype(std::declval<const std::remove_cvref_t<S>&>().peek())>;

template <typename S>
concept AnySignal =
    std::copy_constructible<std::remove_cvref_t<S>> &&
    requires(const std::remove_cvref_t<S>& s) { s.peek(); } &&
    SignalOf<std::remove_cvref_t<S>, SignalValueT<S>>;

struct ReactiveNode : std::enable_shared_from_this<ReactiveNode> {
  enum class StateFlag : std::uint8_t { Clean = 0, Check = 1, Dirty = 2 };

  std::uint64_t version = 0;
  std::vector<std::weak_ptr<ReactiveNode>> subs;

  virtual ~ReactiveNode() = default;
  virtual void markCheck() {}
  virtual void markDirty() {}
  virtual bool ensureFresh() { return false; }
  virtual void flushEffect() {}
  virtual void resetQueuedState() {}
  virtual void recordDep(const std::shared_ptr<ReactiveNode>&) {}

  void addSub(const std::shared_ptr<ReactiveNode>& subNode) {
    if (!subNode) return;
    bool found = false;
    std::size_t write = 0;
    for (std::size_t i = 0; i < subs.size(); ++i) {
      if (auto existing = subs[i].lock()) {
        if (existing.get() == subNode.get()) found = true;
        if (write != i) subs[write] = std::move(subs[i]);
        ++write;
      }
    }
    subs.resize(write);
    if (!found) {
      subs.emplace_back(subNode);
    }
  }

  void removeSub(const ReactiveNode* target) {
    std::erase_if(subs, [target](const std::weak_ptr<ReactiveNode>& w) {
      auto sp = w.lock();
      return !sp || sp.get() == target;
    });
  }

  void pruneSubs() {
    std::erase_if(subs, [](const std::weak_ptr<ReactiveNode>& w) {
      return w.expired();
    });
  }

  void propagateDirty() {
    std::size_t write = 0;
    for (std::size_t i = 0; i < subs.size(); ++i) {
      if (auto sp = subs[i].lock()) {
        if (write != i) subs[write] = std::move(subs[i]);
        ++write;
        sp->markDirty();
      }
    }
    subs.resize(write);
  }

  void propagateCheck() {
    std::size_t write = 0;
    for (std::size_t i = 0; i < subs.size(); ++i) {
      if (auto sp = subs[i].lock()) {
        if (write != i) subs[write] = std::move(subs[i]);
        ++write;
        sp->markCheck();
      }
    }
    subs.resize(write);
  }
};

inline ReactiveNode*& currentTracker() noexcept {
  thread_local ReactiveNode* tracker = nullptr;
  return tracker;
}

class TrackerScope final {
public:
  explicit TrackerScope(ReactiveNode* next) noexcept
      : m_prev(currentTracker()) {
    currentTracker() = next;
  }

  ~TrackerScope() {
    currentTracker() = m_prev;
  }

  TrackerScope(const TrackerScope&) = delete;
  TrackerScope& operator=(const TrackerScope&) = delete;

private:
  ReactiveNode* m_prev = nullptr;
};

inline void trackNode(const std::shared_ptr<ReactiveNode>& node) {
  if (ReactiveNode* tracker = currentTracker(); tracker != nullptr && node) {
    tracker->recordDep(node);
  }
}

struct BatchEngine {
  int depth = 0;
  bool flushing = false;
  struct Pending {
    const void* key = nullptr;
    std::weak_ptr<ReactiveNode> node;
    std::function<void()> flush;
  };
  std::vector<Pending> queue;

  static BatchEngine& current() noexcept {
    thread_local BatchEngine engine;
    return engine;
  }

  void enqueue(const void* key, std::function<void()> flush,
               std::weak_ptr<ReactiveNode> node = {}) {
    for (const Pending& p : queue) {
      if (p.key == key) return;
    }
    queue.push_back(Pending{key, std::move(node), std::move(flush)});
  }

  void enqueueNode(const std::shared_ptr<ReactiveNode>& node) {
    if (!node) return;
    const void* key = node.get();
    std::weak_ptr<ReactiveNode> weak = node;
    enqueue(
        key,
        [weak]() {
          if (auto sp = weak.lock()) sp->flushEffect();
        },
        weak);
  }

  static void resetPending(std::vector<Pending>& items, std::size_t fromIndex = 0) noexcept {
    for (std::size_t i = fromIndex; i < items.size(); ++i) {
      if (auto sp = items[i].node.lock()) {
        sp->resetQueuedState();
      }
    }
    items.clear();
  }

  void flushAll() {
    if (flushing) return;
    BoolGuard guard(flushing);

    std::vector<Pending> local;
    std::size_t localIndex = 0;

    struct RecoveryGuard final {
      std::vector<Pending>& queueRef;
      std::vector<Pending>& localRef;
      std::size_t& indexRef;
      bool completed = false;
      ~RecoveryGuard() {
        if (!completed) {
          resetPending(localRef, indexRef);
          resetPending(queueRef, 0);
        }
      }
    } recovery{queue, local, localIndex};

    constexpr int kMaxPasses = 1024;
    int pass = 0;
    while (!queue.empty() && pass < kMaxPasses) {
      ++pass;
      local = std::move(queue);
      queue.clear();
      for (localIndex = 0; localIndex < local.size(); ++localIndex) {
        if (local[localIndex].flush) {
          local[localIndex].flush();
        }
      }
      local.clear();
      localIndex = 0;
    }
    if (!queue.empty()) {
      qWarning("lerp::kit::Reactive: BatchEngine exceeded max passes (possible reactive cycle)");
      resetPending(queue, 0);
    }
    recovery.completed = true;
  }
};

} // namespace detail

// Coalesces signal mutations within a scope so downstream effects and observers
// flush once per modified graph edge when the outermost BatchScope exits.
class BatchScope final {
public:
  BatchScope() noexcept { ++detail::BatchEngine::current().depth; }
  ~BatchScope() {
    auto& eng = detail::BatchEngine::current();
    if (--eng.depth == 0 && !eng.flushing) {
      eng.flushAll();
    }
  }
  BatchScope(const BatchScope&) = delete;
  BatchScope& operator=(const BatchScope&) = delete;
};

namespace detail {

struct DepRecord {
  std::shared_ptr<ReactiveNode> node;
  std::uint64_t recordedVersion = 0;
};

template <typename T>
class ComputedNode final : public ReactiveNode {
public:
  using EvalFn = std::function<T()>;

  explicit ComputedNode(EvalFn fn)
      : m_fn(std::make_shared<EvalFn>(std::move(fn))) {}

  ~ComputedNode() override {
    clearDeps();
  }

  void attachOwner(QObject* owner) {
    if (!owner) return;
    std::weak_ptr<ComputedNode> weak =
        std::static_pointer_cast<ComputedNode>(shared_from_this());
    QObject::connect(owner, &QObject::destroyed, owner, [weak]() {
      if (auto sp = weak.lock()) sp->detachOnOwnerDestroyed();
    });
  }

  void markCheck() override {
    if (m_disposed || m_state != StateFlag::Clean) return;
    m_state = StateFlag::Check;
    propagateCheck();
  }

  void markDirty() override {
    if (m_disposed || m_state == StateFlag::Dirty) return;
    const bool wasClean = (m_state == StateFlag::Clean);
    m_state = StateFlag::Dirty;
    if (wasClean) propagateCheck();
  }

  bool ensureFresh() override {
    if (m_state == StateFlag::Clean) return false;
    if (m_disposed || m_computing) return false;

    bool needsRecompute = (m_state == StateFlag::Dirty) || !m_value.has_value();
    if (!needsRecompute && m_state == StateFlag::Check) {
      const auto depsCopy = m_deps;
      for (const DepRecord& dep : depsCopy) {
        if (!dep.node) continue;
        dep.node->ensureFresh();
        if (m_disposed) return false;
        if (m_state == StateFlag::Dirty || dep.node->version != dep.recordedVersion) {
          needsRecompute = true;
          break;
        }
      }
    }

    if (m_disposed) return false;
    if (!needsRecompute) {
      m_state = StateFlag::Clean;
      return false;
    }

    const std::uint64_t prevVersion = version;
    recompute();
    return version != prevVersion;
  }

  void recordDep(const std::shared_ptr<ReactiveNode>& depNode) override {
    if (!depNode || depNode.get() == this) return;
    for (const DepRecord& d : m_deps) {
      if (d.node.get() == depNode.get()) return;
    }
    m_deps.push_back(DepRecord{depNode, depNode->version});
    depNode->addSub(shared_from_this());
  }

  [[nodiscard]] const T& value() {
    if (!m_value.has_value()) {
      if constexpr (std::default_initializable<T>) {
        m_value.emplace();
      } else {
        std::abort();
      }
    }
    return *m_value;
  }

private:
  void clearDeps() {
    for (DepRecord& d : m_deps) {
      if (d.node) d.node->removeSub(this);
    }
    m_deps.clear();
  }

  void detachOnOwnerDestroyed() {
    if (m_disposed) return;
    m_disposed = true;
    clearDeps();
    m_fn.reset();
    m_state = StateFlag::Clean;
  }

  void recompute() {
    auto fnCopy = m_fn;
    if (!fnCopy || !*fnCopy) {
      m_state = StateFlag::Clean;
      return;
    }

    auto selfPin = shared_from_this();
    (void)selfPin;
    clearDeps();
    m_state = StateFlag::Dirty;
    BoolGuard computingGuard(m_computing);

    T next = [&]() -> T {
      TrackerScope scope(this);
      return (*fnCopy)();
    }();

    if (m_disposed) {
      clearDeps();
      if (!m_value.has_value()) {
        m_value.emplace(std::move(next));
        ++version;
      }
      m_state = StateFlag::Clean;
      return;
    }

    if (!m_value.has_value()) {
      m_value.emplace(std::move(next));
      ++version;
    } else if (!equalsValue(*m_value, next)) {
      m_value.emplace(std::move(next));
      ++version;
    }
    m_state = StateFlag::Clean;
  }

  std::shared_ptr<EvalFn> m_fn;
  std::optional<T> m_value;
  std::vector<DepRecord> m_deps;
  StateFlag m_state = StateFlag::Dirty;
  bool m_computing = false;
  bool m_disposed = false;
};

class EffectNode final : public ReactiveNode {
public:
  using CleanupFn = std::function<void()>;
  using RunFn = std::function<CleanupFn()>;

  EffectNode(QObject* owner, RunFn fn)
      : m_owner(owner)
      , m_fn(std::make_shared<RunFn>(std::move(fn))) {}

  ~EffectNode() override {
    dispose();
  }

  void start() {
    if (m_disposed || m_owner.isNull()) return;
    auto self = std::static_pointer_cast<EffectNode>(shared_from_this());
    QObject::connect(m_owner.data(), &QObject::destroyed, m_owner.data(), [self]() {
      self->dispose();
    });
    execute();
  }

  void markCheck() override {
    if (m_disposed || m_owner.isNull()) return;
    if (m_state != StateFlag::Clean) return;
    m_state = StateFlag::Check;
    BatchEngine::current().enqueueNode(shared_from_this());
  }

  void markDirty() override {
    if (m_disposed || m_owner.isNull()) return;
    if (m_state == StateFlag::Dirty) return;
    const bool wasClean = (m_state == StateFlag::Clean);
    m_state = StateFlag::Dirty;
    if (wasClean) {
      BatchEngine::current().enqueueNode(shared_from_this());
    }
  }

  void resetQueuedState() override {
    m_state = StateFlag::Clean;
  }

  void flushEffect() override {
    if (m_disposed || m_owner.isNull() || m_running) return;
    if (m_state == StateFlag::Clean) return;

    bool needsRun = (m_state == StateFlag::Dirty);
    if (!needsRun && m_state == StateFlag::Check) {
      const auto depsCopy = m_deps;
      for (const DepRecord& dep : depsCopy) {
        if (!dep.node) continue;
        dep.node->ensureFresh();
        if (m_disposed || m_owner.isNull()) return;
        if (m_state == StateFlag::Dirty || dep.node->version != dep.recordedVersion) {
          needsRun = true;
          break;
        }
      }
    }

    if (m_disposed || m_owner.isNull()) return;
    if (!needsRun) {
      m_state = StateFlag::Clean;
      return;
    }

    execute();
  }

  void recordDep(const std::shared_ptr<ReactiveNode>& depNode) override {
    if (!depNode || depNode.get() == this) return;
    for (const DepRecord& d : m_deps) {
      if (d.node.get() == depNode.get()) return;
    }
    m_deps.push_back(DepRecord{depNode, depNode->version});
    depNode->addSub(shared_from_this());
  }

  void dispose() {
    if (m_disposed) return;
    m_disposed = true;
    clearDeps();
    runCleanup();
    m_fn.reset();
  }

private:
  void clearDeps() {
    for (DepRecord& d : m_deps) {
      if (d.node) d.node->removeSub(this);
    }
    m_deps.clear();
  }

  void runCleanup() {
    if (!m_cleanup) return;
    CleanupFn cb = std::move(m_cleanup);
    m_cleanup = nullptr;
    TrackerScope guard(nullptr);
    cb();
  }

  void execute() {
    if (m_disposed || m_owner.isNull() || m_running) return;
    auto fnCopy = m_fn;
    if (!fnCopy || !*fnCopy) return;

    auto selfPin = shared_from_this();
    (void)selfPin;
    BatchScope batch;
    {
      BoolGuard runningGuard(m_running);

      runCleanup();
      if (m_disposed || m_owner.isNull()) return;

      clearDeps();
      m_state = StateFlag::Clean;

      CleanupFn nextCleanup;
      {
        TrackerScope scope(this);
        nextCleanup = (*fnCopy)();
      }

      if (m_disposed || m_owner.isNull()) {
        clearDeps();
        if (nextCleanup) {
          TrackerScope guard(nullptr);
          nextCleanup();
        }
        return;
      }

      m_cleanup = std::move(nextCleanup);
    }
  }

  QPointer<QObject> m_owner;
  std::shared_ptr<RunFn> m_fn;
  CleanupFn m_cleanup;
  std::vector<DepRecord> m_deps;
  StateFlag m_state = StateFlag::Clean;
  bool m_running = false;
  bool m_disposed = false;
};

} // namespace detail

// Runs `fn()` without tracking any signal reads in the enclosing Computed/Effect.
template <typename Fn>
decltype(auto) untrack(Fn&& fn) {
  detail::TrackerScope guard(nullptr);
  return std::invoke(std::forward<Fn>(fn));
}

// Auto-tracking reactive state handle (SolidJS / SwiftUI @State style).
// Cheaply copyable handle backed by shared graph storage; observers are
// automatically lifetime-scoped to a QObject* owner.
template <typename T>
class State final {
  struct Observer {
    QPointer<QObject> owner;
    std::function<void(const T&)> fn;
  };

  struct Storage final : detail::ReactiveNode {
    T value;
    std::uint64_t lastFiredVersion = 0;
    std::vector<Observer> observers;

    explicit Storage(T initial) : value(std::move(initial)) {}

    void pruneDead() {
      std::erase_if(observers, [](const Observer& o) { return o.owner.isNull(); });
    }

    [[nodiscard]] bool hasLiveObservers() {
      pruneDead();
      return !observers.empty();
    }

    void fireNow() {
      if (lastFiredVersion == version) return;
      lastFiredVersion = version;
      pruneDead();
      std::vector<std::pair<QPointer<QObject>, std::function<void(const T&)>>> snap;
      snap.reserve(observers.size());
      for (const Observer& o : observers) {
        if (!o.owner.isNull()) snap.emplace_back(o.owner, o.fn);
      }
      const T snapshot = value;
      for (const auto& [obsOwner, cb] : snap) {
        if (!obsOwner.isNull() && cb) {
          detail::TrackerScope guard(nullptr);
          cb(snapshot);
        }
      }
    }
  };

public:
  using ValueType = T;

  explicit State(T initial = T{})
      : m_storage(std::make_shared<Storage>(std::move(initial))) {}

  [[nodiscard]] const T& get() const {
    detail::trackNode(m_storage);
    return m_storage->value;
  }

  [[nodiscard]] const T& peek() const noexcept { return m_storage->value; }
  [[nodiscard]] operator const T&() const { return get(); }
  [[nodiscard]] const T* operator->() const { return &get(); }

  void set(T next) const {
    if (detail::equalsValue(m_storage->value, next)) return;
    m_storage->value = std::move(next);
    notify();
  }

  State& operator=(T next) {
    set(std::move(next));
    return *this;
  }

  template <typename Fn>
  void update(Fn&& fn) const {
    T copy = m_storage->value;
    std::forward<Fn>(fn)(copy);
    set(std::move(copy));
  }

  void notify() const {
    BatchScope batch;
    ++m_storage->version;
    m_storage->propagateDirty();
    if (m_storage->hasLiveObservers()) {
      std::weak_ptr<Storage> weak = m_storage;
      detail::BatchEngine::current().enqueue(m_storage.get(), [weak]() {
        if (auto s = weak.lock()) s->fireNow();
      });
    }
  }

  template <typename Fn>
  void observe(QObject* owner, Fn&& fn, bool fireImmediately = true) const {
    if (!owner) return;
    std::function<void(const T&)> cb(std::forward<Fn>(fn));
    m_storage->observers.push_back(Observer{owner, cb});
    std::weak_ptr<Storage> weak = m_storage;
    QObject::connect(owner, &QObject::destroyed, owner, [weak]() {
      if (auto s = weak.lock()) s->pruneDead();
    });
    if (fireImmediately && cb) {
      const T snapshot = m_storage->value;
      detail::TrackerScope guard(nullptr);
      cb(snapshot);
    }
  }

  [[nodiscard]] std::size_t observerCount() const {
    m_storage->pruneDead();
    m_storage->pruneSubs();
    return m_storage->observers.size() + m_storage->subs.size();
  }

  [[nodiscard]] Binding<T> binding() const;

  template <typename M, typename C>
    requires (std::derived_from<T, C> && !std::is_function_v<M>)
  [[nodiscard]] Binding<M> field(M C::*member) const;

  template <typename Fn>
    requires detail::MapperFn<Fn, T>
  [[nodiscard]] Computed<detail::MapResultT<Fn, T>> map(Fn&& fn) const;

  template <typename ToU, typename FromU>
    requires detail::LensPair<ToU, FromU, T>
  [[nodiscard]] Binding<detail::MapResultT<ToU, T>> map(ToU&& toU, FromU&& fromU) const;

private:
  std::shared_ptr<Storage> m_storage;
};

// Lazy, glitch-free memoized signal derived by auto-tracking upstream .get() reads.
template <typename T>
class Computed final {
public:
  using ValueType = T;

  explicit Computed(std::shared_ptr<detail::ComputedNode<T>> node)
      : m_node(std::move(node)) {}

  template <typename Fn>
    requires (!std::same_as<std::remove_cvref_t<Fn>, Computed> &&
              !std::same_as<std::remove_cvref_t<Fn>, std::shared_ptr<detail::ComputedNode<T>>> &&
              std::invocable<Fn> &&
              std::convertible_to<std::invoke_result_t<Fn>, T>)
  explicit Computed(Fn&& fn) {
    auto fnPtr = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
    m_node = std::make_shared<detail::ComputedNode<T>>(
        [fnPtr]() -> T { return static_cast<T>((*fnPtr)()); });
  }

  [[nodiscard]] const T& get() const {
    m_node->ensureFresh();
    detail::trackNode(m_node);
    return m_node->value();
  }

  [[nodiscard]] const T& peek() const {
    m_node->ensureFresh();
    return m_node->value();
  }

  [[nodiscard]] operator const T&() const { return get(); }
  [[nodiscard]] const T* operator->() const { return &get(); }

  template <typename Fn>
  void observe(QObject* owner, Fn&& fn, bool fireImmediately = true) const {
    if (!owner || !m_node) return;
    untrack([this]() { m_node->ensureFresh(); });

    struct ObsState {
      std::shared_ptr<detail::ComputedNode<T>> node;
      std::function<void(const T&)> cb;
      std::uint64_t lastVersion = 0;
      bool initialized = false;
      bool fireImmediately = true;
    };

    auto st = std::make_shared<ObsState>(
        ObsState{m_node, std::function<void(const T&)>(std::forward<Fn>(fn)),
                 m_node->version, false, fireImmediately});

    auto obs = std::make_shared<detail::EffectNode>(
        owner,
        [st]() -> detail::EffectNode::CleanupFn {
          st->node->ensureFresh();
          detail::trackNode(st->node);
          if (!st->initialized) {
            st->initialized = true;
            st->lastVersion = st->node->version;
            if (st->fireImmediately && st->cb) {
              const T snapshot = st->node->value();
              untrack([&st, &snapshot]() { st->cb(snapshot); });
            }
            return {};
          }
          if (st->node->version != st->lastVersion) {
            st->lastVersion = st->node->version;
            if (st->cb) {
              const T snapshot = st->node->value();
              untrack([&st, &snapshot]() { st->cb(snapshot); });
            }
          }
          return {};
        });
    obs->start();
  }

  template <typename Fn>
    requires detail::MapperFn<Fn, T>
  [[nodiscard]] Computed<detail::MapResultT<Fn, T>> map(Fn&& fn) const {
    using R = detail::MapResultT<Fn, T>;
    auto fnPtr = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
    Computed<T> self = *this;
    auto node = std::make_shared<detail::ComputedNode<R>>(
        [self, fnPtr]() -> R {
          return static_cast<R>(std::invoke(*fnPtr, self.get()));
        });
    return Computed<R>(std::move(node));
  }

private:
  std::shared_ptr<detail::ComputedNode<T>> m_node;
};

template <typename Fn>
[[nodiscard]] auto computed(Fn&& fn) {
  using R = std::decay_t<std::invoke_result_t<Fn>>;
  auto fnPtr = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
  auto node = std::make_shared<detail::ComputedNode<R>>(
      [fnPtr]() -> R { return (*fnPtr)(); });
  return Computed<R>(std::move(node));
}

template <typename Fn>
[[nodiscard]] auto computed(QObject* owner, Fn&& fn) {
  using R = std::decay_t<std::invoke_result_t<Fn>>;
  auto fnPtr = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
  auto node = std::make_shared<detail::ComputedNode<R>>(
      [fnPtr]() -> R { return (*fnPtr)(); });
  if (owner) node->attachOwner(owner);
  return Computed<R>(std::move(node));
}

// Auto-tracked reactive side effect scoped to `owner`.
// Runs immediately, re-runs glitch-free when tracked dependencies change, and
// invokes any returned cleanup callable before re-runs and on owner destruction.
template <typename Fn>
inline void effect(QObject* owner, Fn&& fn) {
  if (!owner) return;
  using RawFn = std::decay_t<Fn>;
  using R = std::invoke_result_t<RawFn>;
  auto fnPtr = std::make_shared<RawFn>(std::forward<Fn>(fn));

  auto node = std::make_shared<detail::EffectNode>(
      owner,
      [fnPtr]() -> detail::EffectNode::CleanupFn {
        if constexpr (std::is_void_v<R>) {
          (*fnPtr)();
          return {};
        } else if constexpr (std::convertible_to<R, detail::EffectNode::CleanupFn>) {
          return detail::EffectNode::CleanupFn((*fnPtr)());
        } else {
          (void)(*fnPtr)();
          return {};
        }
      });
  node->start();
}

// Two-way reactive binding handle (SwiftUI @Binding style).
template <typename T>
class Binding final {
public:
  using ValueType = T;

  Binding() = default;

  Binding(const State<T>& state)
      : m_get([state]() -> T { return state.get(); })
      , m_peek([state]() -> T { return state.peek(); })
      , m_set([state](T next) { state.set(std::move(next)); })
      , m_observe([state](QObject* owner, std::function<void(const T&)> fn, bool fireImmediately) {
          state.observe(owner, std::move(fn), fireImmediately);
        }) {}

  template <typename GetFn, typename SetFn, typename ObsFn>
  [[nodiscard]] static Binding make(GetFn&& getFn, SetFn&& setFn, ObsFn&& observeFn) {
    struct Impl {
      std::decay_t<GetFn> get;
      std::decay_t<SetFn> set;
      std::decay_t<ObsFn> obs;
    };
    auto impl = std::make_shared<Impl>(
        Impl{std::forward<GetFn>(getFn), std::forward<SetFn>(setFn),
             std::forward<ObsFn>(observeFn)});

    Binding b;
    b.m_get = [impl]() -> T { return static_cast<T>(impl->get()); };
    b.m_peek = [impl]() -> T {
      return untrack([&impl]() -> T { return static_cast<T>(impl->get()); });
    };
    b.m_set = [impl](T next) { impl->set(std::move(next)); };
    b.m_observe = [impl](QObject* owner, std::function<void(const T&)> fn, bool fireImmediately) {
      if constexpr (std::invocable<std::decay_t<ObsFn>&, QObject*, std::function<void(const T&)>, bool>) {
        impl->obs(owner, std::move(fn), fireImmediately);
      } else {
        struct ObsState {
          std::function<void(const T&)> cb;
          bool registering = true;
          bool firedDuringReg = false;
        };
        auto st = std::make_shared<ObsState>(ObsState{std::move(fn), true, false});
        QPointer<QObject> ownerGuard(owner);
        impl->obs(owner, std::function<void(const T&)>([st, fireImmediately](const T& v) {
          if (st->registering) {
            st->firedDuringReg = true;
            if (!fireImmediately) return;
          }
          if (st->cb) st->cb(v);
        }));
        st->registering = false;
        if (fireImmediately && !st->firedDuringReg && !ownerGuard.isNull() && st->cb) {
          const T initial = untrack([&impl]() -> T { return static_cast<T>(impl->get()); });
          detail::TrackerScope guard(nullptr);
          st->cb(initial);
        }
      }
    };
    return b;
  }

  [[nodiscard]] T get() const {
    if (m_get) return m_get();
    if constexpr (std::default_initializable<T>) {
      return T{};
    } else {
      std::abort();
    }
  }

  [[nodiscard]] T peek() const {
    if (m_peek) return m_peek();
    if constexpr (std::default_initializable<T>) {
      return T{};
    } else {
      std::abort();
    }
  }

  void set(T next) const {
    if (m_set) m_set(std::move(next));
  }

  Binding& operator=(T next) {
    set(std::move(next));
    return *this;
  }

  Binding(const Binding&) = default;
  Binding(Binding&&) = default;
  Binding& operator=(const Binding&) = default;
  Binding& operator=(Binding&&) = default;

  template <typename Fn>
  void update(Fn&& fn) const {
    T copy = peek();
    std::forward<Fn>(fn)(copy);
    set(std::move(copy));
  }

  template <typename Fn>
  void observe(QObject* owner, Fn&& fn, bool fireImmediately = true) const {
    if (!owner || !m_observe) return;
    m_observe(owner, std::function<void(const T&)>(std::forward<Fn>(fn)), fireImmediately);
  }

  template <typename M, typename C>
    requires (std::derived_from<T, C> && !std::is_function_v<M>)
  [[nodiscard]] Binding<M> field(M C::*member) const;

  template <typename Fn>
    requires detail::MapperFn<Fn, T>
  [[nodiscard]] Computed<detail::MapResultT<Fn, T>> map(Fn&& fn) const {
    using R = detail::MapResultT<Fn, T>;
    auto fnPtr = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
    Binding<T> self = *this;
    auto node = std::make_shared<detail::ComputedNode<R>>(
        [self, fnPtr]() -> R {
          return static_cast<R>(std::invoke(*fnPtr, self.get()));
        });
    return Computed<R>(std::move(node));
  }

  template <typename ToU, typename FromU>
    requires detail::LensPair<ToU, FromU, T>
  [[nodiscard]] Binding<detail::MapResultT<ToU, T>> map(ToU&& toU, FromU&& fromU) const;

private:
  friend struct detail::BindingFactory;

  Binding(std::function<T()> getFn,
          std::function<T()> peekFn,
          std::function<void(T)> setFn,
          std::function<void(QObject*, std::function<void(const T&)>, bool)> obsFn)
      : m_get(std::move(getFn))
      , m_peek(std::move(peekFn))
      , m_set(std::move(setFn))
      , m_observe(std::move(obsFn)) {}

  std::function<T()> m_get;
  std::function<T()> m_peek;
  std::function<void(T)> m_set;
  std::function<void(QObject*, std::function<void(const T&)>, bool)> m_observe;
};

namespace detail {

struct BindingFactory final {
  template <typename Source, typename M, typename C>
  [[nodiscard]] static Binding<M> makeField(const Source& source, M C::*member) {
    using T = typename Source::ValueType;
    return Binding<M>(
        [source, member]() -> M { return source.get().*member; },
        [source, member]() -> M { return source.peek().*member; },
        [source, member](M next) {
          if constexpr (std::is_lvalue_reference_v<decltype(source.peek())>) {
            const T& current = source.peek();
            if (equalsValue(current.*member, next)) return;
            T copy = current;
            copy.*member = std::move(next);
            source.set(std::move(copy));
          } else {
            T copy = source.peek();
            if (equalsValue(copy.*member, next)) return;
            copy.*member = std::move(next);
            source.set(std::move(copy));
          }
        },
        [source, member](QObject* owner, std::function<void(const M&)> fn, bool fireImmediately) {
          if (!owner) return;
          struct FieldObs {
            std::function<void(const M&)> cb;
            std::optional<M> lastVal;
          };
          auto obs = std::make_shared<FieldObs>(FieldObs{std::move(fn), std::nullopt});
          if (!fireImmediately) {
            obs->lastVal.emplace(source.peek().*member);
          }
          source.observe(
              owner,
              [obs, member](const T& fullVal) {
                const M cur = fullVal.*member;
                if (obs->lastVal.has_value() && equalsValue(*obs->lastVal, cur)) {
                  return;
                }
                obs->lastVal.emplace(cur);
                if (obs->cb) obs->cb(cur);
              },
              fireImmediately);
        });
  }

  template <typename Source, typename ToU, typename FromU>
  [[nodiscard]] static auto makeLens(const Source& source, ToU&& toU, FromU&& fromU)
      -> Binding<MapResultT<ToU, typename Source::ValueType>> {
    using T = typename Source::ValueType;
    using ToFn = std::decay_t<ToU>;
    using FromFn = std::decay_t<FromU>;
    using U = MapResultT<ToU, T>;

    struct Lens {
      ToFn to;
      FromFn from;
    };
    auto lens = std::make_shared<Lens>(
        Lens{std::forward<ToU>(toU), std::forward<FromU>(fromU)});

    return Binding<U>(
        [source, lens]() -> U {
          return static_cast<U>(std::invoke(lens->to, source.get()));
        },
        [source, lens]() -> U {
          return untrack([&source, &lens]() -> U {
            return static_cast<U>(std::invoke(lens->to, source.peek()));
          });
        },
        [source, lens](U next) {
          if constexpr (std::invocable<FromFn&, T&, U>) {
            if constexpr (std::is_lvalue_reference_v<decltype(source.peek())>) {
              const T& current = source.peek();
              const U cur = untrack([&lens, &current]() -> U {
                return static_cast<U>(std::invoke(lens->to, current));
              });
              if (equalsValue(cur, next)) return;
              T copy = current;
              if constexpr (std::is_void_v<std::invoke_result_t<FromFn&, T&, U>>) {
                std::invoke(lens->from, copy, std::move(next));
                source.set(std::move(copy));
              } else {
                source.set(static_cast<T>(std::invoke(lens->from, copy, std::move(next))));
              }
            } else {
              T copy = source.peek();
              const U cur = untrack([&lens, &copy]() -> U {
                return static_cast<U>(std::invoke(lens->to, copy));
              });
              if (equalsValue(cur, next)) return;
              if constexpr (std::is_void_v<std::invoke_result_t<FromFn&, T&, U>>) {
                std::invoke(lens->from, copy, std::move(next));
                source.set(std::move(copy));
              } else {
                source.set(static_cast<T>(std::invoke(lens->from, copy, std::move(next))));
              }
            }
          } else {
            const U cur = untrack([&source, &lens]() -> U {
              return static_cast<U>(std::invoke(lens->to, source.peek()));
            });
            if (equalsValue(cur, next)) return;
            source.set(static_cast<T>(std::invoke(lens->from, std::move(next))));
          }
        },
        [source, lens](QObject* owner, std::function<void(const U&)> fn, bool fireImmediately) {
          if (!owner) return;
          struct MapObs {
            std::function<void(const U&)> cb;
            std::optional<U> lastVal;
          };
          auto obs = std::make_shared<MapObs>(MapObs{std::move(fn), std::nullopt});
          if (!fireImmediately) {
            obs->lastVal.emplace(untrack([&source, &lens]() -> U {
              return static_cast<U>(std::invoke(lens->to, source.peek()));
            }));
          }
          source.observe(
              owner,
              [obs, lens](const T& fullVal) {
                const U cur = untrack([&lens, &fullVal]() -> U {
                  return static_cast<U>(std::invoke(lens->to, fullVal));
                });
                if (obs->lastVal.has_value() && equalsValue(*obs->lastVal, cur)) {
                  return;
                }
                obs->lastVal.emplace(cur);
                if (obs->cb) obs->cb(cur);
              },
              fireImmediately);
        });
  }
};

} // namespace detail

template <typename T>
[[nodiscard]] inline Binding<T> State<T>::binding() const {
  return Binding<T>(*this);
}

template <typename T>
template <typename M, typename C>
  requires (std::derived_from<T, C> && !std::is_function_v<M>)
[[nodiscard]] inline Binding<M> State<T>::field(M C::*member) const {
  return detail::BindingFactory::makeField(*this, member);
}

template <typename T>
template <typename Fn>
  requires detail::MapperFn<Fn, T>
[[nodiscard]] inline Computed<detail::MapResultT<Fn, T>>
State<T>::map(Fn&& fn) const {
  using R = detail::MapResultT<Fn, T>;
  auto fnPtr = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
  State<T> self = *this;
  auto node = std::make_shared<detail::ComputedNode<R>>(
      [self, fnPtr]() -> R {
        return static_cast<R>(std::invoke(*fnPtr, self.get()));
      });
  return Computed<R>(std::move(node));
}

template <typename T>
template <typename ToU, typename FromU>
  requires detail::LensPair<ToU, FromU, T>
[[nodiscard]] inline Binding<detail::MapResultT<ToU, T>>
State<T>::map(ToU&& toU, FromU&& fromU) const {
  return detail::BindingFactory::makeLens(
      *this, std::forward<ToU>(toU), std::forward<FromU>(fromU));
}

template <typename T>
template <typename M, typename C>
  requires (std::derived_from<T, C> && !std::is_function_v<M>)
[[nodiscard]] inline Binding<M> Binding<T>::field(M C::*member) const {
  return detail::BindingFactory::makeField(*this, member);
}

template <typename T>
template <typename ToU, typename FromU>
  requires detail::LensPair<ToU, FromU, T>
[[nodiscard]] inline Binding<detail::MapResultT<ToU, T>>
Binding<T>::map(ToU&& toU, FromU&& fromU) const {
  return detail::BindingFactory::makeLens(
      *this, std::forward<ToU>(toU), std::forward<FromU>(fromU));
}

// Derives a reactive State<R> from one or more source signals, auto-scoped to `owner`.
template <typename Fn, detail::AnySignal... Ss>
  requires (sizeof...(Ss) > 0) &&
           std::invocable<std::decay_t<Fn>&, const detail::SignalValueT<Ss>&...> &&
           (!std::is_void_v<std::invoke_result_t<std::decay_t<Fn>&, const detail::SignalValueT<Ss>&...>>)
[[nodiscard]] auto derive(QObject* owner, Fn&& fn, const Ss&... deps) {
  using RawFn = std::decay_t<Fn>;
  using R = std::decay_t<std::invoke_result_t<RawFn&, const detail::SignalValueT<Ss>&...>>;

  struct DeriveState {
    RawFn fn;
    std::tuple<std::remove_cvref_t<Ss>...> deps;
    bool initialized = false;
  };

  auto st = std::make_shared<DeriveState>(
      DeriveState{std::forward<Fn>(fn), std::tuple<std::remove_cvref_t<Ss>...>(deps...), false});

  State<R> out(untrack([&st]() -> R {
    return std::apply(
        [&st](const auto&... s) -> R {
          std::tuple<decltype(s.peek())...> vals{s.peek()...};
          return std::apply(
              [&st](const auto&... vs) -> R { return std::invoke(st->fn, vs...); },
              std::as_const(vals));
        },
        st->deps);
  }));
  if (!owner) return out;

  effect(owner, [st, out]() {
    if (!st->initialized) {
      st->initialized = true;
      std::apply([](const auto&... s) { ((void)s.get(), ...); }, st->deps);
      return;
    }
    R next = std::apply(
        [&st](const auto&... s) -> R {
          std::tuple<decltype(s.get())...> vals{s.get()...};
          return untrack([&st, &vals]() -> R {
            return std::apply(
                [&st](const auto&... vs) -> R { return std::invoke(st->fn, vs...); },
                std::as_const(vals));
          });
        },
        st->deps);
    out.set(std::move(next));
  });
  return out;
}

// Runs `fn(Theme::instance().palette())` immediately and on every Theme::changed,
// automatically disconnected when `owner` is destroyed.
template <typename Fn>
inline void onTheme(QObject* owner, Fn&& fn, bool fireImmediately = true) {
  if (!owner) return;
  auto cb = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
  auto invoke = [cb]() {
    detail::TrackerScope guard(nullptr);
    if constexpr (std::invocable<std::decay_t<Fn>, const Palette&>) {
      (*cb)(Theme::instance().palette());
    } else {
      (*cb)();
    }
  };
  QObject::connect(&Theme::instance(), &Theme::changed, owner, invoke);
  if (fireImmediately) invoke();
}

static_assert(SignalOf<State<int>, int>);
static_assert(SignalOf<Computed<int>, int>);
static_assert(SignalOf<Binding<int>, int>);
static_assert(WritableSignalOf<State<int>, int>);
static_assert(WritableSignalOf<Binding<int>, int>);
static_assert(!WritableSignalOf<Computed<int>, int>);

} // namespace lerp::kit
