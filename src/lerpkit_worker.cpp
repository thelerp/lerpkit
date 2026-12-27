// Pre-warmed SharedRhiRenderLoop standby worker for compiled lerpkit C++23 apps.
// Direct QtQuick C++23 worker: Shared QRhi, allowlisted plugin load,
// Landlock TSYNC, app.slice scope, XDG Host Portal.
#include "lerp/kit/LerpKit.hpp"
#include "IpcUtil.hpp"
#include "Sandbox.hpp"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <string>
#include <sys/prctl.h>
#include <unistd.h>
#include <vector>

using CreateWindowFn = lerp::kit::Window* (*)(int argc, char* argv[]);

struct QuickSystemdProp {
  QString name;
  QDBusVariant value;
};
struct QuickSystemdAux {
  QString name;
  QList<QuickSystemdProp> props;
};
Q_DECLARE_METATYPE(QuickSystemdProp)
Q_DECLARE_METATYPE(QuickSystemdAux)

static QDBusArgument& operator<<(QDBusArgument& arg, const QuickSystemdProp& p) {
  arg.beginStructure();
  arg << p.name << p.value;
  arg.endStructure();
  return arg;
}
static const QDBusArgument& operator>>(const QDBusArgument& arg, QuickSystemdProp& p) {
  arg.beginStructure();
  arg >> p.name >> p.value;
  arg.endStructure();
  return arg;
}
static QDBusArgument& operator<<(QDBusArgument& arg, const QuickSystemdAux& a) {
  arg.beginStructure();
  arg << a.name << a.props;
  arg.endStructure();
  return arg;
}
static const QDBusArgument& operator>>(const QDBusArgument& arg, QuickSystemdAux& a) {
  arg.beginStructure();
  arg >> a.name >> a.props;
  arg.endStructure();
  return arg;
}

namespace {

bool isValidAppName(const QByteArray& name) {
  return lerp::kit::ipc::isValidAppName(std::string_view(name.constData(), static_cast<std::size_t>(name.size())));
}

// Security (P0-1): Resolve plugin exclusively from trusted allowlisted directories,
// verifying canonical path stays inside the allowlisted root (never trusts socket paths!).
std::string resolveTrustedPlugin(const std::string& appName) {
  namespace fs = std::filesystem;
  const std::string filename = "liblerpkit-" + appName + ".so";
  std::vector<fs::path> trustedDirs;

  std::error_code ec;
  fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) {
    trustedDirs.push_back(self.parent_path().parent_path() / "lib" / "lerpkit");
    trustedDirs.push_back(self.parent_path());
  }
  trustedDirs.push_back(fs::path("/opt/lerp/current/lib/lerpkit"));
  if (const char* home = std::getenv("HOME"); home && *home) {
    trustedDirs.push_back(fs::path(home) / ".local" / "lib" / "lerpkit");
  }
  trustedDirs.push_back(fs::path("/usr/lib/lerpkit"));

  for (const fs::path& dir : trustedDirs) {
    const fs::path canonDir = fs::weakly_canonical(dir, ec);
    if (ec || canonDir.empty() || canonDir == "/tmp" || canonDir.string().rfind("/tmp/", 0) == 0) continue;
    const fs::path cand = canonDir / filename;
    if (!fs::exists(cand, ec)) continue;
    const fs::path canonCand = fs::canonical(cand, ec);
    if (ec) continue;
    const std::string dirStr = canonDir.string() + "/";
    if (canonCand.string().rfind(dirStr, 0) == 0) {
      return canonCand.string();
    }
  }
  return {};
}

void registerHostPortalAsync(const QString& appId, QObject* ctx) {
  if (appId.isEmpty()) return;
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) return;
  QDBusMessage msg = QDBusMessage::createMethodCall(
      QStringLiteral("org.freedesktop.portal.Desktop"),
      QStringLiteral("/org/freedesktop/portal/desktop"),
      QStringLiteral("org.freedesktop.host.portal.Registry"),
      QStringLiteral("Register"));
  msg << appId << QVariantMap{};
  auto* w = new QDBusPendingCallWatcher(bus.asyncCall(msg), ctx);
  QObject::connect(w, &QDBusPendingCallWatcher::finished, w, &QObject::deleteLater);
}

