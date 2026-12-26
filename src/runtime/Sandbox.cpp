#include "Sandbox.hpp"

#include <cctype>
#include <cstddef>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/landlock.h>
#endif

namespace lerp::kit::runtime {

namespace {

#if defined(__linux__) && defined(__NR_landlock_create_ruleset)

// Compat definitions for building on older Linux UAPI headers (e.g. Ubuntu 24.04
// LTS linux 6.8) while preserving full Landlock ABI 6/8/9 enforcement at runtime
// on newer kernels.
#ifndef LANDLOCK_ACCESS_FS_IOCTL_DEV
#define LANDLOCK_ACCESS_FS_IOCTL_DEV (1ULL << 15)
#endif
#ifndef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
#define LANDLOCK_ACCESS_FS_RESOLVE_UNIX (1ULL << 16)
#endif
#ifndef LANDLOCK_ACCESS_NET_BIND_TCP
#define LANDLOCK_ACCESS_NET_BIND_TCP (1ULL << 0)
#endif
#ifndef LANDLOCK_ACCESS_NET_CONNECT_TCP
#define LANDLOCK_ACCESS_NET_CONNECT_TCP (1ULL << 1)
#endif
#ifndef LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET
#define LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET (1ULL << 0)
#endif
#ifndef LANDLOCK_SCOPE_SIGNAL
#define LANDLOCK_SCOPE_SIGNAL (1ULL << 1)
#endif
#ifndef LANDLOCK_RESTRICT_SELF_TSYNC
#define LANDLOCK_RESTRICT_SELF_TSYNC (1U << 3)
#endif

struct LerpLandlockRulesetAttr {
  std::uint64_t handled_access_fs;
  std::uint64_t handled_access_net;
  std::uint64_t scoped;
};

std::size_t rulesetAttrSizeForAbi(int abi) {
  if (abi >= 6) return sizeof(LerpLandlockRulesetAttr);
  if (abi >= 4) return offsetof(LerpLandlockRulesetAttr, scoped);
  return offsetof(LerpLandlockRulesetAttr, handled_access_net);
}

int sysLandlockCreateRuleset(const LerpLandlockRulesetAttr* attr, std::size_t size, std::uint32_t flags) {
  return static_cast<int>(::syscall(__NR_landlock_create_ruleset, attr, size, flags));
}

int sysLandlockAddRule(int rulesetFd, landlock_rule_type type, const void* attr, std::uint32_t flags) {
  return static_cast<int>(::syscall(__NR_landlock_add_rule, rulesetFd, type, attr, flags));
}

int sysLandlockRestrictSelf(int rulesetFd, std::uint32_t flags) {
  return static_cast<int>(::syscall(__NR_landlock_restrict_self, rulesetFd, flags));
}

constexpr std::uint64_t kFsFileOnlyBits =
    LANDLOCK_ACCESS_FS_EXECUTE |
    LANDLOCK_ACCESS_FS_WRITE_FILE |
    LANDLOCK_ACCESS_FS_READ_FILE
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    | LANDLOCK_ACCESS_FS_TRUNCATE
#endif
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    | LANDLOCK_ACCESS_FS_IOCTL_DEV
#endif
#ifdef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
    | LANDLOCK_ACCESS_FS_RESOLVE_UNIX
#endif
    ;

std::uint64_t supportedFsMask([[maybe_unused]] int abi) {
  std::uint64_t m =
      LANDLOCK_ACCESS_FS_EXECUTE |
      LANDLOCK_ACCESS_FS_WRITE_FILE |
      LANDLOCK_ACCESS_FS_READ_FILE |
      LANDLOCK_ACCESS_FS_READ_DIR |
      LANDLOCK_ACCESS_FS_REMOVE_DIR |
      LANDLOCK_ACCESS_FS_REMOVE_FILE |
      LANDLOCK_ACCESS_FS_MAKE_CHAR |
      LANDLOCK_ACCESS_FS_MAKE_DIR |
      LANDLOCK_ACCESS_FS_MAKE_REG |
      LANDLOCK_ACCESS_FS_MAKE_SOCK |
      LANDLOCK_ACCESS_FS_MAKE_FIFO |
      LANDLOCK_ACCESS_FS_MAKE_BLOCK |
      LANDLOCK_ACCESS_FS_MAKE_SYM;
#ifdef LANDLOCK_ACCESS_FS_REFER
  if (abi >= 2) m |= LANDLOCK_ACCESS_FS_REFER;
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
  if (abi >= 3) m |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
  if (abi >= 5) m |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
#ifdef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
  if (abi >= 9) m |= LANDLOCK_ACCESS_FS_RESOLVE_UNIX;
#endif
  return m;
}

std::uint64_t supportedNetMask([[maybe_unused]] int abi) {
  std::uint64_t m = 0;
#if defined(LANDLOCK_ACCESS_NET_BIND_TCP) && defined(LANDLOCK_ACCESS_NET_CONNECT_TCP)
  if (abi >= 4) {
    m |= LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
  }
#endif
  return m;
}

std::uint64_t supportedScopeMask([[maybe_unused]] int abi) {
  std::uint64_t m = 0;
#if defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET) && defined(LANDLOCK_SCOPE_SIGNAL)
  if (abi >= 6) {
    m |= LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
  }
#endif
  return m;
}

void addPathRule(int rulesetFd, const std::string& path, std::uint64_t access,
                 std::uint64_t handledFs, bool followFinalSymlink = false) {
  if (path.empty() || handledFs == 0) return;
  const int flags = O_PATH | O_CLOEXEC | (followFinalSymlink ? 0 : O_NOFOLLOW);
  const int fd = ::open(path.c_str(), flags);
  if (fd < 0) return;

  struct stat st{};
  if (::fstat(fd, &st) == 0 && (followFinalSymlink || !S_ISLNK(st.st_mode))) {
    if (!S_ISDIR(st.st_mode)) {
      access &= kFsFileOnlyBits;
    }
    access &= handledFs;
    if (access != 0) {
      landlock_path_beneath_attr rule{};
      rule.allowed_access = access;
      rule.parent_fd = fd;
      (void)sysLandlockAddRule(rulesetFd, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
    }
  }
  ::close(fd);
}

std::string normalizePath(const std::string& raw) {
  if (raw.empty()) return {};
  std::string norm = std::filesystem::path(raw).lexically_normal().string();
  while (norm.size() > 1 && norm.back() == '/') norm.pop_back();
  return norm;
}

bool isPathWithin(const std::string& path, const std::string& parent) {
  if (path.empty() || parent.empty()) return false;
  if (path == parent) return true;
  if (parent == "/") return path.size() > 1 && path[0] == '/';
  return path.size() > parent.size() && path.compare(0, parent.size(), parent) == 0 &&
         path[parent.size()] == '/';
}

void grantRwWithProtectedSubtrees(int rulesetFd, const std::string& dirPath,
                                  const std::vector<std::string>& protectedPaths,
                                  std::uint64_t roAccess, std::uint64_t rwAccess,
                                  std::uint64_t handledFs, int depth = 0) {
  const std::string dir = normalizePath(dirPath);
  if (dir.empty() || depth > 8) return;

  // Never follow symlinks when granting RW subtrees.
  std::error_code ec;
  const auto st = std::filesystem::symlink_status(dir, ec);
  if (ec || !std::filesystem::exists(st) || std::filesystem::is_symlink(st)) return;

  for (const std::string& p : protectedPaths) {
    if (dir == p) {
      addPathRule(rulesetFd, dir, roAccess, handledFs, false);
      return;
    }
  }

  bool hasProtectedDescendant = false;
  if (std::filesystem::is_directory(st)) {
    for (const std::string& p : protectedPaths) {
      if (isPathWithin(p, dir)) {
        hasProtectedDescendant = true;
        break;
      }
    }
  }

  if (!hasProtectedDescendant) {
    addPathRule(rulesetFd, dir, rwAccess, handledFs, false);
    return;
  }

  addPathRule(rulesetFd, dir, roAccess, handledFs, false);
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec) break;
    std::error_code symEc;
    if (entry.is_symlink(symEc) || symEc) continue;
    grantRwWithProtectedSubtrees(rulesetFd, entry.path().string(), protectedPaths,
                                 roAccess, rwAccess, handledFs, depth + 1);
  }
}

bool isMultiThreadedProcess() {
  std::error_code ec;
  int count = 0;
  std::filesystem::directory_iterator it("/proc/self/task", ec);
  if (ec) return true; // Fail closed when thread count cannot be verified.
  for (const auto& entry : it) {
    (void)entry;
    if (++count > 1) return true;
  }
  return false;
}

std::string envOr(const char* name, const std::string& fallback) {
  if (const char* v = std::getenv(name); v && *v) return v;
  return fallback;
}

void ensureDirExists(const std::string& dir) {
  if (dir.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
}

bool isSafeAppName(const std::string& name) {
  if (name.empty() || name.size() > 32) return false;
  for (unsigned char c : name) {
    if (!std::isalnum(c) && c != '-' && c != '_') return false;
  }
  return true;
}

bool enforceRuleset(int rulesetFd, [[maybe_unused]] int abi, bool& tsyncUsedOut, std::string& errOut) {
  tsyncUsedOut = false;
  if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
    errOut = std::string("PR_SET_NO_NEW_PRIVS failed: ") + std::strerror(errno);
    return false;
  }

  const bool multiThreaded = isMultiThreadedProcess();
  std::uint32_t flags = 0;
#ifdef LANDLOCK_RESTRICT_SELF_TSYNC
  if (abi >= 8) {
    flags |= LANDLOCK_RESTRICT_SELF_TSYNC;
  }
#endif

  if (multiThreaded && flags == 0) {
    errOut = "landlock TSYNC required for multi-threaded process (kernel ABI < 8)";
    return false;
  }

  if (sysLandlockRestrictSelf(rulesetFd, flags) == 0) {
#ifdef LANDLOCK_RESTRICT_SELF_TSYNC
    tsyncUsedOut = (flags & LANDLOCK_RESTRICT_SELF_TSYNC) != 0;
#endif
    return true;
  }

  // Fallback without TSYNC ONLY for single-threaded processes (never leave sibling threads unrestricted).
  if (!multiThreaded && flags != 0 && errno == EINVAL) {
    if (sysLandlockRestrictSelf(rulesetFd, 0) == 0) {
      tsyncUsedOut = false;
      return true;
    }
  }
  errOut = std::string("landlock_restrict_self failed: ") + std::strerror(errno);
  return false;
}

#endif // __linux__ && __NR_landlock_create_ruleset

} // namespace

