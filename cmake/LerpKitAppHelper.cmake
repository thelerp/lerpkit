# Reusable CMake helper exported by LerpKitConfig.cmake so every standalone
# Lerp desktop app builds a lean dlopen plugin (liblerpkit-<name>.so), optional
# standalone executable, launcher symlink (bin/lerp-<name>), and .desktop entry.

include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/LerpKitHardening.cmake")

option(LERPKIT_BUILD_STANDALONE "Build standalone executable alongside dlopen plugin" OFF)
option(LERPKIT_ENABLE_PCH "Enable precompiled <lerp/kit/UI.hpp> headers for LerpKit app targets" ON)

function(lerpkit_add_app name)
  cmake_parse_arguments(A
    "AUTOMOC_CORE"
    "APP_SOURCE"
    "CORE_SOURCES;INCLUDES;EXTRA_LIBS;EXTRA_RPATHS;DESKTOP_FILES"
    ${ARGN}
  )

  set(core_libs "")
  if(A_CORE_SOURCES)
    add_library(lerp-core-${name} STATIC ${A_CORE_SOURCES})
    target_compile_features(lerp-core-${name} PUBLIC cxx_std_23)
    set_target_properties(lerp-core-${name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(A_AUTOMOC_CORE)
      set_target_properties(lerp-core-${name} PROPERTIES AUTOMOC ON)
    endif()
    target_include_directories(lerp-core-${name} PUBLIC ${A_INCLUDES})
    lerp_apply_hardening(lerp-core-${name} ALLOW_UNUSED_PARAM)
    if(A_EXTRA_LIBS)
      target_link_libraries(lerp-core-${name} PUBLIC ${A_EXTRA_LIBS})
    endif()
    list(APPEND core_libs lerp-core-${name})
  endif()

  set(_rpath "$ORIGIN;$ORIGIN/..;$ORIGIN/../lib;${CMAKE_INSTALL_PREFIX}/lib")
  if(A_EXTRA_RPATHS)
    list(APPEND _rpath ${A_EXTRA_RPATHS})
  endif()

  add_library(lerpkit-${name} MODULE "${A_APP_SOURCE}")
  target_compile_features(lerpkit-${name} PRIVATE cxx_std_23)
  target_compile_definitions(lerpkit-${name} PRIVATE LERPKIT_PLUGIN=1)
  target_include_directories(lerpkit-${name} PRIVATE ${A_INCLUDES})
  target_link_libraries(lerpkit-${name} PRIVATE Lerp::Kit ${core_libs} ${A_EXTRA_LIBS})
  if(LERPKIT_ENABLE_PCH)
    target_precompile_headers(lerpkit-${name} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:<lerp/kit/UI.hpp>>")
  endif()
  lerp_apply_hardening(lerpkit-${name} ALLOW_UNUSED_PARAM)
  set_target_properties(lerpkit-${name} PROPERTIES
    BUILD_WITH_INSTALL_RPATH ON
    INSTALL_RPATH "${_rpath}"
  )
  install(TARGETS lerpkit-${name} LIBRARY DESTINATION lib/lerpkit)

  if(LERPKIT_BUILD_STANDALONE)
    add_executable(lerp-${name}-compiled "${A_APP_SOURCE}")
    target_compile_features(lerp-${name}-compiled PRIVATE cxx_std_23)
    target_include_directories(lerp-${name}-compiled PRIVATE ${A_INCLUDES})
    target_link_libraries(lerp-${name}-compiled PRIVATE Lerp::Kit ${core_libs} ${A_EXTRA_LIBS})
    if(LERPKIT_ENABLE_PCH)
      target_precompile_headers(lerp-${name}-compiled PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:<lerp/kit/UI.hpp>>")
    endif()
    lerp_apply_hardening(lerp-${name}-compiled ALLOW_UNUSED_PARAM)
    set_target_properties(lerp-${name}-compiled PROPERTIES
      BUILD_WITH_INSTALL_RPATH ON
      INSTALL_RPATH "${_rpath}"
    )
    install(TARGETS lerp-${name}-compiled RUNTIME DESTINATION bin)
  endif()

  # Install unified argv[0] launcher symlink bin/lerp-<name> -> lerpkit-launch
  install(CODE "
    file(MAKE_DIRECTORY \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin\")
    file(CREATE_LINK lerpkit-launch \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin/lerp-${name}\" SYMBOLIC)
  ")

  if(A_DESKTOP_FILES)
    install(FILES ${A_DESKTOP_FILES} DESTINATION share/applications)
  endif()
endfunction()
