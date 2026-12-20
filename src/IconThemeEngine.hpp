#pragma once

#include "lerp/kit/LerpKit.hpp"

#include <QColor>
#include <QImage>

namespace lerp::kit::detail {

// Resolves IconId from the active FreeDesktop icon pack (following index.theme Inherits=),
// rasterizing and tinting monochrome symbolic icons to `color`.
// Returns a null QImage only when the active pack (and its inherited themes) has no match,
// allowing Icon to fall back cleanly to its built-in Lucide vector path.
QImage renderThemedIcon(IconId id, int physPx, const QColor& color);

} // namespace lerp::kit::detail
