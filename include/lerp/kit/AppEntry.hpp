#pragma once

#include "lerp/kit/LerpKit.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QString>

// Dual-mode entry point for pure C++23 LerpKit apps:
//  - Built with -DLERPKIT_PLUGIN -> exports `lerpkit_create_window(int argc, char* argv[])`
//    for zero-QQmlEngine pre-warmed execution inside `lerpkit-worker`.
//  - Built standalone -> tries `lerpkit-pool` first (~31 ms isolated launch), falling back
//    transparently to standalone execution anywhere on Linux (or when `--standalone` is passed).
#ifdef LERPKIT_PLUGIN
#define LERPKIT_APP_ENTRY(APP_NAME_LIT, APP_ID_LIT, TITLE_LIT, CTRL_TYPE)             \
  extern "C" lerp::kit::Window* lerpkit_create_window(int argc, char* argv[]) {     \
    auto* ctrl = new CTRL_TYPE(argc, argv, /*pluginMode=*/true);                         \
    return ctrl->window();                                                               \
  }
#else
#define LERPKIT_APP_ENTRY(APP_NAME_LIT, APP_ID_LIT, TITLE_LIT, CTRL_TYPE)             \
  int main(int argc, char* argv[]) {                                                     \
    if (lerp::kit::tryLaunchViaPool(APP_NAME_LIT, argc, argv)) {                       \
      return 0;                                                                          \
    }                                                                                    \
    lerp::kit::configureProcessDefaults();                                             \
    QCoreApplication::setApplicationName(QStringLiteral(TITLE_LIT));                     \
    QCoreApplication::setOrganizationName(QStringLiteral("Lerp"));                       \
    QGuiApplication::setDesktopFileName(QStringLiteral(APP_ID_LIT));                     \
    QGuiApplication app(argc, argv);                                                     \
    lerp::kit::installAndPrewarmSharedRhi();                                             \
    CTRL_TYPE ctrl(argc, argv, /*pluginMode=*/false);                                    \
    ctrl.window()->show();                                                               \
    return app.exec();                                                                   \
  }
#endif
