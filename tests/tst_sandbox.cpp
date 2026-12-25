// Kernel-level penetration & enforcement test suite for Sandbox.cpp.
// Forks isolated children for each Lerp security profile and actively attempts
// forbidden reads, writes, TCP connects, cross-domain signals, and pre-existing
// sibling-thread (TSYNC) attacks to prove kernel enforcement (EACCES/EPERM).
#include "Sandbox.hpp"

#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <netinet/in.h>
#include <pthread.h>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {

int tryRead(const std::string& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd >= 0) {
    ::close(fd);
    return 0;
  }
  return errno;
}

int tryWriteCreate(const std::string& path) {
  const int fd = ::open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0600);
  if (fd >= 0) {
    ::close(fd);
    ::unlink(path.c_str());
    return 0;
  }
  return errno;
}

int tryTcpConnect(int port) {
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return errno;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  const int rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  const int err = (rc == 0) ? 0 : errno;
  ::close(fd);
  return err;
}

int tryTcpBind() {
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return errno;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = 0;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int rc = ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  const int err = (rc == 0) ? 0 : errno;
  ::close(fd);
  return err;
}

int tryKill(pid_t target) {
  return ::kill(target, 0) == 0 ? 0 : errno;
}

bool runIsolated(const char* name, std::function<bool()> fn) {
  const pid_t pid = ::fork();
  if (pid < 0) return false;
  if (pid == 0) {
    const bool ok = fn();
    ::_exit(ok ? 0 : 1);
  }
  int st = 0;
  ::waitpid(pid, &st, 0);
  const bool passed = WIFEXITED(st) && WEXITSTATUS(st) == 0;
  std::printf("  [%s] %s\n", passed ? "PASS" : "FAIL", name);
  return passed;
}

} // namespace