SandboxReport applyAppSandbox(const std::string& appName,
                              const std::vector<std::string>& extraReadPaths) {
  SandboxReport rep;

  if (const char* dis = std::getenv("LERP_DISABLE_SANDBOX"); dis && std::strcmp(dis, "1") == 0) {
    rep.profile = "disabled";
    rep.detail = "LERP_DISABLE_SANDBOX=1";
    return rep;
  }

  // `files` launches user terminals (which may invoke setuid `sudo`) and external
  // browsers/apps via GIO/QProcess; child processes inherit NO_NEW_PRIVS and Landlock,
  // so `files` stays unrestricted while untrusted image decoding runs in lerp-thumb-worker.
  if (appName == "files") {
    rep.profile = "unrestricted-launcher";
    rep.detail = "launcher app; untrusted thumbnails isolated in lerp-thumb-worker";
    return rep;
  }
  if (appName == "settings") {
    rep.profile = "unrestricted-system-settings";
    rep.detail = "system control panel (D-Bus/pkexec); wallpaper thumbnails isolated in lerp-thumb-worker";
    return rep;
  }
  if (appName == "capture") {
    rep.profile = "unrestricted-capture";
    rep.detail = "screen capture/recorder (grim/gsr/wf-recorder + user media writes)";
    return rep;
  }

  const bool isCalc = (appName == "calc");
  const bool isSysmon = (appName == "sysmon");
  const bool isReadOnlyViewer = (appName == "docs" || appName == "media" || appName == "view");
  const bool isFonts = (appName == "fonts");
  const bool isOfflineWorkspace =
      (appName == "edit" || appName == "archive" || appName == "chooser");

  if (!isCalc && !isSysmon && !isReadOnlyViewer && !isFonts && !isOfflineWorkspace) {
    rep.profile = "default-offline";
  } else if (isCalc) {
    rep.profile = "strict-calc";
  } else if (isSysmon) {
    rep.profile = "readonly-sysmon";
  } else if (isReadOnlyViewer) {
    rep.profile = "readonly-viewer";
  } else if (isFonts) {
    rep.profile = "font-manager";
  } else {
    rep.profile = "offline-workspace";
  }

  // Disable core dumps on untrusted file parsers & calculators.
  if (isCalc || isReadOnlyViewer || isFonts) {
    const rlimit coreLimit{0, 0};
    ::setrlimit(RLIMIT_CORE, &coreLimit);
  }

#if defined(__linux__) && defined(__NR_landlock_create_ruleset)
  const int abi = sysLandlockCreateRuleset(nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
  rep.landlockAbi = abi > 0 ? abi : 0;
  if (abi < 1) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = false;
    rep.detail = "no_new_privs only (Landlock unavailable)";
    return rep;
  }

  const std::uint64_t supFs = supportedFsMask(abi);
  const std::uint64_t supNet = supportedNetMask(abi);
  const std::uint64_t supScope = supportedScopeMask(abi);

  // Enforce Landlock FS rules on ALL sandboxed profiles (including offline-workspace and
  // default-offline) so Landlock ABI 1+ always blocks open() on $XDG_RUNTIME_DIR/lerp-admin/bus.token.
  const bool strictFs = (isCalc || isSysmon || isReadOnlyViewer || isFonts);

  LerpLandlockRulesetAttr attr{};
  attr.handled_access_fs = supFs;
  // Block all TCP bind/connect for local desktop utilities.
  attr.handled_access_net = supNet;
  // Block cross-domain signals & abstract Unix sockets (except sysmon which needs kill/nvidia-smi).
  attr.scoped = isSysmon ? 0 : supScope;

  const int rulesetFd = sysLandlockCreateRuleset(&attr, rulesetAttrSizeForAbi(abi), 0);
  if (rulesetFd < 0) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = false;
    rep.detail = std::string("landlock_create_ruleset failed: ") + std::strerror(errno);
    return rep;
  }

  {
    const std::string home = normalizePath(envOr("HOME", ""));
    const std::string runtimeDir = normalizePath(envOr("XDG_RUNTIME_DIR", "/run/user/" + std::to_string(::getuid())));
    std::string canonRuntimeDir = runtimeDir;
    if (!runtimeDir.empty()) {
      std::error_code rcEc;
      const auto c = std::filesystem::weakly_canonical(runtimeDir, rcEc);
      if (!rcEc && !c.empty()) canonRuntimeDir = normalizePath(c.string());
    }
    const auto pathContainsRuntimeDir = [&](const std::string& rawPath) {
      const std::string norm = normalizePath(rawPath);
      std::error_code pEc;
      const auto cp = std::filesystem::weakly_canonical(norm, pEc);
      const std::string canon = (!pEc && !cp.empty()) ? normalizePath(cp.string()) : "";
      return (!runtimeDir.empty() && isPathWithin(runtimeDir, norm)) ||
             (!canonRuntimeDir.empty() && isPathWithin(canonRuntimeDir, norm)) ||
             (!canon.empty() && !canonRuntimeDir.empty() && isPathWithin(canonRuntimeDir, canon));
    };
    std::vector<std::string> protectedRuntimePaths;
    if (!runtimeDir.empty()) protectedRuntimePaths.push_back(runtimeDir);
    if (!canonRuntimeDir.empty() && canonRuntimeDir != runtimeDir) {
      protectedRuntimePaths.push_back(canonRuntimeDir);
    }
    const std::string cacheDir = normalizePath(envOr("XDG_CACHE_HOME", home.empty() ? "/tmp" : (home + "/.cache")));
    const std::string configDir = normalizePath(envOr("XDG_CONFIG_HOME", home.empty() ? "" : (home + "/.config")));
    const std::string stateDir = normalizePath(envOr("XDG_STATE_HOME", home.empty() ? "" : (home + "/.local/state")));

    const std::uint64_t kRo = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    const std::uint64_t kRoExec = kRo | LANDLOCK_ACCESS_FS_EXECUTE;
    const std::uint64_t kRw = supFs & ~LANDLOCK_ACCESS_FS_EXECUTE;
    const std::uint64_t kRwNoDevIoctl = kRw
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
        & ~LANDLOCK_ACCESS_FS_IOCTL_DEV
#endif
        ;
    const std::uint64_t kRoUnix = kRo
#ifdef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
        | LANDLOCK_ACCESS_FS_RESOLVE_UNIX
#endif
        ;

    ensureDirExists(cacheDir);
    ensureDirExists(cacheDir + "/lerp");
    if (!configDir.empty()) {
      ensureDirExists(configDir);
      ensureDirExists(configDir + "/lerp");
    }
    if (!stateDir.empty()) {
      ensureDirExists(stateDir);
      ensureDirExists(stateDir + "/lerp");
    }

    for (const char* p : {"/usr", "/lib", "/lib64", "/bin", "/sbin"}) {
      addPathRule(rulesetFd, p, kRoExec, attr.handled_access_fs, true);
    }

    if (isCalc) {
      // Strict Calc: NO general $HOME read (~/.ssh, ~/Documents, etc. blocked with EACCES).
      for (const char* p : {"/etc", "/proc", "/sys", "/opt", "/var/cache"}) {
        addPathRule(rulesetFd, p, kRo, attr.handled_access_fs, true);
      }
      if (!home.empty()) {
        addPathRule(rulesetFd, home + "/.local", kRoExec, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.icons", kRo, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.themes", kRo, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.fonts", kRo, attr.handled_access_fs);
      }
      if (!configDir.empty()) {
        // Strict apps read derived $XDG_CACHE_HOME/lerp/theme.json (RO) and receive
        // live RO D-Bus pushes — never expose ~/.config/lerp/config.json or dconf.
        for (const char* sub : {
                 "/fontconfig", "/qt6ct", "/QtProject.conf", "/gtk-3.0", "/gtk-4.0",
                 "/kdeglobals", "/Trolltech.conf"}) {
          addPathRule(rulesetFd, configDir + sub, kRo, attr.handled_access_fs);
        }
      }
      for (const std::string& p : extraReadPaths) {
        if (pathContainsRuntimeDir(p)) {
          grantRwWithProtectedSubtrees(rulesetFd, p, protectedRuntimePaths,
                                       /*roAccess=*/0, kRo, attr.handled_access_fs);
        } else {
          addPathRule(rulesetFd, p, kRo, attr.handled_access_fs);
        }
      }
    } else if (strictFs) {
      // ReadOnlyViewer / SysMon / FontManager: read-only anywhere on disk (except
      // XDG_RUNTIME_DIR which is allowlisted explicitly below), ZERO writes outside
      // per-app cache/prefs and /dev/tmp.
      for (const char* p : {"/etc", "/proc", "/sys", "/opt", "/var", "/mnt", "/media"}) {
        addPathRule(rulesetFd, p, kRo, attr.handled_access_fs, true);
      }
      if (!home.empty()) {
        addPathRule(rulesetFd, home, kRo, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.local/bin", kRoExec, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.local/lib", kRoExec, attr.handled_access_fs);
      }
      for (const std::string& p : extraReadPaths) {
        if (pathContainsRuntimeDir(p)) {
          grantRwWithProtectedSubtrees(rulesetFd, p, protectedRuntimePaths,
                                       /*roAccess=*/0, kRo, attr.handled_access_fs);
        } else {
          addPathRule(rulesetFd, p, kRo, attr.handled_access_fs);
        }
      }
    } else {
      // OfflineWorkspace (`edit`, `archive`, `chooser`) / `default-offline`:
      // Full user workspace access under $HOME + removable media, while keeping
      // daemon-owned Lerp config/cache/state dirs strictly RO (except per-app prefs/cache)
      // and excluding $XDG_RUNTIME_DIR/lerp-admin (bus + 0600 capability token).
      for (const char* p : {"/etc", "/proc", "/sys", "/opt", "/var/cache"}) {
        addPathRule(rulesetFd, p, kRo, attr.handled_access_fs, true);
      }
      for (const char* p : {"/mnt", "/media", "/run/media"}) {
        addPathRule(rulesetFd, p, kRwNoDevIoctl, attr.handled_access_fs);
      }
      std::vector<std::string> protectedDirs;
      if (!configDir.empty()) protectedDirs.push_back(normalizePath(configDir + "/lerp"));
      if (!cacheDir.empty()) protectedDirs.push_back(normalizePath(cacheDir + "/lerp"));
      if (!stateDir.empty()) protectedDirs.push_back(normalizePath(stateDir + "/lerp"));
      if (!home.empty()) {
        protectedDirs.push_back(normalizePath(home + "/.local/bin"));
        protectedDirs.push_back(normalizePath(home + "/.local/lib"));
        grantRwWithProtectedSubtrees(rulesetFd, home, protectedDirs, kRo, kRwNoDevIoctl,
                                     attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.local/bin", kRoExec, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.local/lib", kRoExec, attr.handled_access_fs);
      }
      // Handle custom XDG_CONFIG_HOME / XDG_STATE_HOME outside $HOME identically.
      if (!configDir.empty() && (home.empty() || !isPathWithin(configDir, home))) {
        grantRwWithProtectedSubtrees(rulesetFd, configDir, protectedDirs, kRo, kRwNoDevIoctl,
                                     attr.handled_access_fs);
      }
      if (!stateDir.empty() && (home.empty() || !isPathWithin(stateDir, home))) {
        grantRwWithProtectedSubtrees(rulesetFd, stateDir, protectedDirs, kRo, kRwNoDevIoctl,
                                     attr.handled_access_fs);
      }
    }

    // GPU/DRI/NVIDIA/shm devices require IOCTL_DEV + RW on /dev.
    addPathRule(rulesetFd, "/dev", kRw, attr.handled_access_fs);
    // Defense-in-depth: allowlist ONLY session display/audio/bus entries inside XDG_RUNTIME_DIR,
    // explicitly excluding Lerp pool, worker, and privileged settings admin sockets/tokens
    // (lerpkit-pool, lerp-admin, lerpd.sock, lerpd-workers).
    if (!runtimeDir.empty()) {
      std::error_code ec;
      for (const auto& entry : std::filesystem::directory_iterator(runtimeDir, ec)) {
        std::error_code symEc;
        if (entry.is_symlink(symEc) || symEc) continue;
        const std::string name = entry.path().filename().string();
        if (name.rfind("wayland-", 0) == 0 || name == "bus" ||
            name.rfind("pipewire-", 0) == 0 || name == "pulse" ||
            name.rfind("at-spi", 0) == 0) {
          addPathRule(rulesetFd, entry.path().string(), kRwNoDevIoctl, attr.handled_access_fs);
        }
      }
    }
    for (const char* tmpRoot : {"/tmp", "/var/tmp"}) {
      if (pathContainsRuntimeDir(tmpRoot)) {
        // Protect XDG_RUNTIME_DIR (including lerp-admin/bus.token) with zero access
        // on the tmp root and runtimeDir subtree; only sibling entries get RW.
        grantRwWithProtectedSubtrees(rulesetFd, tmpRoot, protectedRuntimePaths,
                                     /*roAccess=*/0, kRwNoDevIoctl,
                                     attr.handled_access_fs);
      } else {
        addPathRule(rulesetFd, tmpRoot, kRwNoDevIoctl, attr.handled_access_fs);
      }
    }

    // Keep daemon-owned $XDG_CACHE_HOME/lerp/ (including theme.json) read-only for
    // sandboxed apps while allowing GPU/font caches and per-app cache directories.
    static constexpr const char* kShaderCacheSubdirs[] = {
        "/fontconfig", "/mesa_shader_cache", "/mesa_shader_cache_db",
        "/radv_builtin_shaders", "/nvidia", "/thumbnails"};
    if (isCalc) {
      addPathRule(rulesetFd, cacheDir + "/lerp", kRo, attr.handled_access_fs);
      for (const char* sub : kShaderCacheSubdirs) {
        ensureDirExists(cacheDir + sub);
        addPathRule(rulesetFd, cacheDir + sub, kRwNoDevIoctl, attr.handled_access_fs);
      }
    } else if (strictFs || (!cacheDir.empty() && (home.empty() || !isPathWithin(cacheDir, home)))) {
      for (const char* sub : kShaderCacheSubdirs) {
        ensureDirExists(cacheDir + sub);
      }
      grantRwWithProtectedSubtrees(rulesetFd, cacheDir, {normalizePath(cacheDir + "/lerp")},
                                   kRo, kRwNoDevIoctl, attr.handled_access_fs);
    }
    const bool safeName = isSafeAppName(appName);
    if (!cacheDir.empty() && safeName) {
      const std::string appCacheDir = cacheDir + "/lerp/apps/" + appName;
      ensureDirExists(appCacheDir);
      addPathRule(rulesetFd, appCacheDir, kRwNoDevIoctl, attr.handled_access_fs);
    }

    addPathRule(rulesetFd, "/run/dbus", kRoUnix, attr.handled_access_fs);
    addPathRule(rulesetFd, "/run/systemd/journal", kRoUnix, attr.handled_access_fs);
    // Allow glibc pthread_setname_np() to write /proc/self/task/<tid>/comm for this process only.
    addPathRule(rulesetFd, "/proc/self/task",
                LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_DIR,
                attr.handled_access_fs);

    if (isFonts && !home.empty()) {
      const std::string userFonts = home + "/.local/share/fonts";
      ensureDirExists(userFonts);
      addPathRule(rulesetFd, userFonts, kRwNoDevIoctl, attr.handled_access_fs);
      addPathRule(rulesetFd, home + "/.fonts", kRwNoDevIoctl, attr.handled_access_fs);
    }
    if (appName == "view" && !home.empty()) {
      const std::string photosData = home + "/.local/share/lerp/photos";
      ensureDirExists(photosData);
      addPathRule(rulesetFd, photosData, kRwNoDevIoctl, attr.handled_access_fs);
    }
    // Grant every sandboxed app Landlock RW strictly to its own per-app prefs directory
    // ($XDG_CONFIG_HOME/lerp/apps/<appName>/), keeping desktop configs strictly read-only.
    if (!configDir.empty() && safeName) {
      const std::string appPrefsDir = configDir + "/lerp/apps/" + appName;
      ensureDirExists(appPrefsDir);
      addPathRule(rulesetFd, appPrefsDir, kRwNoDevIoctl, attr.handled_access_fs);
    }
  }

  std::string err;
  bool tsyncUsed = false;
  if (enforceRuleset(rulesetFd, abi, tsyncUsed, err)) {
    rep.applied = true;
    rep.landlockActive = true;
    rep.tsyncUsed = tsyncUsed;
    rep.detail = "landlock abi=" + std::to_string(abi) + (tsyncUsed ? " tsync=1" : " tsync=0");
  } else {
    rep.applied = false;
    rep.landlockActive = false;
    rep.detail = err;
  }
  ::close(rulesetFd);
  return rep;
#else
  ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  rep.applied = false;
  rep.detail = "no_new_privs only (non-Linux or missing landlock headers)";
  return rep;
#endif
}

