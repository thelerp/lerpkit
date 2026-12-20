#include "Sandbox.hpp"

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

namespace lerpos::runtime {

namespace {

#if defined(__linux__) && defined(__NR_landlock_create_ruleset)

int sysLandlockCreateRuleset(const landlock_ruleset_attr* attr, std::size_t size, std::uint32_t flags) {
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

std::uint64_t supportedFsMask(int abi) {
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

std::uint64_t supportedNetMask(int abi) {
  std::uint64_t m = 0;
#if defined(LANDLOCK_ACCESS_NET_BIND_TCP) && defined(LANDLOCK_ACCESS_NET_CONNECT_TCP)
  if (abi >= 4) {
    m |= LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
  }
#endif
  return m;
}

std::uint64_t supportedScopeMask(int abi) {
  std::uint64_t m = 0;
#if defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET) && defined(LANDLOCK_SCOPE_SIGNAL)
  if (abi >= 6) {
    m |= LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
  }
#endif
  return m;
}

void addPathRule(int rulesetFd, const std::string& path, std::uint64_t access, std::uint64_t handledFs) {
  if (path.empty() || handledFs == 0) return;
  const int fd = ::open(path.c_str(), O_PATH | O_CLOEXEC);
  if (fd < 0) return;

  struct stat st{};
  if (::fstat(fd, &st) == 0) {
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

std::string envOr(const char* name, const std::string& fallback) {
  if (const char* v = std::getenv(name); v && *v) return v;
  return fallback;
}

void ensureDirExists(const std::string& dir) {
  if (dir.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
}

bool enforceRuleset(int rulesetFd, int abi, bool& tsyncUsedOut, std::string& errOut) {
  tsyncUsedOut = false;
  if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
    errOut = std::string("PR_SET_NO_NEW_PRIVS failed: ") + std::strerror(errno);
    return false;
  }

  std::uint32_t flags = 0;
#ifdef LANDLOCK_RESTRICT_SELF_TSYNC
  if (abi >= 8) {
    flags |= LANDLOCK_RESTRICT_SELF_TSYNC;
  }
#endif

  if (sysLandlockRestrictSelf(rulesetFd, flags) == 0) {
#ifdef LANDLOCK_RESTRICT_SELF_TSYNC
    tsyncUsedOut = (flags & LANDLOCK_RESTRICT_SELF_TSYNC) != 0;
#endif
    return true;
  }

  // Fallback without TSYNC on kernels that report ABI >= 8 without TSYNC support.
  if (flags != 0 && errno == EINVAL) {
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
    rep.applied = true;
    rep.detail = "no_new_privs only (Landlock unavailable)";
    return rep;
  }

  const std::uint64_t supFs = supportedFsMask(abi);
  const std::uint64_t supNet = supportedNetMask(abi);
  const std::uint64_t supScope = supportedScopeMask(abi);

  const bool restrictFs = (isCalc || isSysmon || isReadOnlyViewer || isFonts);

  landlock_ruleset_attr attr{};
  attr.handled_access_fs = restrictFs ? supFs : 0;
  // Block all TCP bind/connect for local desktop utilities.
  attr.handled_access_net = supNet;
  // Block cross-domain signals & abstract Unix sockets (except sysmon which needs kill/nvidia-smi).
  attr.scoped = isSysmon ? 0 : supScope;

  // If kernel ABI is too old to handle anything in this profile, still apply NO_NEW_PRIVS.
  if (attr.handled_access_fs == 0 && attr.handled_access_net == 0 && attr.scoped == 0) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = true;
    rep.detail = "no_new_privs only (ABI too old for net/scope)";
    return rep;
  }

  const int rulesetFd = sysLandlockCreateRuleset(&attr, sizeof(attr), 0);
  if (rulesetFd < 0) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = true;
    rep.detail = std::string("landlock_create_ruleset failed: ") + std::strerror(errno);
    return rep;
  }

  if (restrictFs) {
    const std::string home = envOr("HOME", "");
    const std::string runtimeDir = envOr("XDG_RUNTIME_DIR", "/run/user/" + std::to_string(::getuid()));
    const std::string cacheDir = envOr("XDG_CACHE_HOME", home.empty() ? "/tmp" : (home + "/.cache"));
    const std::string configDir = envOr("XDG_CONFIG_HOME", home.empty() ? "" : (home + "/.config"));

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

    if (isCalc) {
      // Strict Calc: NO general $HOME read (~/.ssh, ~/Documents, etc. blocked with EACCES).
      for (const char* p : {"/usr", "/lib", "/lib64", "/bin", "/sbin"}) {
        addPathRule(rulesetFd, p, kRoExec, attr.handled_access_fs);
      }
      for (const char* p : {"/etc", "/proc", "/sys", "/opt", "/var/cache"}) {
        addPathRule(rulesetFd, p, kRo, attr.handled_access_fs);
      }
      if (!home.empty()) {
        addPathRule(rulesetFd, home + "/.local", kRoExec, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.icons", kRo, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.themes", kRo, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.fonts", kRo, attr.handled_access_fs);
      }
      if (!configDir.empty()) {
        for (const char* sub : {
                 "/fontconfig", "/qt6ct", "/QtProject.conf", "/gtk-3.0", "/gtk-4.0",
                 "/dconf", "/kdeglobals", "/Trolltech.conf", "/lerp"}) {
          addPathRule(rulesetFd, configDir + sub, kRo, attr.handled_access_fs);
        }
      }
      for (const std::string& p : extraReadPaths) {
        addPathRule(rulesetFd, p, kRo, attr.handled_access_fs);
      }
    } else {
      // ReadOnlyViewer / SysMon / FontManager: read-only anywhere on disk (to view any
      // user document/image/media or read /proc + /sys), ZERO writes outside runtime/cache/dev.
      addPathRule(rulesetFd, "/", kRo, attr.handled_access_fs);
      for (const char* p : {"/usr", "/lib", "/lib64", "/bin", "/sbin"}) {
        addPathRule(rulesetFd, p, kRoExec, attr.handled_access_fs);
      }
      if (!home.empty()) {
        addPathRule(rulesetFd, home + "/.local/bin", kRoExec, attr.handled_access_fs);
        addPathRule(rulesetFd, home + "/.local/lib", kRoExec, attr.handled_access_fs);
      }
    }

    // GPU/DRI/NVIDIA/shm devices require IOCTL_DEV + RW on /dev.
    addPathRule(rulesetFd, "/dev", kRw, attr.handled_access_fs);
    // Defense-in-depth: allowlist ONLY session display/audio/bus entries inside XDG_RUNTIME_DIR,
    // explicitly excluding Lerp pool & worker sockets (lerpkit-pool, lerpd.sock, lerpd-workers).
    if (!runtimeDir.empty()) {
      std::error_code ec;
      for (const auto& entry : std::filesystem::directory_iterator(runtimeDir, ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("wayland-", 0) == 0 || name == "bus" ||
            name.rfind("pipewire-", 0) == 0 || name == "pulse" ||
            name == "dconf" || name.rfind("at-spi", 0) == 0) {
          addPathRule(rulesetFd, entry.path().string(), kRwNoDevIoctl, attr.handled_access_fs);
        }
      }
    }
    addPathRule(rulesetFd, "/tmp", kRwNoDevIoctl, attr.handled_access_fs);
    addPathRule(rulesetFd, "/var/tmp", kRwNoDevIoctl, attr.handled_access_fs);
    addPathRule(rulesetFd, cacheDir, kRwNoDevIoctl, attr.handled_access_fs);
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
  }

  std::string err;
  bool tsyncUsed = false;
  if (enforceRuleset(rulesetFd, abi, tsyncUsed, err)) {
    rep.applied = true;
    rep.landlockActive = true;
    rep.tsyncUsed = tsyncUsed;
    rep.detail = "landlock abi=" + std::to_string(abi) + (tsyncUsed ? " tsync=1" : " tsync=0");
  } else {
    rep.applied = true;
    rep.detail = err;
  }
  ::close(rulesetFd);
  return rep;
#else
  ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  rep.applied = true;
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
    rep.applied = true;
    rep.detail = "no_new_privs only";
    return rep;
  }

  const std::uint64_t supFs = supportedFsMask(abi);
  landlock_ruleset_attr attr{};
  attr.handled_access_fs = supFs;
  attr.handled_access_net = supportedNetMask(abi);
  attr.scoped = supportedScopeMask(abi);

  const int rulesetFd = sysLandlockCreateRuleset(&attr, sizeof(attr), 0);
  if (rulesetFd < 0) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    rep.applied = true;
    rep.detail = std::string("landlock_create_ruleset failed: ") + std::strerror(errno);
    return rep;
  }

  const std::uint64_t kRo = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
  const std::uint64_t kRoExec = kRo | LANDLOCK_ACCESS_FS_EXECUTE;
  const std::uint64_t kRwNoExec = supFs & ~LANDLOCK_ACCESS_FS_EXECUTE;

  for (const char* p : {"/usr", "/lib", "/lib64"}) {
    addPathRule(rulesetFd, p, kRoExec, attr.handled_access_fs);
  }
  for (const char* p : {"/etc", "/proc", "/sys", "/var/cache/fontconfig"}) {
    addPathRule(rulesetFd, p, kRo, attr.handled_access_fs);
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
    rep.applied = true;
    rep.detail = err;
  }
  ::close(rulesetFd);
  return rep;
#else
  ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  rep.applied = true;
  return rep;
#endif
}

} // namespace lerpos::runtime
