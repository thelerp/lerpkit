#pragma once

#include "lerp/kit/ShellSurface.hpp"

class QScreen;
class QWindow;

namespace lerp::kit::runtime {

bool acquireSessionLock(const SessionLockCallbacks& callbacks);
bool isSessionLockActive();
bool isSessionLocked();
bool configureSessionLockSurface(QWindow* window, QScreen* screen);
bool unlockSessionLock();

} // namespace lerp::kit::runtime
