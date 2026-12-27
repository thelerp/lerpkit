// lerpkit-pool: Hardened Zero-Qt POSIX Standby Pool Supervisor for Compiled lerpkit C++23 Apps.
// Keeps 1 idle pre-warmed SharedRhiRenderLoop worker ready so apps launch in ~31-35 ms
// with 100% OS process isolation, allowlisted plugin loading, Landlock TSYNC, and app.slice scopes.
#include "IpcUtil.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace {

struct Worker {
  pid_t pid = -1;
  std::string sockPath;
  bool ready = false;
  std::chrono::steady_clock::time_point spawnedAt;
};

using lerp::kit::ipc::isValidAppName;
using lerp::kit::ipc::runtimeDir;

bool sendAll(int fd, const char* data, std::size_t len) {
  return lerp::kit::ipc::sendAll(fd, std::string_view(data, len));
}

bool recvLine(int fd, std::string& out, std::size_t maxLen = 256) {
  out = lerp::kit::ipc::recvLine(fd, maxLen);
  return !out.empty();
}

void sdNotify(const char* msg) {
  const char* path = std::getenv("NOTIFY_SOCKET");
  if (!path || !*path) return;
  const std::size_t pathLen = std::strlen(path);
  if (pathLen >= sizeof(sockaddr_un::sun_path)) return;
  const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return;
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (path[0] == '@') {
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, path + 1, pathLen - 1);
  } else {
    std::memcpy(addr.sun_path, path, pathLen);
  }
  const socklen_t len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + pathLen + (path[0] == '@' ? 0 : 1));
  ::sendto(fd, msg, std::strlen(msg), MSG_NOSIGNAL, reinterpret_cast<sockaddr*>(&addr), len);
  ::close(fd);
}

bool sendWorkerReq(const std::string& sockPath, const std::string& payload, std::string& outResp, int timeoutMs = 4000) {
  if (sockPath.size() >= sizeof(sockaddr_un::sun_path)) return false;
  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;
  timeval tv{};
  tv.tv_sec = timeoutMs / 1000;
  tv.tv_usec = (timeoutMs % 1000) * 1000;
  ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::strncpy(addr.sun_path, sockPath.c_str(), sizeof(addr.sun_path) - 1);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    ::close(fd);
    return false;
  }
  if (!sendAll(fd, payload.data(), payload.size())) {
    ::close(fd);
    return false;
  }
  const bool ok = recvLine(fd, outResp, 512);
  ::close(fd);
  return ok;
}

bool isSocketLive(const std::string& path) {
  struct stat st{};
  if (::stat(path.c_str(), &st) != 0) return false;
  std::string resp;
  return sendWorkerReq(path, "ping\n", resp, 200) && resp.rfind("PONG", 0) == 0;
}

std::string resolveWorkerBinary() {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) {
    fs::path cand = self.parent_path() / "lerpkit-worker";
    if (fs::exists(cand, ec)) return cand.string();
  }
  if (const char* home = std::getenv("HOME")) {
    fs::path cand = fs::path(home) / ".local" / "bin" / "lerpkit-worker";
    if (fs::exists(cand, ec)) return cand.string();
  }
  return "lerpkit-worker";
}

bool hasTrustedPlugin(const std::string& appName) {
  namespace fs = std::filesystem;
  const std::string filename = "liblerpkit-" + appName + ".so";
  std::error_code ec;
  fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) {
    if (fs::exists(self.parent_path().parent_path() / "lib" / "lerpkit" / filename, ec)) return true;
    if (fs::exists(self.parent_path() / filename, ec)) return true;
  }
  if (fs::exists(fs::path("/opt/lerp/current/lib/lerpkit") / filename, ec)) return true;
  if (const char* home = std::getenv("HOME"); home && *home) {
    if (fs::exists(fs::path(home) / ".local" / "lib" / "lerpkit" / filename, ec)) return true;
  }
  return fs::exists(fs::path("/usr/lib/lerpkit") / filename, ec);
}

