cmake_minimum_required(VERSION 3.22)
project(LerpKit VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
set(CMAKE_INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib")

include(CMakePackageConfigHelpers)
include(CheckCXXSourceCompiles)
include(cmake/LerpKitHardening.cmake)

option(LERPKIT_BUILD_SHOWCASE "Build LerpKit UI showcase example" OFF)
option(LERPKIT_BUILD_TESTS "Build LerpKit kernel sandbox test suite" ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate Quick QuickPrivate Network DBus)
find_package(Qt6 QUIET COMPONENTS WaylandClient WaylandClientPrivate)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(THUMB_FFMPEG QUIET IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
  pkg_check_modules(THUMB_POPPLER QUIET IMPORTED_TARGET poppler-qt6)
  pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
  pkg_check_modules(FREETYPE2 QUIET freetype2)
endif()

find_program(QT6_QSB qsb HINTS /usr/lib/qt6/bin /usr/lib64/qt6/bin REQUIRED)
find_program(WAYLAND_SCANNER wayland-scanner)
if(TARGET Qt6::qtwaylandscanner)
  get_target_property(QT_WAYLAND_SCANNER Qt6::qtwaylandscanner IMPORTED_LOCATION)
  if(NOT QT_WAYLAND_SCANNER)
    get_target_property(QT_WAYLAND_SCANNER Qt6::qtwaylandscanner IMPORTED_LOCATION_RELEASE)
  endif()
endif()
if(NOT QT_WAYLAND_SCANNER)
  find_program(QT_WAYLAND_SCANNER qtwaylandscanner
    HINTS
      "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_LIBEXECS}"
      "${QT6_INSTALL_PREFIX}/lib/qt6"
      "${QT6_INSTALL_PREFIX}/lib64/qt6/libexec"
      /usr/lib/qt6
      /usr/lib64/qt6/libexec
      /usr/lib/qt6/libexec
      /usr/lib64/qt6
      /usr/libexec/qt6
      /usr/lib/x86_64-linux-gnu/qt6/libexec
      /usr/lib/aarch64-linux-gnu/qt6/libexec
      /usr/bin
  )
endif()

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

# Precompile Liquid Glass, ContinuousRect & TextAtlas GLSL 440 shaders -> .qsb resources
# Using QSGMaterialShader::setShaderFileName keeps public Qt6::Quick API in liblerpkit.so.
set(GEN_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
file(MAKE_DIRECTORY "${GEN_SHADER_DIR}")
set(LERPKIT_QSB_FILES "")
foreach(_sh IN ITEMS liquid_glass continuous_rect text_atlas)
  set(_v_in  "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${_sh}.vert")
  set(_f_in  "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${_sh}.frag")
  set(_v_out "${GEN_SHADER_DIR}/${_sh}.vert.qsb")
  set(_f_out "${GEN_SHADER_DIR}/${_sh}.frag.qsb")
  add_custom_command(
    OUTPUT "${_v_out}"
    COMMAND "${QT6_QSB}" --glsl "150,300 es" --hlsl 50 --msl 12 --batchable -o "${_v_out}" "${_v_in}"
    DEPENDS "${_v_in}"
    COMMENT "qsb: compiling ${_sh}.vert -> ${_sh}.vert.qsb"
  )
  add_custom_command(
    OUTPUT "${_f_out}"
    COMMAND "${QT6_QSB}" --glsl "150,300 es" --hlsl 50 --msl 12 -o "${_f_out}" "${_f_in}"
    DEPENDS "${_f_in}"
    COMMENT "qsb: compiling ${_sh}.frag -> ${_sh}.frag.qsb"
  )
  list(APPEND SHADER_OUTPUTS "${_v_out}" "${_f_out}")
  list(APPEND LERPKIT_QSB_FILES "${_v_out}" "${_f_out}")
endforeach()

set(_lcd_f_in  "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/text_atlas_lcd.frag")
set(_lcd_f_out "${GEN_SHADER_DIR}/text_atlas_lcd.frag.qsb")
add_custom_command(
  OUTPUT "${_lcd_f_out}"
  COMMAND "${QT6_QSB}" --glsl "330" --hlsl 50 --msl 12 -o "${_lcd_f_out}" "${_lcd_f_in}"
  DEPENDS "${_lcd_f_in}"
  COMMENT "qsb: compiling text_atlas_lcd.frag -> text_atlas_lcd.frag.qsb"
)
list(APPEND SHADER_OUTPUTS "${_lcd_f_out}")
list(APPEND LERPKIT_QSB_FILES "${_lcd_f_out}")

# Split public wayland-client blur protocol (liblerpkit) from QtWaylandClientPrivate layer-shell (lerpkit-qt-shim).
set(BLUR_WAYLAND_SOURCES "")
set(SHIM_WAYLAND_SOURCES "")
set(LERP_HAS_LAYER_SHELL_SUPPORT OFF)
if(TARGET PkgConfig::WAYLAND_CLIENT AND WAYLAND_SCANNER)
  set(GEN_WL_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/wayland")
  file(MAKE_DIRECTORY "${GEN_WL_DIR}")

  # Public C client protocol for lerp-blur-v1
  set(_blur_xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/lerp-blur-v1.xml")
  set(_blur_hdr "${GEN_WL_DIR}/wayland-lerp-blur-v1-client-protocol.h")
  set(_blur_src "${GEN_WL_DIR}/wayland-lerp-blur-v1-protocol.c")
  add_custom_command(
    OUTPUT "${_blur_hdr}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${_blur_xml}" "${_blur_hdr}"
    DEPENDS "${_blur_xml}"
    COMMENT "wayland-scanner: generating client-header for lerp-blur-v1"
  )
  add_custom_command(
    OUTPUT "${_blur_src}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${_blur_xml}" "${_blur_src}"
    DEPENDS "${_blur_xml}"
    COMMENT "wayland-scanner: generating private-code for lerp-blur-v1"
  )
  list(APPEND BLUR_WAYLAND_SOURCES "${_blur_hdr}" "${_blur_src}")

  if(TARGET Qt6::WaylandClient AND TARGET Qt6::WaylandClientPrivate AND QT_WAYLAND_SCANNER)
    set(LERP_HAS_LAYER_SHELL_SUPPORT ON)
    foreach(_wl_proto IN ITEMS xdg-shell wlr-layer-shell-unstable-v1)
      set(_wl_xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/${_wl_proto}.xml")
      set(_wl_c_hdr "${GEN_WL_DIR}/wayland-${_wl_proto}-client-protocol.h")
      set(_wl_c_src "${GEN_WL_DIR}/wayland-${_wl_proto}-protocol.c")
      add_custom_command(
        OUTPUT "${_wl_c_hdr}"
        COMMAND "${WAYLAND_SCANNER}" client-header "${_wl_xml}" "${_wl_c_hdr}"
        DEPENDS "${_wl_xml}"
        COMMENT "wayland-scanner: generating client-header for ${_wl_proto}"
      )
      add_custom_command(
        OUTPUT "${_wl_c_src}"
        COMMAND "${WAYLAND_SCANNER}" private-code "${_wl_xml}" "${_wl_c_src}"
        DEPENDS "${_wl_xml}"
        COMMENT "wayland-scanner: generating private-code for ${_wl_proto}"
      )
      list(APPEND SHIM_WAYLAND_SOURCES "${_wl_c_hdr}" "${_wl_c_src}")
    endforeach()
  endif()
endif()

if(LERP_HAS_LAYER_SHELL_SUPPORT)
  set(_ls_xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml")
  set(_ls_qhdr "${GEN_WL_DIR}/qwayland-wlr-layer-shell-unstable-v1.h")
  set(_ls_qsrc "${GEN_WL_DIR}/qwayland-wlr-layer-shell-unstable-v1.cpp")
  add_custom_command(
    OUTPUT "${_ls_qhdr}"
    COMMAND "${QT_WAYLAND_SCANNER}" client-header "${_ls_xml}" > "${_ls_qhdr}"
    DEPENDS "${_ls_xml}" "${GEN_WL_DIR}/wayland-wlr-layer-shell-unstable-v1-client-protocol.h" "${GEN_WL_DIR}/wayland-xdg-shell-client-protocol.h"
    COMMENT "qtwaylandscanner: generating C++ header for wlr-layer-shell-unstable-v1"
  )
  add_custom_command(
    OUTPUT "${_ls_qsrc}"
    COMMAND "${QT_WAYLAND_SCANNER}" client-code "${_ls_xml}" > "${_ls_qsrc}"
    DEPENDS "${_ls_xml}" "${_ls_qhdr}"
    COMMENT "qtwaylandscanner: generating C++ code for wlr-layer-shell-unstable-v1"
  )
  list(APPEND SHIM_WAYLAND_SOURCES "${_ls_qhdr}" "${_ls_qsrc}")
  set_source_files_properties("${_ls_qsrc}" PROPERTIES COMPILE_OPTIONS "-Wno-shadow")
  message(STATUS "LerpKit: layer-shell enabled (qtwaylandscanner=${QT_WAYLAND_SCANNER})")
else()
  if(NOT QT_WAYLAND_SCANNER)
    message(WARNING "qtwaylandscanner not found — layer-shell disabled")
  elseif(NOT TARGET Qt6::WaylandClient OR NOT TARGET Qt6::WaylandClientPrivate)
    message(WARNING "Qt6::WaylandClient/WaylandClientPrivate not found — layer-shell disabled")
  elseif(NOT TARGET PkgConfig::WAYLAND_CLIENT OR NOT WAYLAND_SCANNER)
    message(WARNING "wayland-client/wayland-scanner not found — layer-shell disabled")
  endif()
endif()

# Discover ext-session-lock-v1.xml via wayland-protocols pkg-config (or standard paths)
set(LERP_HAS_SESSION_LOCK_SUPPORT OFF)
if(LERP_HAS_LAYER_SHELL_SUPPORT)
  set(_wp_search_dirs "")
  if(PkgConfig_FOUND)
    pkg_check_modules(WAYLAND_PROTOCOLS QUIET wayland-protocols)
    if(WAYLAND_PROTOCOLS_FOUND)
      pkg_get_variable(_wp_pkgdatadir wayland-protocols pkgdatadir)
      if(_wp_pkgdatadir)
        list(APPEND _wp_search_dirs "${_wp_pkgdatadir}")
      endif()
    endif()
  endif()
  list(APPEND _wp_search_dirs
    /opt/lerp/share/wayland-protocols
    /usr/share/wayland-protocols
    /usr/local/share/wayland-protocols
    "${CMAKE_CURRENT_SOURCE_DIR}/protocols"
  )
  find_file(EXT_SESSION_LOCK_XML
    NAMES
      staging/ext-session-lock/ext-session-lock-v1.xml
      ext-session-lock-v1.xml
    PATHS ${_wp_search_dirs}
    NO_DEFAULT_PATH
  )
  if(EXT_SESSION_LOCK_XML)
    set(LERP_HAS_SESSION_LOCK_SUPPORT ON)
    set(_sl_c_hdr "${GEN_WL_DIR}/wayland-ext-session-lock-v1-client-protocol.h")
    set(_sl_c_src "${GEN_WL_DIR}/wayland-ext-session-lock-v1-protocol.c")
    set(_sl_qhdr  "${GEN_WL_DIR}/qwayland-ext-session-lock-v1.h")
    set(_sl_qsrc  "${GEN_WL_DIR}/qwayland-ext-session-lock-v1.cpp")
    add_custom_command(
      OUTPUT "${_sl_c_hdr}"
      COMMAND "${WAYLAND_SCANNER}" client-header "${EXT_SESSION_LOCK_XML}" "${_sl_c_hdr}"
      DEPENDS "${EXT_SESSION_LOCK_XML}"
      COMMENT "wayland-scanner: generating client-header for ext-session-lock-v1"
    )
    add_custom_command(
      OUTPUT "${_sl_c_src}"
      COMMAND "${WAYLAND_SCANNER}" private-code "${EXT_SESSION_LOCK_XML}" "${_sl_c_src}"
      DEPENDS "${EXT_SESSION_LOCK_XML}"
      COMMENT "wayland-scanner: generating private-code for ext-session-lock-v1"
    )
    add_custom_command(
      OUTPUT "${_sl_qhdr}"
      COMMAND "${QT_WAYLAND_SCANNER}" client-header "${EXT_SESSION_LOCK_XML}" > "${_sl_qhdr}"
      DEPENDS "${EXT_SESSION_LOCK_XML}" "${_sl_c_hdr}"
      COMMENT "qtwaylandscanner: generating C++ header for ext-session-lock-v1"
    )
    add_custom_command(
      OUTPUT "${_sl_qsrc}"
      COMMAND "${QT_WAYLAND_SCANNER}" client-code "${EXT_SESSION_LOCK_XML}" > "${_sl_qsrc}"
      DEPENDS "${EXT_SESSION_LOCK_XML}" "${_sl_qhdr}"
      COMMENT "qtwaylandscanner: generating C++ code for ext-session-lock-v1"
    )
    list(APPEND SHIM_WAYLAND_SOURCES "${_sl_c_hdr}" "${_sl_c_src}" "${_sl_qhdr}" "${_sl_qsrc}")
    set_source_files_properties("${_sl_qsrc}" PROPERTIES COMPILE_OPTIONS "-Wno-shadow")
    message(STATUS "LerpKit: ext-session-lock-v1 enabled (${EXT_SESSION_LOCK_XML})")
  else()
    message(WARNING "ext-session-lock-v1.xml not found — session-lock disabled")
  endif()
endif()

# Detect Qt 6.10+ QWaylandShellSurface::commitSurfaceRole() override availability.
if(LERP_HAS_SESSION_LOCK_SUPPORT)
  set(CMAKE_REQUIRED_LIBRARIES Qt6::Core Qt6::Gui Qt6::WaylandClient Qt6::WaylandClientPrivate)
  check_cxx_source_compiles("
    #include <QtWaylandClient/private/qwaylandshellsurface_p.h>
    struct Probe : QtWaylandClient::QWaylandShellSurface {
      using QtWaylandClient::QWaylandShellSurface::QWaylandShellSurface;
      bool commitSurfaceRole() const override { return false; }
    };
    int main() { return 0; }
  " LERP_QT_SHELL_SURFACE_HAS_COMMIT_ROLE)
  unset(CMAKE_REQUIRED_LIBRARIES)
  message(STATUS "LerpKit: QWaylandShellSurface::commitSurfaceRole()=${LERP_QT_SHELL_SURFACE_HAS_COMMIT_ROLE}")
endif()

# Qt private runtime adapter (LayerShell + SessionLock + SharedRenderLoop) isolated from liblerpkit.so.
add_library(lerpkit-qt-shim SHARED
  ${SHIM_WAYLAND_SOURCES}
  "${LERPKIT_RUNTIME_DIR}/SharedRenderLoop.hpp"
  "${LERPKIT_RUNTIME_DIR}/SharedRenderLoopApi.hpp"
  "${LERPKIT_RUNTIME_DIR}/SharedRenderLoop.cpp"
  "${LERPKIT_RUNTIME_DIR}/LayerShell.hpp"
  "${LERPKIT_RUNTIME_DIR}/LayerShell.cpp"
  "${LERPKIT_RUNTIME_DIR}/SessionLock.hpp"
  "${LERPKIT_RUNTIME_DIR}/SessionLock.cpp"
  "${LERPKIT_RUNTIME_DIR}/SubpixelGlyph.hpp"
  "${LERPKIT_RUNTIME_DIR}/SubpixelGlyph.cpp"
)
set_target_properties(lerpkit-qt-shim PROPERTIES
  AUTOMOC ON
  VERSION ${PROJECT_VERSION}
  SOVERSION 1
)
target_compile_features(lerpkit-qt-shim PUBLIC cxx_std_23)
target_include_directories(lerpkit-qt-shim
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/wayland"
    "${LERPKIT_RUNTIME_DIR}"
)
target_link_libraries(lerpkit-qt-shim
  PRIVATE Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::QuickPrivate
)
if(TARGET Qt6::WaylandClient AND TARGET Qt6::WaylandClientPrivate)
  target_compile_definitions(lerpkit-qt-shim PRIVATE LERP_HAS_QT_WAYLAND_PRIVATE=1)
  target_link_libraries(lerpkit-qt-shim PRIVATE Qt6::WaylandClient Qt6::WaylandClientPrivate)
endif()
if(TARGET PkgConfig::WAYLAND_CLIENT)
  target_link_libraries(lerpkit-qt-shim PRIVATE PkgConfig::WAYLAND_CLIENT)
endif()
if(FREETYPE2_FOUND)
  target_include_directories(lerpkit-qt-shim PRIVATE ${FREETYPE2_INCLUDE_DIRS})
  target_compile_definitions(lerpkit-qt-shim PRIVATE LERPKIT_HAS_FREETYPE_ENGINE=1)
endif()
if(LERP_HAS_LAYER_SHELL_SUPPORT)
  target_compile_definitions(lerpkit-qt-shim PRIVATE LERP_HAS_LAYER_SHELL=1)
endif()
if(LERP_HAS_SESSION_LOCK_SUPPORT)
  target_compile_definitions(lerpkit-qt-shim PRIVATE LERP_HAS_SESSION_LOCK=1)
endif()
if(LERP_QT_SHELL_SURFACE_HAS_COMMIT_ROLE)
  target_compile_definitions(lerpkit-qt-shim PRIVATE LERP_QT_SHELL_SURFACE_HAS_COMMIT_ROLE=1)
endif()
lerp_apply_hardening(lerpkit-qt-shim ALLOW_UNUSED_PARAM NO_QT_STRICT)

# Compute deterministic header-ABI fingerprint across all public headers.
# .cpp-only changes keep the tag identical; public header edits rotate the tag
# so pre-flight ldd -r and dev-deploy catch any un-rebuilt consumers immediately.
file(GLOB_RECURSE _LERPKIT_ABI_INPUTS CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/include/lerp/kit/*.hpp"
)
list(APPEND _LERPKIT_ABI_INPUTS "${LUCIDE_JS}")
list(SORT _LERPKIT_ABI_INPUTS)
set(_LERPKIT_ABI_MANIFEST "")
foreach(_hdr IN LISTS _LERPKIT_ABI_INPUTS)
  file(RELATIVE_PATH _rel "${CMAKE_CURRENT_SOURCE_DIR}" "${_hdr}")
  file(SHA256 "${_hdr}" _sha)
  string(APPEND _LERPKIT_ABI_MANIFEST "${_rel}:${_sha}\n")
endforeach()
string(SHA256 _LERPKIT_ABI_FULL "${_LERPKIT_ABI_MANIFEST}")
string(SUBSTRING "${_LERPKIT_ABI_FULL}" 0 12 LERPKIT_ABI_TAG)
message(STATUS "LerpKit header ABI tag: ${LERPKIT_ABI_TAG}")

set(GEN_ABI_HDR "${GEN_ICON_DIR}/AbiTag.hpp")
set(GEN_ABI_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/AbiTag.cpp")
configure_file(cmake/AbiTag.hpp.in "${GEN_ABI_HDR}" @ONLY)
configure_file(cmake/AbiTag.cpp.in "${GEN_ABI_CPP}" @ONLY)

# liblerpkit.so: Desktop UI toolkit library
set(LERPKIT_PUBLIC_HEADERS
  "${GEN_ABI_HDR}"
  include/lerp/kit/LerpKit.hpp
  include/lerp/kit/LiquidGlass.hpp
  include/lerp/kit/Components.hpp
  include/lerp/kit/Widgets.hpp
  include/lerp/kit/AppEntry.hpp
  include/lerp/kit/AppSettings.hpp
  include/lerp/kit/ShellSurface.hpp
  "${GEN_ICON_HDR}"
  include/lerp/kit/Motion.hpp
  include/lerp/kit/Glass.hpp
  include/lerp/kit/Glyphs.hpp
  include/lerp/kit/Layout.hpp
  include/lerp/kit/Reactive.hpp
  include/lerp/kit/Declarative.hpp
  include/lerp/kit/DeclarativeWidgets.hpp
  include/lerp/kit/UI.hpp
  include/lerp/kit/ShellControls.hpp
  include/lerp/kit/Safety.hpp
)
add_library(lerpkit SHARED
  ${LERPKIT_PUBLIC_HEADERS}
  "${GEN_ABI_CPP}"
  "${GEN_ICON_CPP}"
  ${BLUR_WAYLAND_SOURCES}
  src/AppSettings.cpp
  src/Theme.cpp
  src/TextAtlas.hpp
  src/TextAtlas.cpp
  src/PublicPrimitives.hpp
  src/PublicPrimitives.cpp
  src/Primitives.cpp
  src/FlexItem.cpp
  src/Layout.cpp
  src/CoreControls.cpp
  src/Scrolling.cpp
  src/Window.cpp
  src/WindowOverlays.cpp
  src/ShellSurface.cpp
  src/KitMotion.cpp
  src/BackdropBlur.cpp
  src/GlassSurface.cpp
  src/SystemGlyph.cpp
  src/ShellControls.cpp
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
  "${LERPKIT_RUNTIME_DIR}/WaylandAppId.hpp"
  "${LERPKIT_RUNTIME_DIR}/WaylandAppId.cpp"
)
qt_add_resources(lerpkit "lerpkit_shaders"
  PREFIX "/lerpkit/shaders"
  BASE "${GEN_SHADER_DIR}"
  FILES ${LERPKIT_QSB_FILES}
)
add_library(Lerp::Kit ALIAS lerpkit)
set_target_properties(lerpkit PROPERTIES
  AUTOMOC ON
  EXPORT_NAME Kit
  VERSION ${PROJECT_VERSION}
  SOVERSION 1
)
target_compile_features(lerpkit PUBLIC cxx_std_23)
target_compile_definitions(lerpkit PRIVATE LERPKIT_BUILDING_LIBRARY=1)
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
  PRIVATE Qt6::DBus lerpkit-qt-shim
)
if(TARGET PkgConfig::WAYLAND_CLIENT)
  target_link_libraries(lerpkit PRIVATE PkgConfig::WAYLAND_CLIENT)
  if(WAYLAND_SCANNER)
    target_compile_definitions(lerpkit PRIVATE LERP_HAS_BLUR_PROTOCOL=1)
  endif()
endif()
lerp_apply_hardening(lerpkit ALLOW_UNUSED_PARAM)

# 2. Pre-warmed SharedRhi + Landlock Standby Pool, Worker, Launcher & Thumb
add_executable(lerpkit-worker
  src/lerpkit_worker.cpp
  "${LERPKIT_RUNTIME_DIR}/Sandbox.hpp"
  "${LERPKIT_RUNTIME_DIR}/Sandbox.cpp"
)
target_include_directories(lerpkit-worker PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LERPKIT_RUNTIME_DIR}")
target_link_libraries(lerpkit-worker PRIVATE lerpkit Qt6::Network Qt6::DBus ${CMAKE_DL_LIBS})
lerp_apply_hardening(lerpkit-worker)

add_executable(lerpkit-pool
  src/main_lerpkit_pool.cpp
)
target_include_directories(lerpkit-pool PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src")
lerp_apply_hardening(lerpkit-pool NO_QT_STRICT)

add_executable(lerpkit-launch
  src/main_lerpkit_launch.cpp
)
target_include_directories(lerpkit-launch PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src")
lerp_apply_hardening(lerpkit-launch NO_QT_STRICT)

add_executable(lerp-thumb-worker
  "${LERPKIT_RUNTIME_DIR}/main_thumb_worker.cpp"
  "${LERPKIT_RUNTIME_DIR}/Sandbox.hpp"
  "${LERPKIT_RUNTIME_DIR}/Sandbox.cpp"
)
target_include_directories(lerp-thumb-worker PRIVATE "${LERPKIT_RUNTIME_DIR}")
target_link_libraries(lerp-thumb-worker PRIVATE Qt6::Core Qt6::Gui)
if(TARGET PkgConfig::THUMB_FFMPEG)
  target_compile_definitions(lerp-thumb-worker PRIVATE LERP_THUMB_HAS_FFMPEG=1)
  target_link_libraries(lerp-thumb-worker PRIVATE PkgConfig::THUMB_FFMPEG)
endif()
if(TARGET PkgConfig::THUMB_POPPLER)
  target_compile_definitions(lerp-thumb-worker PRIVATE LERP_THUMB_HAS_POPPLER=1)
  target_link_libraries(lerp-thumb-worker PRIVATE PkgConfig::THUMB_POPPLER)
endif()
lerp_apply_hardening(lerp-thumb-worker)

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
  lerp_apply_hardening(tst_sandbox NO_QT_STRICT)
  target_compile_options(tst_sandbox PRIVATE -UNDEBUG)
  add_test(NAME sandbox COMMAND tst_sandbox)

  add_executable(tst_safety tests/tst_safety.cpp)
  target_link_libraries(tst_safety PRIVATE Lerp::Kit)
  lerp_apply_hardening(tst_safety)
  target_compile_options(tst_safety PRIVATE -UNDEBUG)
  add_test(NAME safety COMMAND tst_safety)

  add_executable(tst_widgets tests/tst_widgets.cpp)
  target_link_libraries(tst_widgets PRIVATE Lerp::Kit)
  lerp_apply_hardening(tst_widgets)
  target_compile_options(tst_widgets PRIVATE -UNDEBUG)
  add_test(NAME widgets COMMAND tst_widgets)

  add_executable(tst_shell_surface tests/tst_shell_surface.cpp)
  target_link_libraries(tst_shell_surface PRIVATE Lerp::Kit)
  lerp_apply_hardening(tst_shell_surface)
  target_compile_options(tst_shell_surface PRIVATE -UNDEBUG)
  add_test(NAME shell_surface COMMAND tst_shell_surface)

  add_executable(tst_declarative tests/tst_declarative.cpp)
  target_link_libraries(tst_declarative PRIVATE Lerp::Kit)
  lerp_apply_hardening(tst_declarative)
  target_compile_options(tst_declarative PRIVATE -UNDEBUG)
  add_test(NAME declarative COMMAND tst_declarative)

  add_executable(tst_primitives tests/tst_primitives.cpp)
  target_include_directories(tst_primitives PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${LERPKIT_RUNTIME_DIR}"
  )
  target_link_libraries(tst_primitives PRIVATE Lerp::Kit lerpkit-qt-shim)
  lerp_apply_hardening(tst_primitives)
  target_compile_options(tst_primitives PRIVATE -UNDEBUG)
  add_test(NAME primitives COMMAND tst_primitives)
endif()

# 5. Install SDK Library, Qt Private Shim, Headers, CMake Package Config & Runtime Binaries
install(TARGETS lerpkit lerpkit-qt-shim
  EXPORT LerpKitTargets
  LIBRARY DESTINATION lib
)
install(FILES ${LERPKIT_PUBLIC_HEADERS} DESTINATION include/lerp/kit)
install(DIRECTORY include/lerp/kit/ui DESTINATION include/lerp/kit FILES_MATCHING PATTERN "*.hpp")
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
  cmake/LerpKitHardening.cmake
  cmake/LerpKitAppHelper.cmake
  DESTINATION lib/cmake/LerpKit
)