void moveToSystemdScopeAsync(const QString& appName, const QString& appId, QObject* ctx) {
  static const bool reg = []() {
    qDBusRegisterMetaType<QuickSystemdProp>();
    qDBusRegisterMetaType<QList<QuickSystemdProp>>();
    qDBusRegisterMetaType<QuickSystemdAux>();
    qDBusRegisterMetaType<QList<QuickSystemdAux>>();
    return true;
  }();
  Q_UNUSED(reg);

  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) return;

  const quint32 pid = static_cast<quint32>(::getpid());
  const QString unitName = QStringLiteral("app-lerpkit-%1-%2.scope").arg(appName).arg(pid);

  QList<QuickSystemdProp> props;
  props.append({QStringLiteral("PIDs"), QDBusVariant(QVariant::fromValue(QList<quint32>{pid}))});
  props.append({QStringLiteral("Slice"), QDBusVariant(QStringLiteral("app.slice"))});
  props.append({QStringLiteral("Description"), QDBusVariant(QStringLiteral("LerpKit %1 (%2)").arg(appName, appId))});
  props.append({QStringLiteral("CollectMode"), QDBusVariant(QStringLiteral("inactive-or-failed"))});

  QList<QuickSystemdAux> aux;
  QDBusMessage msg = QDBusMessage::createMethodCall(
      QStringLiteral("org.freedesktop.systemd1"),
      QStringLiteral("/org/freedesktop/systemd1"),
      QStringLiteral("org.freedesktop.systemd1.Manager"),
      QStringLiteral("StartTransientUnit"));
  msg << unitName << QStringLiteral("fail") << QVariant::fromValue(props) << QVariant::fromValue(aux);
  auto* w = new QDBusPendingCallWatcher(bus.asyncCall(msg), ctx);
  QObject::connect(w, &QDBusPendingCallWatcher::finished, w, &QObject::deleteLater);
}

QString defaultAppIdFor(const QString& appName) {
  if (appName == QStringLiteral("calc")) return QStringLiteral("org.lerp.Calculator");
  if (appName == QStringLiteral("edit")) return QStringLiteral("org.lerp.TextEditor");
  if (appName == QStringLiteral("files")) return QStringLiteral("org.lerp.Files");
  if (appName == QStringLiteral("sysmon")) return QStringLiteral("org.lerp.SystemMonitor");
  if (appName == QStringLiteral("view")) return QStringLiteral("org.lerp.ImageViewer");
  if (appName == QStringLiteral("archive")) return QStringLiteral("org.lerp.ArchiveManager");
  if (appName == QStringLiteral("docs")) return QStringLiteral("org.lerp.Documents");
  if (appName == QStringLiteral("fonts")) return QStringLiteral("org.lerp.FontBook");
  if (appName == QStringLiteral("media")) return QStringLiteral("org.lerp.MediaPlayer");
  if (appName == QStringLiteral("settings")) return QStringLiteral("org.lerp.Settings");
  if (appName == QStringLiteral("chooser")) return QStringLiteral("org.lerp.FileChooser");
  return QStringLiteral("org.lerp.") + appName;
}

} // namespace

