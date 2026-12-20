#pragma once

#include <QSize>
#include <QString>

class QWindow;

namespace lerpos::runtime {

struct LayerShellParams {
  bool enabled = false;
  QString layerNamespace;
  QString screenName;
  int layer = 3;      // 0=Background, 1=Bottom, 2=Top, 3=Overlay
  bool anchorTop = true;
  bool anchorBottom = true;
  bool anchorLeft = true;
  bool anchorRight = true;
  int exclusiveZone = -1;
  int marginTop = 0;
  int marginBottom = 0;
  int marginLeft = 0;
  int marginRight = 0;
  int keyboard = 1;   // 0=None, 1=Exclusive, 2=OnDemand
  QSize explicitSize;
};

// Attaches or updates a native Wayland zwlr_layer_shell_v1 surface on a QWindow.
// Safe no-op on non-Wayland platforms (e.g. offscreen tests).
bool applyLayerShell(QWindow* window, const LayerShellParams& cfg);

} // namespace lerpos::runtime
