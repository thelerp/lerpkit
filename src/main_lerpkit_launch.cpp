// lerpkit-launch: Minimal POSIX launcher for compiled lerpkit apps.
// Dispatches appName to lerpkit-pool, falling back to standalone execution if no pool is running.
#include "IpcUtil.hpp"
#include "lerp/kit/Safety.hpp"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using lerp::kit::ipc::isValidAppName;
using lerp::kit::ipc::poolSocketPath;

std::string findSibling(const std::string& filename) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) {
    fs::path cand = self.parent_path() / filename;
    if (fs::exists(cand, ec)) return cand.string();
  }
  if (const char* home = std::getenv("HOME")) {
    for (const char* sub : {".local/lib/lerpkit", ".local/bin"}) {
      fs::path cand = fs::path(home) / sub / filename;
      if (fs::exists(cand, ec)) return cand.string();
    }
  }
  return {};
}

std::string appNameFromArgv0(const char* argv0) {
  if (!argv0 || !*argv0) return {};
  static constexpr std::array<std::pair<std::string_view, std::string_view>, 12> kArgv0Map = {{
      {"lerp-calc",     "calc"},
      {"lerp-files",    "files"},
      {"lerp-edit",     "edit"},
      {"lerp-sysmon",   "sysmon"},
      {"lerp-view",     "view"},
      {"lerp-docs",     "docs"},
      {"lerp-archive",  "archive"},
      {"lerp-fonts",    "fonts"},
      {"lerp-media",    "media"},
      {"lerp-settings", "settings"},
      {"lerp-chooser",  "chooser"},
      {"lerp-capture",  "capture"},
  }};
  const std::string base = std::filesystem::path(argv0).filename().string();
  for (const auto& [exe, app] : kArgv0Map) {
    if (base == exe) return std::string(app);
  }
  return {};
}

} // namespace

int main(int argc, char* argv[]) {
  const std::string invokedApp = appNameFromArgv0(argc > 0 ? argv[0] : nullptr);
  bool waitMode = false;
  int argIdx = 1;
  std::string arg;

  if (!invokedApp.empty()) {
    arg = invokedApp;
    if (argIdx < argc && std::string(argv[argIdx]) == "--wait") {
      waitMode = true;
      ++argIdx;
    }
    --argIdx; // so args loop below starts at first user argument (argv[1] or argv[2])
  } else {
    if (argc < 2) {
      std::fprintf(stderr, "Usage: lerpkit-launch [--wait] <app-name> [args...] | --ping | --quit\n");
      return 2;
    }
    if (std::string(argv[argIdx]) == "--wait") {
      waitMode = true;
      ++argIdx;
      if (argIdx >= argc) {
        std::fprintf(stderr, "lerpkit-launch: --wait requires <app-name>\n");
        return 2;
      }
    }
    arg = argv[argIdx];
  }
  const std::string sockPath = poolSocketPath();

  auto sendToSock = [](const std::string& targetSock, const std::string& payload, std::string& outResp,
                       int recvTimeoutSec) -> bool {
    if (targetSock.size() >= sizeof(sockaddr_un::sun_path)) return false;
    lerp::kit::UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) return false;
    timeval stv{4, 0};
    ::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof(stv));
    if (recvTimeoutSec > 0) {
      timeval rtv{recvTimeoutSec, 0};
      ::setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof(rtv));
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, targetSock.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd.get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      return false;
    }
    if (!lerp::kit::ipc::sendAll(fd.get(), payload)) return false;
    outResp = lerp::kit::ipc::recvLine(fd.get(), 4096);
    return !outResp.empty();
  };

  if (!waitMode && arg == "--ping") {
    std::string r;
    if (!sendToSock(sockPath, "ping\n", r, 4)) return 1;
    std::fprintf(stdout, "%s\n", r.c_str());
    return 0;
  }
  if (!waitMode && arg == "--quit") {
    std::string r;
    if (!sendToSock(sockPath, "quit\n", r, 4)) return 1;
    std::fprintf(stdout, "%s\n", r.c_str());
    return 0;
  }

  if (!isValidAppName(arg)) {
    std::fprintf(stderr, "lerpkit-launch: invalid app name '%s'\n", arg.c_str());
    return 2;
  }

  std::string argsTail;
  for (int i = argIdx + 1; i < argc; ++i) {
    if (!argv[i]) continue;
    argsTail.push_back('\t');
    for (const char* p = argv[i]; *p && argsTail.size() < 60000; ++p) {
      if (*p != '\t' && *p != '\n' && *p != '\r') argsTail.push_back(*p);
    }
  }

  if (waitMode) {
    std::string allocResp;
    if (sendToSock(sockPath, "alloc\t" + arg + "\n", allocResp, 4) && allocResp.rfind("SOCK ", 0) == 0) {
      const std::string workerSock = allocResp.substr(5);
      std::string waitResp;
      if (sendToSock(workerSock, "wait\t" + arg + argsTail + "\n", waitResp, /*no timeout*/ 0)) {
        if (waitResp.rfind("RESULT ", 0) == 0) {
          std::fprintf(stdout, "%s\n", waitResp.substr(7).c_str());
          return 0;
        }
        return 1; // CANCEL
      }
      return 1;
    }
    // Pool is unavailable (e.g. running on GNOME/KDE/Sway): fall back to standalone worker.
    const std::string workerBin = findSibling("lerpkit-worker");
    if (!workerBin.empty()) {
      std::vector<char*> args;
      args.push_back(const_cast<char*>(workerBin.c_str()));
      args.push_back(const_cast<char*>("--standalone-wait"));
      args.push_back(const_cast<char*>(arg.c_str()));
      for (int i = argIdx + 1; i < argc; ++i) args.push_back(argv[i]);
      args.push_back(nullptr);
      ::execv(workerBin.c_str(), args.data());
    }
    return 1;
  }

  std::string resp;
  if (sendToSock(sockPath, arg + argsTail + "\n", resp, 4) && resp.rfind("OK", 0) == 0) {
    return 0;
  }

  const std::string workerBin = findSibling("lerpkit-worker");
  if (!workerBin.empty()) {
    std::vector<char*> args;
    args.push_back(const_cast<char*>(workerBin.c_str()));
    args.push_back(const_cast<char*>("--standalone"));
    args.push_back(const_cast<char*>(arg.c_str()));
    for (int i = argIdx + 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    ::execv(workerBin.c_str(), args.data());
  }
  const std::string bin = findSibling("lerp-" + arg + "-compiled");
  if (!bin.empty()) {
    std::vector<char*> args;
    args.push_back(const_cast<char*>(bin.c_str()));
    args.push_back(const_cast<char*>("--standalone"));
    for (int i = argIdx + 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    ::execv(bin.c_str(), args.data());
  }
  std::fprintf(stderr, "lerpkit-launch: app '%s' not found\n", arg.c_str());
  return 1;
}
