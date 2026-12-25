#pragma once

#include <cassert>
#include <concepts>
#include <expected>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

#if defined(QT_CORE_LIB)
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#endif

#if defined(__clang__)
#define LERP_LIFETIMEBOUND [[clang::lifetimebound]]
#define LERP_NOESCAPE [[clang::noescape]]
#define LERP_GSL_OWNER [[gsl::Owner]]
#define LERP_GSL_POINTER [[gsl::Pointer]]
#else
#define LERP_LIFETIMEBOUND
#define LERP_NOESCAPE
#define LERP_GSL_OWNER
#define LERP_GSL_POINTER
#endif

#define LERP_NON_COPYABLE(ClassName)            \
  ClassName(const ClassName&) = delete;         \
  ClassName& operator=(const ClassName&) = delete

#define LERP_NON_MOVABLE(ClassName)             \
  ClassName(ClassName&&) = delete;              \
  ClassName& operator=(ClassName&&) = delete

namespace lerp::kit {

template <typename T, typename E = std::string>
using Result = std::expected<T, E>;

#if defined(QT_CORE_LIB)
template <typename T>
using QResult = std::expected<T, QString>;
#endif

template <typename E>
[[nodiscard]] constexpr auto err(E&& error) {
  return std::unexpected<std::decay_t<E>>(std::forward<E>(error));
}

template <class... Ts>
struct Overloaded : Ts... {
  using Ts::operator()...;
};

template <typename Variant, typename... Handlers>
constexpr decltype(auto) match(Variant&& v, Handlers&&... handlers) {
  return std::visit(Overloaded{std::forward<Handlers>(handlers)...},
                    std::forward<Variant>(v));
}

template <typename Fn>
class [[nodiscard]] ScopeGuard {
public:
  explicit constexpr ScopeGuard(Fn&& fn) noexcept(std::is_nothrow_move_constructible_v<Fn>)
      : m_fn(std::forward<Fn>(fn)) {}

  ScopeGuard(ScopeGuard&& other) noexcept(std::is_nothrow_move_constructible_v<Fn>)
      : m_fn(std::move(other.m_fn)), m_active(std::exchange(other.m_active, false)) {}

  LERP_NON_COPYABLE(ScopeGuard);
  ScopeGuard& operator=(ScopeGuard&&) = delete;

  ~ScopeGuard() {
    if (m_active) m_fn();
  }

  constexpr void dismiss() noexcept { m_active = false; }

private:
  Fn m_fn;
  bool m_active = true;
};

template <typename Fn>
[[nodiscard]] constexpr auto onScopeExit(Fn&& fn) {
  return ScopeGuard<std::decay_t<Fn>>(std::forward<Fn>(fn));
}

// Guards against re-entrant mutation or unload while inside a callback.
class [[nodiscard]] ReentrancyGuard {
public:
  explicit ReentrancyGuard(bool& flag) noexcept
      : m_flag(flag), m_acquired(!flag) {
    if (m_acquired) m_flag = true;
  }

  LERP_NON_COPYABLE(ReentrancyGuard);
  LERP_NON_MOVABLE(ReentrancyGuard);

  ~ReentrancyGuard() {
    if (m_acquired) m_flag = false;
  }

  [[nodiscard]] bool acquired() const noexcept { return m_acquired; }
  explicit operator bool() const noexcept { return m_acquired; }

private:
  bool& m_flag;
  bool m_acquired;
};

template <typename Ptr>
  requires std::is_pointer_v<Ptr>
class LERP_GSL_POINTER NonNull {
public:
  using element_type = std::remove_pointer_t<Ptr>;

  constexpr explicit NonNull(Ptr p) noexcept : m_ptr(p) {
    assert(m_ptr != nullptr && "lerp::kit::NonNull constructed with nullptr");
  }
  NonNull(std::nullptr_t) = delete;

  [[nodiscard]] constexpr Ptr get() const noexcept { return m_ptr; }
  [[nodiscard]] constexpr Ptr operator->() const noexcept { return m_ptr; }
  [[nodiscard]] constexpr element_type& operator*() const noexcept { return *m_ptr; }
  constexpr operator Ptr() const noexcept { return m_ptr; }

private:
  Ptr m_ptr;
};

#if defined(__unix__) || defined(__APPLE__)
class LERP_GSL_OWNER UniqueFd {
public:
  constexpr UniqueFd() noexcept = default;
  explicit constexpr UniqueFd(int fd) noexcept : m_fd(fd) {}

  UniqueFd(UniqueFd&& other) noexcept : m_fd(std::exchange(other.m_fd, -1)) {}
  UniqueFd& operator=(UniqueFd&& other) noexcept {
    if (this != &other) {
      reset(other.release());
    }
    return *this;
  }

  LERP_NON_COPYABLE(UniqueFd);

  ~UniqueFd() { reset(); }

  [[nodiscard]] constexpr int get() const noexcept { return m_fd; }
  [[nodiscard]] constexpr bool isValid() const noexcept { return m_fd >= 0; }
  explicit constexpr operator bool() const noexcept { return isValid(); }

  [[nodiscard]] int release() noexcept { return std::exchange(m_fd, -1); }

  void reset(int newFd = -1) noexcept {
    if (m_fd >= 0 && m_fd != newFd) {
      ::close(m_fd);
    }
    m_fd = newFd;
  }

private:
  int m_fd = -1;
};
#endif

#if defined(QT_CORE_LIB)
// Schedules `fn` on `context`'s event loop; cancelled if `context` is destroyed first.
template <typename Context, typename Fn>
  requires std::derived_from<Context, QObject>
inline void defer(Context* context, Fn&& fn) {
  if (!context) return;
  QMetaObject::invokeMethod(context, std::forward<Fn>(fn), Qt::QueuedConnection);
}

// Context-bound QObject::connect so lambdas never outlive `context`.
template <typename Sender, typename Signal, typename Context, typename Slot>
  requires std::derived_from<Sender, QObject> && std::derived_from<Context, QObject>
inline QMetaObject::Connection safeConnect(Sender* sender, Signal signal, Context* context,
                                           Slot&& slot, Qt::ConnectionType type = Qt::AutoConnection) {
  if (!sender || !context) return {};
  return QObject::connect(sender, signal, context, std::forward<Slot>(slot), type);
}
#endif

} // namespace lerp::kit
