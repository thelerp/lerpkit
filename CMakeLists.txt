cmake_minimum_required(VERSION 3.22)
project(LerpKit VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
set(CMAKE_INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib:${CMAKE_INSTALL_PREFIX}/lib")

include(CMakePackageConfigHelpers)

option(LERPKIT_BUILD_SHOWCASE "Build LerpKit UI showcase example" OFF)
option(LERPKIT_BUILD_TESTS "Build LerpKit kernel sandbox test suite" ON)

find_package(Qt6 REQUIRED COMPONENTS Core CorePrivate Gui GuiPrivate Quick QuickPrivate Network DBus)
find_package(Qt6 QUIET COMPONENTS WaylandClient WaylandClientPrivate)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(LERP_THUMB_FFMPEG QUIET IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
  pkg_check_modules(LERP_THUMB_POPPLER QUIET IMPORTED_TARGET poppler-qt6)
  pkg_check_modules(LERP_WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
endif()

find_program(QT6_QSB qsb HINTS /usr/lib/qt6/bin /usr/lib64/qt6/bin REQUIRED)
find_program(LERP_WAYLAND_SCANNER wayland-scanner)
find_program(LERP_QT_WAYLAND_SCANNER qtwaylandscanner HINTS /usr/lib/qt6/libexec /usr/libexec/qt6 /usr/bin)

set(LERPKIT_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime")
set(LUCIDE_JS "${CMAKE_CURRENT_SOURCE_DIR}/assets/LucidePaths.js")

# Generate Lucide vector icon opcode table
set(GEN_ICON_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/include/lerp/kit")
set(GEN_ICON_HDR "${GEN_ICON_DIR}/LucideIcons.hpp")
set(GEN_ICON_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/LucideIcons.cpp")
file(MAKE_DIRECTORY "${GEN_ICON_DIR}")

add_custom_command(
  OUTPUT "${GEN_ICON_HDR}" "${GEN_ICON_CPP}"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tools/lucide-gen.py"
          "${LUCIDE_JS}"
          --out-header "${GEN_ICON_HDR}"
          --out-impl "${GEN_ICON_CPP}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/lucide-gen.py" "${LUCIDE_JS}"
  COMMENT "lucide-gen: compiling LucidePaths.js -> 4-opcode C++ vector table"
)

# 0b. Precompile Liquid Glass GLSL 440 shaders -> embedded QSB header
set(GEN_LIQUID_SHADER_HDR "${CMAKE_CURRENT_BINARY_DIR}/generated/LiquidGlassShaders.hpp")
add_custom_command(
  OUTPUT "${GEN_LIQUID_SHADER_HDR}"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tools/qsb-embed.py"
          --qsb "${QT6_QSB}"
          --vert "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/liquid_glass.vert"
          --frag "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/liquid_glass.frag"
          --out "${GEN_LIQUID_SHADER_HDR}"
  DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/qsb-embed.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/liquid_glass.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/liquid_glass.frag"
  COMMENT "qsb-embed: compiling Liquid Glass RHI shaders -> LiquidGlassShaders.hpp"
)

# 0c. Generate Wayland wlr-layer-shell client protocol (for fullscreen overlays)
set(LERP_LAYER_SHELL_SOURCES "")
set(LERP_HAS_LAYER_SHELL_SUPPORT OFF)
if(TARGET Qt6::WaylandClient AND TARGET Qt6::WaylandClientPrivate AND TARGET PkgConfig::LERP_WAYLAND_CLIENT
   AND LERP_WAYLAND_SCANNER AND LERP_QT_WAYLAND_SCANNER)
  set(GEN_WL_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/wayland")
  file(MAKE_DIRECTORY "${GEN_WL_DIR}")

  foreach(_wl_proto IN ITEMS xdg-shell wlr-layer-shell-unstable-v1)
    set(_wl_xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/${_wl_proto}.xml")
    set(_wl_c_hdr "${GEN_WL_DIR}/wayland-${_wl_proto}-client-protocol.h")
    set(_wl_c_src "${GEN_WL_DIR}/wayland-${_wl_proto}-protocol.c")
    add_custom_command(
      OUTPUT "${_wl_c_hdr}"
      COMMAND "${LERP_WAYLAND_SCANNER}" client-header "${_wl_xml}" "${_wl_c_hdr}"
      DEPENDS "${_wl_xml}"
      COMMENT "wayland-scanner: generating client-header for ${_wl_proto}"
    )
    add_custom_command(
      OUTPUT "${_wl_c_src}"
      COMMAND "${LERP_WAYLAND_SCANNER}" private-code "${_wl_xml}" "${_wl_c_src}"
      DEPENDS "${_wl_xml}"
      COMMENT "wayland-scanner: generating private-code for ${_wl_proto}"
    )
    list(APPEND LERP_LAYER_SHELL_SOURCES "${_wl_c_hdr}" "${_wl_c_src}")
  endforeach()

  set(_ls_xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml")
  set(_ls_qhdr "${GEN_WL_DIR}/qwayland-wlr-layer-shell-unstable-v1.h")
  set(_ls_qsrc "${GEN_WL_DIR}/qwayland-wlr-layer-shell-unstable-v1.cpp")
  add_custom_command(
    OUTPUT "${_ls_qhdr}"
    COMMAND "${LERP_QT_WAYLAND_SCANNER}" client-header "${_ls_xml}" > "${_ls_qhdr}"
    DEPENDS "${_ls_xml}" "${GEN_WL_DIR}/wayland-wlr-layer-shell-unstable-v1-client-protocol.h" "${GEN_WL_DIR}/wayland-xdg-shell-client-protocol.h"
    COMMENT "qtwaylandscanner: generating C++ header for wlr-layer-shell-unstable-v1"
  )
  add_custom_command(
    OUTPUT "${_ls_qsrc}"
    COMMAND "${LERP_QT_WAYLAND_SCANNER}" client-code "${_ls_xml}" > "${_ls_qsrc}"
    DEPENDS "${_ls_xml}" "${_ls_qhdr}"
    COMMENT "qtwaylandscanner: generating C++ code for wlr-layer-shell-unstable-v1"
  )
  list(APPEND LERP_LAYER_SHELL_SOURCES "${_ls_qhdr}" "${_ls_qsrc}")
  set(LERP_HAS_LAYER_SHELL_SUPPORT ON)
endif()

# 1. liblerpkit.so: Pure C++23 Desktop UI Toolkit & SharedRhi Foundation
add_library(lerpkit SHARED
  include/lerp/kit/LerpKit.hpp
  include/lerp/kit/LiquidGlass.hpp
  include/lerp/kit/Components.hpp
  include/lerp/kit/Widgets.hpp
  include/lerp/kit/AppEntry.hpp
  include/lerp/kit/AppSettings.hpp
  "${GEN_ICON_HDR}"
  "${GEN_ICON_CPP}"
  "${GEN_LIQUID_SHADER_HDR}"
  ${LERP_LAYER_SHELL_SOURCES}
  src/AppSettings.cpp
  src/Theme.cpp
  src/Primitives.cpp
  src/FlexItem.cpp
  src/CoreControls.cpp
  src/Scrolling.cpp
  src/Window.cpp
  src/WindowOverlays.cpp
  src/PrivateHelpers.hpp
  src/ContinuousRect.hpp
  src/ContinuousRect.cpp
  src/LiquidGlass.cpp
  src/Controls.cpp
  src/Views.cpp
  src/Components.cpp
  src/FileChooserClient.cpp
  src/ThumbnailPool.cpp
  src/WidgetsInternal.hpp
  src/WidgetsChrome.cpp
  src/WidgetsRows.cpp
  src/WidgetsControls.cpp
  src/WidgetsSidebar.cpp
  src/WidgetsNavigation.cpp
  src/WidgetsFeedback.cpp
  src/MotionAndShadow.hpp
  src/MotionAndShadow.cpp
  src/IconThemeEngine.hpp
  src/IconThemeEngine.cpp
  "${LERPKIT_RUNTIME_DIR}/SharedRenderLoop.hpp"
  "${LERPKIT_RUNTIME_DIR}/SharedRenderLoop.cpp"
  "${LERPKIT_RUNTIME_DIR}/WaylandAppId.hpp"
  "${LERPKIT_RUNTIME_DIR}/WaylandAppId.cpp"
  "${LERPKIT_RUNTIME_DIR}/LayerShell.hpp"
  "${LERPKIT_RUNTIME_DIR}/LayerShell.cpp"
)
add_library(Lerp::Kit ALIAS lerpkit)
set_target_properties(lerpkit PROPERTIES
  AUTOMOC ON
  EXPORT_NAME Kit
  VERSION ${PROJECT_VERSION}
  SOVERSION 1
)
target_compile_features(lerpkit PUBLIC cxx_std_23)
target_include_directories(lerpkit
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/wayland"
    "${LERPKIT_RUNTIME_DIR}"
)
target_link_libraries(lerpkit
  PUBLIC  Qt6::Core Qt6::Gui Qt6::Quick
  PRIVATE Qt6::CorePrivate Qt6::GuiPrivate Qt6::QuickPrivate Qt6::DBus
)
if(TARGET Qt6::WaylandClient AND TARGET Qt6::WaylandClientPrivate)
  target_compile_definitions(lerpkit PRIVATE LERP_HAS_QT_WAYLAND_PRIVATE=1)
  target_link_libraries(lerpkit PRIVATE Qt6::WaylandClient Qt6::WaylandClientPrivate)
endif()
if(LERP_HAS_LAYER_SHELL_SUPPORT)
  target_compile_definitions(lerpkit PRIVATE LERP_HAS_LAYER_SHELL=1)
  target_link_libraries(lerpkit PRIVATE PkgConfig::LERP_WAYLAND_CLIENT)
endif()
target_compile_options(lerpkit PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)

# 2. Pre-warmed SharedRhi + Landlock Standby Pool, Worker, Launcher & Thumb
add_executable(lerpkit-worker
  src/lerpkit_worker.cpp
  "${LERPKIT_RUNTIME_DIR}/Sandbox.hpp"
  "${LERPKIT_RUNTIME_DIR}/Sandbox.cpp"
)
target_include_directories(lerpkit-worker PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LERPKIT_RUNTIME_DIR}")
target_link_libraries(lerpkit-worker PRIVATE lerpkit Qt6::Network Qt6::DBus ${CMAKE_DL_LIBS})
target_compile_options(lerpkit-worker PRIVATE -Wall -Wextra -O2)

add_executable(lerpkit-pool
  src/main_lerpkit_pool.cpp
)
target_include_directories(lerpkit-pool PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(lerpkit-pool PRIVATE -Wall -Wextra -O2)

add_executable(lerpkit-launch
  src/main_lerpkit_launch.cpp
)
target_include_directories(lerpkit-launch PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(lerpkit-launch PRIVATE -Wall -Wextra -O2)

add_executable(lerp-thumb-worker
  "${LERPKIT_RUNTIME_DIR}/main_thumb_worker.cpp"
  "${LERPKIT_RUNTIME_DIR}/Sandbox.hpp"
  "${LERPKIT_RUNTIME_DIR}/Sandbox.cpp"
)
target_include_directories(lerp-thumb-worker PRIVATE "${LERPKIT_RUNTIME_DIR}")
target_link_libraries(lerp-thumb-worker PRIVATE Qt6::Core Qt6::Gui)
if(TARGET PkgConfig::LERP_THUMB_FFMPEG)
  target_compile_definitions(lerp-thumb-worker PRIVATE LERP_THUMB_HAS_FFMPEG=1)
  target_link_libraries(lerp-thumb-worker PRIVATE PkgConfig::LERP_THUMB_FFMPEG)
endif()
if(TARGET PkgConfig::LERP_THUMB_POPPLER)
  target_compile_definitions(lerp-thumb-worker PRIVATE LERP_THUMB_HAS_POPPLER=1)
  target_link_libraries(lerp-thumb-worker PRIVATE PkgConfig::LERP_THUMB_POPPLER)
endif()
target_compile_options(lerp-thumb-worker PRIVATE -Wall -Wextra -O2)

# 3. Optional SDK Showcase Example
if(LERPKIT_BUILD_SHOWCASE)
  include(cmake/LerpKitAppHelper.cmake)
  add_executable(lerp-showcase examples/showcase/ShowcaseApp.cpp)
  target_link_libraries(lerp-showcase PRIVATE Lerp::Kit)
  target_compile_options(lerp-showcase PRIVATE -Wall -Wextra -O2)
endif()

# 4. Kernel Sandbox & Desktop Widget Tests (CTest)
if(LERPKIT_BUILD_TESTS)
  enable_testing()
  add_executable(tst_sandbox
    tests/tst_sandbox.cpp
    "${LERPKIT_RUNTIME_DIR}/Sandbox.hpp"
    "${LERPKIT_RUNTIME_DIR}/Sandbox.cpp"
  )
  target_include_directories(tst_sandbox PRIVATE "${LERPKIT_RUNTIME_DIR}")
  target_link_libraries(tst_sandbox PRIVATE pthread)
  target_compile_options(tst_sandbox PRIVATE -Wall -Wextra -O2)
  add_test(NAME sandbox COMMAND tst_sandbox)

  add_executable(tst_widgets tests/tst_widgets.cpp)
  target_link_libraries(tst_widgets PRIVATE Lerp::Kit)
  target_compile_options(tst_widgets PRIVATE -Wall -Wextra -O2)
  add_test(NAME widgets COMMAND tst_widgets)
endif()

# 5. Install SDK Library, Headers, CMake Package Config & Runtime Binaries
install(TARGETS lerpkit
  EXPORT LerpKitTargets
  LIBRARY DESTINATION lib
)
install(DIRECTORY include/lerp DESTINATION include)
install(FILES "${GEN_ICON_HDR}" DESTINATION include/lerp/kit)
install(TARGETS lerpkit-pool lerpkit-worker lerpkit-launch lerp-thumb-worker RUNTIME DESTINATION bin)
install(FILES lerpkit-pool.service DESTINATION share/systemd/user)

configure_package_config_file(
  cmake/LerpKitConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/LerpKitConfig.cmake"
  INSTALL_DESTINATION lib/cmake/LerpKit
)
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/LerpKitConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(EXPORT LerpKitTargets
  FILE LerpKitTargets.cmake
  NAMESPACE Lerp::
  DESTINATION lib/cmake/LerpKit
)
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/LerpKitConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/LerpKitConfigVersion.cmake"
  cmake/LerpKitAppHelper.cmake
  DESTINATION lib/cmake/LerpKit
)
