# LerpKit

Pure C++23 Wayland desktop UI toolkit and pre-warmed sandboxed standby pool runtime for the Lerp desktop.

- **Direct C++23 QtQuick Scene Graph:** GPU-atlased Lucide vector icons (without `Qt6::Svg`), coalesced flexbox layout, recycled `VirtualList` & `VirtualGrid`, semantic design tokens (`lerp::kit::Tokens`), and live theme/font syncing without `QQmlEngine` or V4 JS.
- **Process-Isolated Standby Pool:** `lerpkit-pool` + `lerpkit-worker` keep a single pre-warmed `SharedRhiRenderLoop` worker ready so desktop apps launch in ~35-75 ms with Linux process isolation, Landlock TSYNC sandboxing, and per-app `app.slice` scopes.
- **CMake SDK (`find_package(LerpKit REQUIRED)`):** Exports `Lerp::Kit` and `lerpkit_add_app(...)` for standalone Lerp desktop applications.

## Documentation

- **UI Design & Engineering Guide:** [`docs/UI_GUIDE.md`](./docs/UI_GUIDE.md)

## Build & Install

```bash
./install.sh
ctest --test-dir build --output-on-failure
```