int main() {
  const std::string home = std::getenv("HOME") ? std::getenv("HOME") : "/tmp";
  const pid_t parentPid = ::getpid();

  // Create a temporary secret file and an allowed image file under $HOME for testing.
  const std::string secretFile = home + "/.lerp_sandbox_test_secret_" + std::to_string(parentPid);
  const std::string allowedImg = home + "/.lerp_sandbox_test_img_" + std::to_string(parentPid) + ".png";
  const std::string writeProbe = home + "/.lerp_sandbox_test_write_" + std::to_string(parentPid);
  const std::string fontProbe = home + "/.local/share/fonts/.lerp_sandbox_font_probe_" + std::to_string(parentPid);
  const std::string thumbDir = home + "/.cache/thumbnails";
  const std::string thumbProbe = thumbDir + "/.lerp_sandbox_thumb_probe_" + std::to_string(parentPid);

  // Spin up a local loopback TCP listener so connect() would succeed if NOT blocked by Landlock.
  const int listenFd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in laddr{};
  laddr.sin_family = AF_INET;
  laddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  laddr.sin_port = 0;
  ::bind(listenFd, reinterpret_cast<sockaddr*>(&laddr), sizeof(laddr));
  ::listen(listenFd, 4);
  socklen_t llen = sizeof(laddr);
  ::getsockname(listenFd, reinterpret_cast<sockaddr*>(&laddr), &llen);
  const int tcpPort = ntohs(laddr.sin_port);

  {
    int fd = ::open(secretFile.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd >= 0) {
      const char* s = "TOP_SECRET\n";
      if (::write(fd, s, std::strlen(s)) < 0) return 1;
      ::close(fd);
    }
    fd = ::open(allowedImg.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd >= 0) {
      const char* s = "PNG_DATA\n";
      if (::write(fd, s, std::strlen(s)) < 0) return 1;
      ::close(fd);
    }
  }

  int failures = 0;
  std::printf("=== Sandbox Kernel Enforcement Penetration Tests (TCP port=%d) ===\n", tcpPort);

  // 1. StrictCalc + pre-existing sibling thread TSYNC test
  if (!runIsolated("strict-calc (FS read/write deny + TCP deny + Signal deny + TSYNC sibling thread)", [&]() {
        std::atomic<bool> threadReady{false};
        std::atomic<bool> goTest{false};
        std::atomic<int> sibReadErr{-1};
        std::atomic<int> sibTcpErr{-1};

        // Spawn sibling thread BEFORE Landlock (simulates prewarmed RenderThread/Wayland thread).
        std::thread sibling([&]() {
          threadReady.store(true);
          while (!goTest.load()) ::usleep(1000);
          sibReadErr.store(tryRead(secretFile));
          sibTcpErr.store(tryTcpConnect(tcpPort));
        });
        while (!threadReady.load()) ::usleep(1000);

        std::string poolProbe;
        std::string lerpdProbe;
        if (const char* rt = std::getenv("XDG_RUNTIME_DIR"); rt && *rt) {
          std::error_code ec;
          const std::string p1 = std::string(rt) + "/lerpkit-pool/pool.sock";
          if (std::filesystem::exists(p1, ec)) poolProbe = p1;
          const std::string p2 = std::string(rt) + "/lerpd.sock";
          if (std::filesystem::exists(p2, ec)) lerpdProbe = p2;
        }

        const auto rep = lerp::kit::runtime::applyAppSandbox("calc", {"/tmp"});
        goTest.store(true);
        sibling.join();

        if (!rep.landlockActive) {
          std::fprintf(stderr, "calc: landlock not active (%s)\n", rep.detail.c_str());
          return false;
        }
        if (tryRead(secretFile) != EACCES) {
          std::fprintf(stderr, "calc: secret file read NOT blocked!\n");
          return false;
        }
        if (tryWriteCreate(writeProbe) != EACCES) {
          std::fprintf(stderr, "calc: $HOME write NOT blocked!\n");
          return false;
        }
        if (tryTcpConnect(tcpPort) != EACCES || tryTcpBind() != EACCES) {
          std::fprintf(stderr, "calc: TCP NOT blocked!\n");
          return false;
        }
        if (tryKill(parentPid) != EPERM) {
          std::fprintf(stderr, "calc: cross-domain signal NOT blocked!\n");
          return false;
        }
        if (!rep.tsyncUsed || sibReadErr.load() != EACCES || sibTcpErr.load() != EACCES) {
          std::fprintf(stderr, "calc: TSYNC sibling thread NOT restricted! tsync=%d read=%d tcp=%d\n",
                       rep.tsyncUsed ? 1 : 0, sibReadErr.load(), sibTcpErr.load());
          return false;
        }
        if (tryWriteCreate("/tmp/.lerp_calc_tmp_ok_" + std::to_string(::getpid())) != 0) {
          std::fprintf(stderr, "calc: legitimate /tmp write failed!\n");
          return false;
        }
        if (::pthread_setname_np(::pthread_self(), "calc-test") != 0) {
          std::fprintf(stderr, "calc: pthread_setname_np failed!\n");
          return false;
        }
        // Verify defense-in-depth: pool & lerpd sockets inside XDG_RUNTIME_DIR must return EACCES!
        if (!poolProbe.empty() && tryRead(poolProbe) != EACCES) {
          std::fprintf(stderr, "calc: pool socket inside XDG_RUNTIME_DIR NOT blocked!\n");
          return false;
        }
        if (!lerpdProbe.empty() && tryRead(lerpdProbe) != EACCES) {
          std::fprintf(stderr, "calc: lerpd.sock inside XDG_RUNTIME_DIR NOT blocked!\n");
          return false;
        }
        return true;
      })) {
    ++failures;
  }

  // 2. ReadOnlyViewer (docs / media)
  if (!runIsolated("readonly-viewer (docs: read allowed, $HOME write denied, TCP denied, signal denied)", [&]() {
        const auto rep = lerp::kit::runtime::applyAppSandbox("docs");
        if (!rep.landlockActive) return false;
        if (tryRead(secretFile) != 0) {
          std::fprintf(stderr, "docs: legitimate read failed!\n");
          return false;
        }
        if (tryWriteCreate(writeProbe) != EACCES) {
          std::fprintf(stderr, "docs: $HOME write NOT blocked!\n");
          return false;
        }
        if (tryTcpConnect(tcpPort) != EACCES) {
          std::fprintf(stderr, "docs: TCP connect NOT blocked!\n");
          return false;
        }
        if (tryKill(parentPid) != EPERM) {
          std::fprintf(stderr, "docs: cross-domain signal NOT blocked!\n");
          return false;
        }
        return true;
      })) {
    ++failures;
  }

  // 3. ReadOnlySysMon (can signal processes, CANNOT write $HOME or open TCP)
  if (!runIsolated("readonly-sysmon ($HOME write denied, TCP denied, kill(parent,0) allowed)", [&]() {
        const auto rep = lerp::kit::runtime::applyAppSandbox("sysmon");
        if (!rep.landlockActive) return false;
        if (tryWriteCreate(writeProbe) != EACCES) return false;
        if (tryTcpConnect(tcpPort) != EACCES) return false;
        if (tryKill(parentPid) != 0) {
          std::fprintf(stderr, "sysmon: legitimate kill() was blocked!\n");
          return false;
        }
        return true;
      })) {
    ++failures;
  }

  // 4. FontManager (write allowed ONLY in ~/.local/share/fonts, denied in $HOME, TCP denied)
  if (!runIsolated("font-manager ($HOME write denied, ~/.local/share/fonts write allowed, TCP denied)", [&]() {
        const auto rep = lerp::kit::runtime::applyAppSandbox("fonts");
        if (!rep.landlockActive) return false;
        if (tryWriteCreate(writeProbe) != EACCES) return false;
        if (tryTcpConnect(tcpPort) != EACCES) return false;
        if (tryWriteCreate(fontProbe) != 0) {
          std::fprintf(stderr, "fonts: legitimate ~/.local/share/fonts write failed!\n");
          return false;
        }
        return true;
      })) {
    ++failures;
  }

  // 5. OfflineWorkspace (edit / archive / chooser: user workspace write allowed,
  //    Lerp config/cache/state RO-protected, TCP & signal denied)
  {
    const std::string wsDir = home + "/.lerp_sandbox_ws_" + std::to_string(parentPid);
    const std::string wsFile = wsDir + "/doc.txt";
    std::error_code wsEc;
    std::filesystem::create_directories(wsDir, wsEc);
    if (!runIsolated("offline-workspace (edit: workspace write allowed, config/cache/state/TCP/signal denied)", [&]() {
          const auto rep = lerp::kit::runtime::applyAppSandbox("edit");
          if (!rep.landlockActive) return false;
          if (tryWriteCreate(wsFile) != 0) {
            std::fprintf(stderr, "edit: workspace subdir write failed!\n");
            return false;
          }
          if (tryWriteCreate(home + "/.config/lerp/.tst_edit_cfg_" + std::to_string(::getpid())) != EACCES) {
            std::fprintf(stderr, "edit: ~/.config/lerp write NOT blocked!\n");
            return false;
          }
          if (tryWriteCreate(home + "/.cache/lerp/.tst_edit_cache_" + std::to_string(::getpid())) != EACCES) {
            std::fprintf(stderr, "edit: ~/.cache/lerp write NOT blocked!\n");
            return false;
          }
          if (tryWriteCreate(home + "/.local/state/lerp/.tst_edit_state_" + std::to_string(::getpid())) != EACCES) {
            std::fprintf(stderr, "edit: ~/.local/state/lerp write NOT blocked!\n");
            return false;
          }
          if (tryWriteCreate(home + "/.config/lerp/apps/edit/.tst_prefs_" + std::to_string(::getpid())) != 0) {
            std::fprintf(stderr, "edit: per-app prefs dir write failed!\n");
            return false;
          }
          if (tryTcpConnect(tcpPort) != EACCES) return false;
          if (tryKill(parentPid) != EPERM) return false;
          return true;
        })) {
      ++failures;
    }
    std::filesystem::remove_all(wsDir, wsEc);
  }

  // 6. ThumbWorker (strict single-file read, other $HOME file denied, $HOME write denied, thumb cache write allowed, TCP denied)
  if (!runIsolated("thumb-worker (ONLY single target file readable, secret file denied, thumb cache writable, TCP denied)", [&]() {
        const auto rep = lerp::kit::runtime::applyThumbWorkerSandbox(allowedImg, allowedImg, thumbDir);
        if (!rep.landlockActive) return false;
        if (tryRead(allowedImg) != 0) {
          std::fprintf(stderr, "thumb-worker: allowed image read failed!\n");
          return false;
        }
        if (tryRead(secretFile) != EACCES) {
          std::fprintf(stderr, "thumb-worker: secret file read NOT blocked!\n");
          return false;
        }
        if (tryWriteCreate(writeProbe) != EACCES) {
          std::fprintf(stderr, "thumb-worker: $HOME write NOT blocked!\n");
          return false;
        }
        if (tryWriteCreate(thumbProbe) != 0) {
          std::fprintf(stderr, "thumb-worker: thumbnail cache write failed!\n");
          return false;
        }
        if (tryTcpConnect(tcpPort) != EACCES) return false;
        if (tryKill(parentPid) != EPERM) return false;
        return true;
      })) {
    ++failures;
  }

  // 7. Settings Admin Token & Theme Cache Isolation (Landlock ABI 1+ boundary across calc + edit)
  {
    const std::string rtDir = std::getenv("XDG_RUNTIME_DIR")
                                  ? std::string(std::getenv("XDG_RUNTIME_DIR"))
                                  : ("/run/user/" + std::to_string(::getuid()));
    const std::string adminDir = rtDir + "/lerp-admin";
    const std::string adminTokenProbe = adminDir + "/.tst_token_" + std::to_string(parentPid);
    const std::string cacheLerpDir = home + "/.cache/lerp";
    const std::string themeCacheFile = cacheLerpDir + "/theme.json";
    const std::string themeWriteProbe = cacheLerpDir + "/.tst_theme_write_" + std::to_string(parentPid);
    std::error_code ec;
    std::filesystem::create_directories(adminDir, ec);
    std::filesystem::create_directories(cacheLerpDir, ec);
    bool createdTheme = false;
    {
      int fd = ::open(adminTokenProbe.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0600);
      if (fd >= 0) {
        if (::write(fd, "deadbeef\n", 9) < 0) return 1;
        ::close(fd);
      }
      if (!std::filesystem::exists(themeCacheFile)) {
        int tfd = ::open(themeCacheFile.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (tfd >= 0) {
          if (::write(tfd, "{\"dark\":true}\n", 14) < 0) return 1;
          ::close(tfd);
          createdTheme = true;
        }
      }
    }

    if (!runIsolated("strict-calc (lerp-admin token EACCES, theme.json RO allowed, cache/lerp write EACCES)", [&]() {
          const auto rep = lerp::kit::runtime::applyAppSandbox("calc");
          if (!rep.landlockActive) return false;
          if (tryRead(adminTokenProbe) != EACCES) {
            std::fprintf(stderr, "calc: lerp-admin token read NOT blocked!\n");
            return false;
          }
          if (tryRead(themeCacheFile) != 0) {
            std::fprintf(stderr, "calc: theme.json RO read failed!\n");
            return false;
          }
          if (tryWriteCreate(themeWriteProbe) != EACCES) {
            std::fprintf(stderr, "calc: cache/lerp write NOT blocked!\n");
            return false;
          }
          return true;
        })) {
      ++failures;
    }

    if (!runIsolated("offline-workspace (edit: lerp-admin token EACCES + custom XDG + symlink escape blocked)", [&]() {
          const std::string customRoot = home + "/.lerp_sandbox_xdg_" + std::to_string(::getpid());
          const std::string cCfg = customRoot + "/cfg";
          const std::string cCache = customRoot + "/cache";
          const std::string cState = customRoot + "/state";
          std::error_code xec;
          std::filesystem::create_directories(cCfg + "/lerp", xec);
          std::filesystem::create_directories(cCache + "/lerp", xec);
          std::filesystem::create_directories(cState + "/lerp", xec);
          // Plant a symlink inside custom cache pointing at daemon-owned cache/lerp.
          const std::string evilLink = cCache + "/evil_link";
          if (::symlink((cCache + "/lerp").c_str(), evilLink.c_str()) != 0) return false;

          ::setenv("XDG_CONFIG_HOME", cCfg.c_str(), 1);
          ::setenv("XDG_CACHE_HOME", cCache.c_str(), 1);
          ::setenv("XDG_STATE_HOME", cState.c_str(), 1);

          const auto rep = lerp::kit::runtime::applyAppSandbox("edit");
          bool ok = rep.landlockActive;
          if (ok && tryRead(adminTokenProbe) != EACCES) {
            std::fprintf(stderr, "edit: lerp-admin token read NOT blocked!\n");
            ok = false;
          }
          if (ok && tryWriteCreate(cCfg + "/lerp/config.json") != EACCES) {
            std::fprintf(stderr, "edit: custom XDG_CONFIG_HOME/lerp write NOT blocked!\n");
            ok = false;
          }
          if (ok && tryWriteCreate(evilLink + "/theme.json") != EACCES) {
            std::fprintf(stderr, "edit: symlink escape into cache/lerp NOT blocked!\n");
            ok = false;
          }
          if (ok && tryWriteCreate(cCfg + "/lerp/apps/edit/prefs.json") != 0) {
            std::fprintf(stderr, "edit: custom per-app prefs write failed!\n");
            ok = false;
          }
          return ok;
        })) {
      ++failures;
    }
    // Clean up custom XDG dirs created by child.
    for (const auto& entry : std::filesystem::directory_iterator(home, ec)) {
      if (entry.path().filename().string().rfind(".lerp_sandbox_xdg_", 0) == 0) {
        std::filesystem::remove_all(entry.path(), ec);
      }
    }

    ::unlink(adminTokenProbe.c_str());
    ::unlink(themeWriteProbe.c_str());
    if (createdTheme) ::unlink(themeCacheFile.c_str());
  }

  ::close(listenFd);
  ::unlink(secretFile.c_str());
  ::unlink(allowedImg.c_str());
  ::unlink(writeProbe.c_str());
  ::unlink(fontProbe.c_str());
  ::unlink(thumbProbe.c_str());

  std::printf("Result: %s (%d failures)\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