SandboxReport applyThumbWorkerSandbox(const std::string& sourcePath,
                                      const std::string& canonicalSourcePath,
                                      const std::string& thumbCacheDir) {
  SandboxReport rep;
  rep.profile = "thumb-worker";

  if (const char* dis = std::getenv("LERP_DISABLE_SANDBOX"); dis && std::strcmp(dis, "1") == 0) {
    rep.detail = "LERP_DISABLE_SANDBOX=1";
    return rep;
  }

#if defined(__linux__) && defined(__NR_landlock_create_ruleset)
  const int abi = sysLandlockCreateRuleset(nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
  rep.landlockAbi = abi > 0 ? abi : 0;
  if (abi < 1) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = false;
    rep.detail = "no_new_privs only (Landlock unavailable)";
    return rep;
  }

  const std::uint64_t supFs = supportedFsMask(abi);
  LerpLandlockRulesetAttr attr{};
  attr.handled_access_fs = supFs;
  attr.handled_access_net = supportedNetMask(abi);
  attr.scoped = supportedScopeMask(abi);

  const int rulesetFd = sysLandlockCreateRuleset(&attr, rulesetAttrSizeForAbi(abi), 0);
  if (rulesetFd < 0) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = false;
    rep.detail = std::string("landlock_create_ruleset failed: ") + std::strerror(errno);
    return rep;
  }

  const std::uint64_t kRo = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
  const std::uint64_t kRoExec = kRo | LANDLOCK_ACCESS_FS_EXECUTE;
  const std::uint64_t kRwNoExec = supFs & ~LANDLOCK_ACCESS_FS_EXECUTE;

  for (const char* p : {"/usr", "/lib", "/lib64"}) {
    addPathRule(rulesetFd, p, kRoExec, attr.handled_access_fs, true);
  }
  for (const char* p : {"/etc", "/proc", "/sys", "/var/cache/fontconfig"}) {
    addPathRule(rulesetFd, p, kRo, attr.handled_access_fs, true);
  }
  addPathRule(rulesetFd, "/dev/null", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE, attr.handled_access_fs);
  addPathRule(rulesetFd, "/dev/urandom", LANDLOCK_ACCESS_FS_READ_FILE, attr.handled_access_fs);
  addPathRule(rulesetFd, "/dev/zero", LANDLOCK_ACCESS_FS_READ_FILE, attr.handled_access_fs);
  const std::string home = envOr("HOME", "");
  if (!home.empty()) {
    addPathRule(rulesetFd, home + "/.local", kRoExec, attr.handled_access_fs);
    addPathRule(rulesetFd, home + "/.fonts", kRo, attr.handled_access_fs);
    addPathRule(rulesetFd, home + "/.cache/fontconfig", kRo, attr.handled_access_fs);
    addPathRule(rulesetFd, home + "/.config/fontconfig", kRo, attr.handled_access_fs);
  }

  // Grant read access ONLY to the exact single source image file (never the rest of $HOME!).
  addPathRule(rulesetFd, sourcePath, LANDLOCK_ACCESS_FS_READ_FILE, attr.handled_access_fs);
  if (!canonicalSourcePath.empty() && canonicalSourcePath != sourcePath) {
    addPathRule(rulesetFd, canonicalSourcePath, LANDLOCK_ACCESS_FS_READ_FILE, attr.handled_access_fs);
  }

  // Grant write access ONLY to thumbnail cache + /tmp.
  ensureDirExists(thumbCacheDir);
  addPathRule(rulesetFd, thumbCacheDir, kRwNoExec, attr.handled_access_fs);
  addPathRule(rulesetFd, "/tmp", kRwNoExec, attr.handled_access_fs);

  std::string err;
  bool tsyncUsed = false;
  if (enforceRuleset(rulesetFd, abi, tsyncUsed, err)) {
    rep.applied = true;
    rep.landlockActive = true;
    rep.tsyncUsed = tsyncUsed;
    rep.detail = "landlock abi=" + std::to_string(abi);
  } else {
    rep.applied = false;
    rep.landlockActive = false;
    rep.detail = err;
  }
  ::close(rulesetFd);
  return rep;
#else
  ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  rep.applied = false;
  return rep;
#endif
}

} // namespace lerp::kit::runtime
