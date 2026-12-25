#pragma once

#include <string>
#include <vector>

namespace lerp::kit::runtime {

struct SandboxReport {
  bool applied = false;
  bool landlockActive = false;
  bool tsyncUsed = false;
  int landlockAbi = 0;
  std::string profile;
  std::string detail;

  [[nodiscard]] bool isUnrestrictedProfile() const noexcept {
    return profile == "disabled" || profile == "unrestricted-launcher" ||
           profile == "unrestricted-system-settings" ||
           profile == "unrestricted-capture";
  }
};

// Applies per-app process sandboxing (PR_SET_NO_NEW_PRIVS + Linux Landlock FS/NET/SCOPE + TSYNC).
// Safe to call after threads (RenderThread/Wayland/DBus) are already running when ABI >= 8 (TSYNC).
// Set LERP_DISABLE_SANDBOX=1 to disable for debugging.
SandboxReport applyAppSandbox(const std::string& appName,
                              const std::vector<std::string>& extraReadPaths = {});

// Applies strict least-privilege sandboxing for lerp-thumb-worker:
// read-only system libs + ONLY the single target image file, write-only thumbnail cache + /tmp,
// zero TCP network, zero cross-domain signals or abstract Unix sockets.
SandboxReport applyThumbWorkerSandbox(const std::string& sourcePath,
                                      const std::string& canonicalSourcePath,
                                      const std::string& thumbCacheDir);

} // namespace lerp::kit::runtime