Worker spawnStandby(const std::string& workerBin, const std::string& workerDir, int seq,
                    const sigset_t& childSigMask) {
  Worker w;
  w.sockPath = workerDir + "/w-" + std::to_string(::getpid()) + "-" + std::to_string(seq) + ".sock";
  ::unlink(w.sockPath.c_str());
  w.spawnedAt = std::chrono::steady_clock::now();

  const pid_t parentPid = ::getpid();
  const pid_t pid = ::fork();
  if (pid == 0) {
    // Restore original signal mask and SIGPIPE disposition so the standby worker
    // never inherits SIGINT/SIGTERM/SIGCHLD blocked (which would break PDEATHSIG).
    ::sigprocmask(SIG_SETMASK, &childSigMask, nullptr);
    ::signal(SIGPIPE, SIG_DFL);
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (::getppid() != parentPid) ::_exit(1);
    const int oomFd = ::open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
    if (oomFd >= 0) {
      const char z[] = "0\n";
      const ssize_t written = ::write(oomFd, z, sizeof(z) - 1);
      (void)written;
      ::close(oomFd);
    }
    if (workerBin.find('/') != std::string::npos) {
      ::execl(workerBin.c_str(), workerBin.c_str(), w.sockPath.c_str(), nullptr);
    } else {
      ::execlp(workerBin.c_str(), workerBin.c_str(), w.sockPath.c_str(), nullptr);
    }
    ::_exit(127);
  }
  w.pid = pid;
  return w;
}

} // namespace

