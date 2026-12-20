#pragma once

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <unistd.h>

namespace lerp::kit::ipc {

inline std::string runtimeDir() {
  if (const char* rt = std::getenv("XDG_RUNTIME_DIR"); rt && *rt) {
    return rt;
  }
  return "/run/user/" + std::to_string(::getuid());
}

inline std::string poolSocketPath() {
  if (const char* env = std::getenv("LERPKIT_POOL_SOCKET"); env && *env) {
    return env;
  }
  return runtimeDir() + "/lerpkit-pool/pool.sock";
}

inline bool isValidAppName(std::string_view s) {
  if (s.empty() || s.size() > 32) return false;
  for (unsigned char c : s) {
    if (!std::isalnum(c) && c != '-' && c != '_') return false;
  }
  return true;
}

inline bool sendAll(int fd, std::string_view s) {
  std::size_t off = 0;
  while (off < s.size()) {
    const ssize_t n = ::send(fd, s.data() + off, s.size() - off, MSG_NOSIGNAL);
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (n == 0) return false;
    off += static_cast<std::size_t>(n);
  }
  return true;
}

inline std::string recvLine(int fd, std::size_t maxLen = 4096) {
  std::string out;
  out.reserve(std::min<std::size_t>(maxLen, 256));
  char ch = 0;
  while (out.size() < maxLen) {
    const ssize_t n = ::recv(fd, &ch, 1, 0);
    if (n < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (n == 0 || ch == '\n') break;
    if (ch != '\r') out.push_back(ch);
  }
  return out;
}

} // namespace lerp::kit::ipc
