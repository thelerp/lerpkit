// Offscreen tests for LerpKit C++23 Safety Primitives (<lerp/kit/Safety.hpp>).
#include "lerp/kit/Safety.hpp"

#include <QCoreApplication>
#include <QObject>
#include <QTimer>

#include <cassert>
#include <iostream>
#include <string>
#include <variant>

using namespace lerp::kit;

namespace {

Result<int> parsePositive(int v) {
  if (v <= 0) return err(std::string("must be positive"));
  return v * 2;
}

void testResultAndMatch() {
  const auto ok = parsePositive(21).transform([](int x) { return x + 1; });
  assert(ok.has_value() && *ok == 43);

  const auto bad = parsePositive(-5);
  assert(!bad.has_value() && bad.error() == "must be positive");

  struct Idle {};
  struct Loading { int attempt; };
  struct Ready { QString payload; };
  using State = std::variant<Idle, Loading, Ready>;

  State s = Loading{3};
  const QString desc = match(
      s,
      [](const Idle&) { return QStringLiteral("idle"); },
      [](const Loading& l) { return QStringLiteral("loading:%1").arg(l.attempt); },
      [](const Ready& r) { return r.payload; });
  assert(desc == QStringLiteral("loading:3"));
}

void testScopeGuardAndReentrancy() {
  int counter = 0;
  {
    auto g = onScopeExit([&]() { ++counter; });
    assert(counter == 0);
  }
  assert(counter == 1);

  {
    auto g = onScopeExit([&]() { counter += 100; });
    g.dismiss();
  }
  assert(counter == 1);

  bool busy = false;
  {
    ReentrancyGuard g1(busy);
    assert(g1.acquired());
    assert(busy);
    ReentrancyGuard g2(busy);
    assert(!g2.acquired());
  }
  assert(!busy);
}

void testUniqueFdAndNonNull() {
  int fds[2]{-1, -1};
  assert(::pipe(fds) == 0);
  UniqueFd r(fds[0]);
  UniqueFd w(fds[1]);
  assert(r.isValid() && w.isValid());

  UniqueFd r2 = std::move(r);
  assert(!r.isValid() && r2.isValid());
  const int raw = r2.get();
  r2.reset();
  assert(!r2.isValid());
  // Writing to closed pipe or closing already-closed fd confirms UniqueFd closed `raw`.
  assert(::close(raw) == -1);

  int value = 7;
  NonNull<int*> nn(&value);
  assert(*nn == 7);
  *nn = 9;
  assert(value == 9);
}

void testContextGuardedDeferAndConnect() {
  int ranLive = 0;
  int ranDead = 0;

  auto* live = new QObject();
  auto* dead = new QObject();

  defer(live, [&]() { ++ranLive; });
  defer(dead, [&]() { ++ranDead; });

  int signalCount = 0;
  auto* emitter = new QObject();
  safeConnect(emitter, &QObject::objectNameChanged, live, [&](const QString&) { ++signalCount; });
  safeConnect(emitter, &QObject::objectNameChanged, dead, [&](const QString&) { signalCount += 100; });

  delete dead; // must auto-cancel queued defer() AND disconnect safeConnect()!
  emitter->setObjectName(QStringLiteral("ping"));
  QCoreApplication::processEvents();

  assert(ranLive == 1);
  assert(ranDead == 0);
  assert(signalCount == 1);

  delete emitter;
  delete live;
}

} // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  testResultAndMatch();
  testScopeGuardAndReentrancy();
  testUniqueFdAndNonNull();
  testContextGuardedDeferAndConnect();
  std::cout << "tst_safety: all assertions passed\n";
  return 0;
}