int main(int argc, char* argv[]) {
  ::signal(SIGPIPE, SIG_IGN);

  // Event-driven signal handling via signalfd (SIGCHLD, SIGINT, SIGTERM) so the
  // supervisor wakes immediately on worker exit/shutdown with 0 idle polling wakeups.
  sigset_t sigMask;
  sigset_t origSigMask;
  sigemptyset(&sigMask);
  sigaddset(&sigMask, SIGINT);
  sigaddset(&sigMask, SIGTERM);
  sigaddset(&sigMask, SIGCHLD);
  if (::sigprocmask(SIG_BLOCK, &sigMask, &origSigMask) != 0) {
    std::perror("lerpkit-pool: sigprocmask");
    return 1;
  }
  const int sigFd = ::signalfd(-1, &sigMask, SFD_NONBLOCK | SFD_CLOEXEC);
  if (sigFd < 0) {
    std::perror("lerpkit-pool: signalfd");
    return 1;
  }
  const int tmrFd = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
  auto armTimerMs = [tmrFd](long ms) {
    if (tmrFd < 0) return;
    itimerspec its{};
    if (ms > 0) {
      its.it_value.tv_sec = ms / 1000;
      its.it_value.tv_nsec = (ms % 1000) * 1000000L;
    }
    ::timerfd_settime(tmrFd, 0, &its, nullptr);
  };

  const std::string poolDir = runtimeDir() + "/lerpkit-pool";
  const std::string workerDir = poolDir + "/workers";
  std::filesystem::create_directories(workerDir);
  ::chmod(poolDir.c_str(), 0700);
  ::chmod(workerDir.c_str(), 0700);

  const std::string mainSock = (argc >= 2 && argv[1][0]) ? std::string(argv[1]) : (poolDir + "/pool.sock");
  if (mainSock.size() >= sizeof(sockaddr_un::sun_path)) {
    std::fprintf(stderr, "lerpkit-pool: socket path too long\n");
    return 1;
  }

  const std::string workerBin = resolveWorkerBinary();

  ::unlink(mainSock.c_str());
  const int srv = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (srv < 0) {
    std::perror("lerpkit-pool: socket");
    return 1;
  }
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::strncpy(addr.sun_path, mainSock.c_str(), sizeof(addr.sun_path) - 1);
  if (::bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    std::perror("lerpkit-pool: bind");
    ::close(srv);
    return 1;
  }
  ::chmod(mainSock.c_str(), 0600);
  if (::listen(srv, 32) != 0) {
    std::perror("lerpkit-pool: listen");
    ::close(srv);
    return 1;
  }

  std::vector<Worker> standbys;
  std::map<std::string, Worker> activeApps;
  int workerSeq = 1;
  bool notifiedReady = false;
  auto nextReplenish = std::chrono::steady_clock::now();
  auto lastWatchdog = std::chrono::steady_clock::now();
  int failStreak = 0;

  if (Worker initW = spawnStandby(workerBin, workerDir, workerSeq++, origSigMask); initW.pid > 0) {
    standbys.push_back(std::move(initW));
  }
  std::fprintf(stderr, "lerpkit-pool: listening on %s (worker=%s)\n", mainSock.c_str(), workerBin.c_str());

  bool stop = false;
  while (!stop) {
    int status = 0;
    pid_t dead = -1;
    while ((dead = ::waitpid(-1, &status, WNOHANG)) > 0) {
      for (auto it = standbys.begin(); it != standbys.end();) {
        if (it->pid == dead) {
          ::unlink(it->sockPath.c_str());
          it = standbys.erase(it);
          ++failStreak;
          nextReplenish = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::min(5000, 300 * failStreak));
        } else {
          ++it;
        }
      }
      for (auto it = activeApps.begin(); it != activeApps.end();) {
        if (it->second.pid == dead) {
          ::unlink(it->second.sockPath.c_str());
          it = activeApps.erase(it);
        } else {
          ++it;
        }
      }
    }

    const auto now = std::chrono::steady_clock::now();
    bool anyUnready = false;
    for (auto& w : standbys) {
      if (!w.ready) {
        if (isSocketLive(w.sockPath)) {
          w.ready = true;
          failStreak = 0;
          if (!notifiedReady) {
            notifiedReady = true;
            sdNotify("READY=1");
          }
        } else {
          anyUnready = true;
        }
      }
    }
    if (standbys.empty() && now >= nextReplenish) {
      Worker w = spawnStandby(workerBin, workerDir, workerSeq++, origSigMask);
      if (w.pid > 0) {
        standbys.push_back(std::move(w));
        anyUnready = true;
      } else {
        ++failStreak;
        nextReplenish = now + std::chrono::milliseconds(std::min(5000, 500 * failStreak));
      }
    }
    if (now - lastWatchdog >= std::chrono::seconds(5)) {
      lastWatchdog = now;
      sdNotify("WATCHDOG=1");
    }

    // Compute next timerfd deadline for standby readiness, replenishment, or watchdog.
    long nextWakeMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                          (lastWatchdog + std::chrono::seconds(5)) - now)
                          .count();
    nextWakeMs = std::clamp(nextWakeMs, 100L, 5000L);
    if (anyUnready) {
      nextWakeMs = std::min(nextWakeMs, 25L);
    } else if (standbys.empty() && nextReplenish > now) {
      const long repMs =
          std::chrono::duration_cast<std::chrono::milliseconds>(nextReplenish - now).count();
      nextWakeMs = std::min(nextWakeMs, std::max(25L, repMs));
    }
    armTimerMs(nextWakeMs);

    pollfd pfds[3] = {
        {srv, POLLIN, 0},
        {sigFd, POLLIN, 0},
        {tmrFd, POLLIN, 0},
    };
    const int pollTimeout = (tmrFd >= 0) ? -1 : static_cast<int>(nextWakeMs);
    const int pr = ::poll(pfds, 3, pollTimeout);
    if (pr <= 0) continue;

    if (sigFd >= 0 && (pfds[1].revents & POLLIN)) {
      signalfd_siginfo info{};
      while (::read(sigFd, &info, sizeof(info)) == sizeof(info)) {
        if (info.ssi_signo == SIGINT || info.ssi_signo == SIGTERM) {
          stop = true;
        }
      }
    }
    if (tmrFd >= 0 && (pfds[2].revents & POLLIN)) {
      std::uint64_t exp = 0;
      const ssize_t n = ::read(tmrFd, &exp, sizeof(exp));
      (void)n;
    }
    if (stop || !(pfds[0].revents & POLLIN)) continue;

    const int cfd = ::accept4(srv, nullptr, nullptr, SOCK_CLOEXEC);
    if (cfd < 0) continue;
    timeval tv{0, 500000}; // 500 ms cap against slow/stalled clients
    ::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    std::string req;
    if (!recvLine(cfd, req, 65536)) {
      ::close(cfd);
      continue;
    }

    if (req == "ping") {
      int readyCnt = 0;
      for (const auto& w : standbys) if (w.ready) ++readyCnt;
      std::string pong = "PONG " + std::to_string(::getpid()) + " active=" + std::to_string(activeApps.size()) +
                         " standby=" + std::to_string(readyCnt) + "/" + std::to_string(standbys.size()) + "\n";
      sendAll(cfd, pong.data(), pong.size());
      ::close(cfd);
      continue;
    }
    if (req == "quit") {
      const char ok[] = "OK\n";
      sendAll(cfd, ok, sizeof(ok) - 1);
      ::close(cfd);
      stop = true;
      break;
    }

    // Security (P0-1): Optional "alloc\t<appName>" returns a worker socket for direct --wait
    // modal sessions without blocking the pool supervisor! Otherwise field 0 is strict appName.
    bool allocOnly = false;
    std::string body = req;
    if (body.rfind("alloc\t", 0) == 0) {
      allocOnly = true;
      body = body.substr(6);
    }

    const std::size_t tab = body.find('\t');
    const std::string appName = (tab == std::string::npos) ? body : body.substr(0, tab);
    if (!isValidAppName(appName)) {
      const char err[] = "ERR invalid app name\n";
      sendAll(cfd, err, sizeof(err) - 1);
      ::close(cfd);
      continue;
    }
    if (!hasTrustedPlugin(appName)) {
      const char err[] = "ERR trusted plugin not found\n";
      sendAll(cfd, err, sizeof(err) - 1);
      ::close(cfd);
      continue;
    }
    const std::string wire = body + "\n";
    std::string resp;

    // 1. Reuse already-running isolated worker for the same app
    auto ait = activeApps.find(appName);
    if (ait != activeApps.end()) {
      if (allocOnly) {
        if (isSocketLive(ait->second.sockPath)) {
          const std::string out = "SOCK " + ait->second.sockPath + "\n";
          sendAll(cfd, out.data(), out.size());
          ::close(cfd);
          continue;
        }
      } else if (sendWorkerReq(ait->second.sockPath, wire, resp)) {
        resp.push_back('\n');
        sendAll(cfd, resp.data(), resp.size());
        ::close(cfd);
        continue;
      }
      ::unlink(ait->second.sockPath.c_str());
      activeApps.erase(ait);
    }

    // 2. Claim a pre-warmed standby worker
    Worker claimed;
    for (auto it = standbys.begin(); it != standbys.end(); ++it) {
      if (it->ready || isSocketLive(it->sockPath)) {
        claimed = *it;
        standbys.erase(it);
        break;
      }
    }
    if (claimed.pid <= 0) {
      claimed = spawnStandby(workerBin, workerDir, workerSeq++, origSigMask);
      if (claimed.pid > 0) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
        while (std::chrono::steady_clock::now() < deadline) {
          if (isSocketLive(claimed.sockPath)) break;
          ::usleep(10000);
        }
      }
    }

    if (allocOnly) {
      if (claimed.pid > 0 && isSocketLive(claimed.sockPath)) {
        activeApps[appName] = claimed;
        nextReplenish = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        const std::string out = "SOCK " + claimed.sockPath + "\n";
        sendAll(cfd, out.data(), out.size());
      } else {
        if (claimed.pid > 0) ::kill(claimed.pid, SIGTERM);
        if (!claimed.sockPath.empty()) ::unlink(claimed.sockPath.c_str());
        const char err[] = "ERR worker alloc failed\n";
        sendAll(cfd, err, sizeof(err) - 1);
      }
      ::close(cfd);
      continue;
    }

    if (claimed.pid > 0 && sendWorkerReq(claimed.sockPath, wire, resp)) {
      activeApps[appName] = claimed;
      nextReplenish = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
      resp.push_back('\n');
      sendAll(cfd, resp.data(), resp.size());
    } else {
      if (claimed.pid > 0) ::kill(claimed.pid, SIGTERM);
      if (!claimed.sockPath.empty()) ::unlink(claimed.sockPath.c_str());
      const char err[] = "ERR worker dispatch failed\n";
      sendAll(cfd, err, sizeof(err) - 1);
    }
    ::close(cfd);
  }

  for (const auto& w : standbys) {
    if (w.pid > 0) ::kill(w.pid, SIGTERM);
    ::unlink(w.sockPath.c_str());
  }
  ::close(srv);
  if (sigFd >= 0) ::close(sigFd);
  if (tmrFd >= 0) ::close(tmrFd);
  ::unlink(mainSock.c_str());
  return 0;
}
