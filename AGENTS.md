# LerpKit Library Guidelines

- Follow `.agents/skills/lerpkit-ui/SKILL.md` and `docs/UI_GUIDE.md`.
- Keep all public headers (`include/lerp/kit/*.hpp`) free of `QtQuick/private` includes.
- Maintain 100% pure C++23, HiDPI `1.5×` physical-pixel snapping, and `isVisible() && window() != nullptr` guards on all `MotionAndShadow` animations so headless `ctest` (`QT_QPA_PLATFORM=offscreen`) never crashes.
- Always run `./install.sh` (or `cmake --build build && ctest && cmake --install build --prefix "$HOME/.local"`) and restart `lerpkit-pool.service` after library changes.
