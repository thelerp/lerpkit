#pragma once

namespace lerp::kit::runtime {

// Public-header facade over SharedRenderLoop (keeps qsgrenderloop_p.h isolated in lerpkit-qt-shim).
void installSharedRenderLoopShim(bool shareRenderContext = true, bool prewarm = false);
void scheduleMemoryTrim(int delayMs = 2500);

} // namespace lerp::kit::runtime