int main(int argc, char* argv[]) {
  if (argc < 2) {
    std::fprintf(stderr, "Usage: lerpkit-worker <socket-path> | --standalone[-wait] <app-name> [args...]\n");
    return 2;
  }

  // Standalone fallback mode: dlopen allowlisted liblerpkit-<app>.so directly when pool is down.
  const bool standaloneWait = (std::strcmp(argv[1], "--standalone-wait") == 0);
  if (standaloneWait || std::strcmp(argv[1], "--standalone") == 0) {
    if (argc < 3) {
      std::fprintf(stderr, "Usage: lerpkit-worker --standalone[-wait] <app-name> [args...]\n");
      return 2;
    }
    const QByteArray appName(argv[2]);
    if (!isValidAppName(appName)) {
      std::fprintf(stderr, "lerpkit-worker: invalid app name '%s'\n", appName.constData());
      return 2;
    }
    const std::string pluginPath = resolveTrustedPlugin(appName.toStdString());
    if (pluginPath.empty()) {
      std::fprintf(stderr, "lerpkit-worker: plugin not found for '%s'\n", appName.constData());
      return 1;
    }
    const QString appNameStr = QString::fromLatin1(appName);
    const QString appId = defaultAppIdFor(appNameStr);
    lerp::kit::configureProcessDefaults();
    QCoreApplication::setApplicationName(QStringLiteral("lerp-") + appNameStr);
    QCoreApplication::setOrganizationName(QStringLiteral("Lerp"));
    QGuiApplication::setDesktopFileName(appId);
    QGuiApplication app(argc, argv);
    ::prctl(PR_SET_NAME, ("lerp-" + appName.toStdString()).substr(0, 15).c_str(), 0, 0, 0);
    lerp::kit::installAndPrewarmSharedRhi();
    void* handle = ::dlopen(pluginPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      std::fprintf(stderr, "lerpkit-worker: dlopen(%s) failed: %s\n", pluginPath.c_str(), ::dlerror());
      return 1;
    }
    auto createFn = reinterpret_cast<CreateWindowFn>(::dlsym(handle, "lerpkit_create_window"));
    if (!createFn) {
      std::fprintf(stderr, "lerpkit-worker: missing lerpkit_create_window in %s\n", pluginPath.c_str());
      return 1;
    }
    std::vector<std::string> extraPaths;
    for (int i = 3; i < argc; ++i) {
      if (argv[i] && argv[i][0] != '-') extraPaths.emplace_back(argv[i]);
    }
    const auto rep = lerp::kit::runtime::applyAppSandbox(appName.toStdString(), extraPaths);
    if (!rep.applied && !rep.isUnrestrictedProfile()) {
      std::fprintf(stderr, "lerpkit-worker: sandbox enforcement failed for '%s': %s\n",
                   appName.constData(), rep.detail.c_str());
      return 1;
    }
    registerHostPortalAsync(appId, &app);
    std::vector<char*> appArgv;
    appArgv.push_back(argv[2]);
    for (int i = 3; i < argc; ++i) appArgv.push_back(argv[i]);
    appArgv.push_back(nullptr);
    lerp::kit::Window* win = createFn(static_cast<int>(appArgv.size()) - 1, appArgv.data());
    if (!win) return 1;
    win->show();
    const int rc = app.exec();
    if (standaloneWait) {
      if (win->hasModalResult()) {
        const QByteArray res = win->modalResult().toUtf8();
        std::fprintf(stdout, "%s\n", res.constData());
        std::fflush(stdout);
        return 0;
      }
      return 1;
    }
    return rc;
  }

  const QString sockPath = QString::fromLocal8Bit(argv[1]);
  char* argv0Buf = argv[0];
  const std::size_t argv0Cap = argv[0] ? std::strlen(argv[0]) + 1 : 0;

  lerp::kit::configureProcessDefaults();
  QCoreApplication::setApplicationName(QStringLiteral("lerpkit-standby"));
  QCoreApplication::setOrganizationName(QStringLiteral("Lerp"));
  QGuiApplication::setDesktopFileName(QString());

  QGuiApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  ::prctl(PR_SET_NAME, "lerpkit-stdby", 0, 0, 0);

  QElapsedTimer prewarmTimer;
  prewarmTimer.start();
  lerp::kit::installAndPrewarmSharedRhi();
  (void)QDBusConnection::sessionBus().isConnected();
  std::fprintf(stderr, "lerpkit-worker: prewarmed SharedRhi in %lld ms\n",
               static_cast<long long>(prewarmTimer.elapsed()));

  QLocalServer::removeServer(sockPath);
  QLocalServer server;
  if (!server.listen(sockPath)) {
    std::fprintf(stderr, "lerpkit-worker: listen failed on %s\n", sockPath.toLocal8Bit().constData());
    return 1;
  }

  bool specialized = false;
  QByteArray specializedApp;
  CreateWindowFn cachedCreateFn = nullptr;
  std::vector<QPointer<lerp::kit::Window>> liveWindows;

  auto pruneAndCount = [&liveWindows]() -> int {
    liveWindows.erase(std::remove_if(liveWindows.begin(), liveWindows.end(),
                                     [](const QPointer<lerp::kit::Window>& w) { return w.isNull(); }),
                      liveWindows.end());
    return static_cast<int>(liveWindows.size());
  };

  QTimer exitTimer;
  exitTimer.setSingleShot(true);
  exitTimer.setInterval(150);
  QObject::connect(&exitTimer, &QTimer::timeout, &app, [&]() {
    if (pruneAndCount() <= 0) app.quit();
  });

  auto handleLine = [&](QLocalSocket* client, const QByteArray& rawLine) {
    const QByteArray line = rawLine.trimmed();
    if (line == "ping") {
      client->write("PONG\n");
      client->flush();
      client->disconnectFromServer();
      return;
    }
    if (line == "quit") {
      client->write("OK\n");
      client->flush();
      client->disconnectFromServer();
      QTimer::singleShot(0, &app, &QCoreApplication::quit);
      return;
    }

    // Security (P0-1): Optional "wait" prefix for modal portals; appName must match strict [a-z0-9_-]+.
    QList<QByteArray> parts = line.split('\t');
    bool waitMode = false;
    if (!parts.isEmpty() && parts[0] == "wait") {
      waitMode = true;
      parts.removeFirst();
    }
    const QByteArray appName = parts.isEmpty() ? QByteArray() : parts[0];
    if (!isValidAppName(appName)) {
      client->write("ERR invalid app name\n");
      client->flush();
      client->disconnectFromServer();
      return;
    }

    if (specialized && appName != specializedApp) {
      client->write("ERR worker already specialized for another app\n");
      client->flush();
      client->disconnectFromServer();
      return;
    }

    QElapsedTimer t;
    t.start();

    if (!specialized) {
      const std::string pluginPath = resolveTrustedPlugin(appName.toStdString());
      if (pluginPath.empty()) {
        client->write("ERR trusted plugin not found\n");
        client->flush();
        client->disconnectFromServer();
        return;
      }

      void* h = ::dlopen(pluginPath.c_str(), RTLD_NOW | RTLD_LOCAL);
      if (!h) {
        client->write(QByteArray("ERR ") + (::dlerror() ? ::dlerror() : "dlopen failed") + "\n");
        client->flush();
        client->disconnectFromServer();
        return;
      }
      auto fn = reinterpret_cast<CreateWindowFn>(::dlsym(h, "lerpkit_create_window"));
      if (!fn) {
        ::dlclose(h);
        client->write("ERR missing entrypoint\n");
        client->flush();
        client->disconnectFromServer();
        return;
      }

      specialized = true;
      specializedApp = appName;
      cachedCreateFn = fn;

      const QString appStr = QString::fromUtf8(appName);
      const QString appId = defaultAppIdFor(appStr);
      const QByteArray procName = QByteArray("lerp-") + appName;
      ::prctl(PR_SET_PDEATHSIG, 0);
      ::prctl(PR_SET_NAME, procName.constData(), 0, 0, 0);
      if (argv0Buf && argv0Cap > 1) {
        std::memset(argv0Buf, 0, argv0Cap);
        std::memcpy(argv0Buf, procName.constData(),
                    std::min<std::size_t>(static_cast<std::size_t>(procName.size()), argv0Cap - 1));
      }
      QCoreApplication::setApplicationName(QString::fromUtf8(procName));
      QGuiApplication::setDesktopFileName(appId);

      registerHostPortalAsync(appId, &app);
      moveToSystemdScopeAsync(appStr, appId, &app);

      const auto rep = lerp::kit::runtime::applyAppSandbox(appName.toStdString());
      std::fprintf(stderr, "lerpkit-worker: sandbox app=%s profile=%s (%s)\n",
                   appName.constData(), rep.profile.c_str(), rep.detail.c_str());
      if (!rep.applied && !rep.isUnrestrictedProfile()) {
        std::fprintf(stderr, "lerpkit-worker: failing closed because sandbox failed for %s\n",
                     appName.constData());
        client->write("ERR sandbox enforcement failed\n");
        client->flush();
        client->disconnectFromServer();
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
        return;
      }
    }

    std::vector<std::string> argStore;
    argStore.reserve(static_cast<std::size_t>(parts.size()));
    argStore.push_back("lerp-" + appName.toStdString());
    for (int i = 1; i < parts.size(); ++i) argStore.push_back(parts[i].toStdString());
    std::vector<char*> cArgv;
    cArgv.reserve(argStore.size() + 1);
    for (auto& s : argStore) cArgv.push_back(s.data());
    cArgv.push_back(nullptr);

    lerp::kit::Window* win = cachedCreateFn(static_cast<int>(argStore.size()), cArgv.data());
    if (!win) {
      std::fprintf(stderr, "lerpkit-worker: plugin %s returned null window\n", appName.constData());
      client->write("ERR window creation failed\n");
      client->flush();
      client->disconnectFromServer();
      if (pruneAndCount() <= 0) exitTimer.start();
      return;
    }
    liveWindows.emplace_back(win);
    exitTimer.stop();
    win->show();

    if (waitMode) {
      auto replied = std::make_shared<bool>(false);
      QPointer<QLocalSocket> safeClient(client);
      QPointer<lerp::kit::Window> safeWin(win);

      QObject::connect(win, &lerp::kit::Window::modalFinished, &app, [replied, safeClient](const QString& res) {
        if (*replied || safeClient.isNull()) return;
        *replied = true;
        QByteArray out = res.toUtf8();
        out.replace('\n', ' ').replace('\r', ' ');
        safeClient->write(QByteArray("RESULT ") + out + "\n");
        safeClient->flush();
        safeClient->disconnectFromServer();
      });
      QObject::connect(win, &lerp::kit::Window::closed, &app, [&, win, replied, safeClient]() {
        if (!*replied && !safeClient.isNull()) {
          *replied = true;
          safeClient->write("CANCEL\n");
          safeClient->flush();
          safeClient->disconnectFromServer();
        }
        win->deleteLater();
        QTimer::singleShot(0, &app, [&]() {
          if (pruneAndCount() <= 0) exitTimer.start();
        });
      });
      // If caller cancels/closes socket (e.g. XDG Portal Request.Close()), dismiss window immediately!
      QObject::connect(client, &QLocalSocket::disconnected, &app, [replied, safeWin]() {
        if (!*replied && !safeWin.isNull()) {
          *replied = true;
          safeWin->close();
        }
      });
    } else {
      QObject::connect(win, &lerp::kit::Window::closed, &app, [&, win]() {
        win->deleteLater();
        QTimer::singleShot(0, &app, [&]() {
          if (pruneAndCount() <= 0) exitTimer.start();
        });
      });
      client->write(QByteArray("OK ") + QByteArray::number(t.elapsed()) + "ms\n");
      client->flush();
      client->disconnectFromServer();
    }
  };

  QObject::connect(&server, &QLocalServer::newConnection, &server, [&]() {
    while (QLocalSocket* client = server.nextPendingConnection()) {
      auto buf = std::make_shared<QByteArray>();
      QObject::connect(client, &QLocalSocket::readyRead, client, [&, client, buf]() {
        buf->append(client->readAll());
        if (buf->size() > 65536) {
          client->write("ERR request too large\n");
          client->flush();
          client->disconnectFromServer();
          return;
        }
        const int nl = buf->indexOf('\n');
        if (nl >= 0) {
          const QByteArray line = buf->left(nl);
          buf->clear();
          handleLine(client, line);
        }
      });
      QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
    }
  });

  const int rc = app.exec();
  // Cleanly destroy all remaining windows & controllers BEFORE ~QGuiApplication()!
  for (auto& w : liveWindows) {
    if (!w.isNull()) {
      w->close();
      delete w.data();
    }
  }
  liveWindows.clear();
  // Sandboxed workers cannot unlink sockets inside $XDG_RUNTIME_DIR/lerpkit-pool/;
  // lerpkit-pool reaps worker sockets on exit. Best-effort unlink for unsandboxed workers only.
  if (specializedApp.isEmpty() || specializedApp == "files" || specializedApp == "settings") {
    QFile::remove(sockPath);
  }
  return rc;
}
