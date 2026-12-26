# LerpKitHardening.cmake
# Shared 2026 C++23 / GCC 16 / Clang 23 / Qt 6 hardening, lifetime safety, and sanitizer module.
# Exported by LerpKitConfig.cmake so lerpkit, lerp-shell, and all lerp-* apps share one standard.

include_guard(GLOBAL)

option(LERP_ENABLE_HARDENING "Enable GCC -fhardened / Clang lifetime & bounds hardening" ON)
option(LERP_ENABLE_SANITIZERS "Enable AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer" OFF)
option(LERP_WERROR_LIFETIME "Treat lifetime / dangling-pointer / return-type bugs as hard errors" ON)

function(lerp_apply_hardening target)
  cmake_parse_arguments(H "NO_QT_STRICT;ALLOW_UNUSED_PARAM;C_ONLY" "" "" ${ARGN})

  if(NOT TARGET "${target}")
    message(FATAL_ERROR "lerp_apply_hardening: target '${target}' does not exist")
  endif()

  # Core modern C++23 warning wall (C++ TUs only)
  set(_cxx_flags
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wnull-dereference
    -Wnon-virtual-dtor
    -Woverloaded-virtual
    -Wformat=2
  )
  if(H_ALLOW_UNUSED_PARAM)
    list(APPEND _cxx_flags -Wno-unused-parameter)
  endif()
  if(LERP_WERROR_LIFETIME)
    list(APPEND _cxx_flags -Werror=return-type)
  endif()

  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    list(APPEND _cxx_flags
      -Wduplicated-cond
      -Wlogical-op
      -fstrict-flex-arrays=3
    )
    if(LERP_WERROR_LIFETIME)
      list(APPEND _cxx_flags
        -Werror=dangling-pointer
        -Werror=use-after-free
      )
    endif()
    if(LERP_ENABLE_HARDENING AND NOT LERP_ENABLE_SANITIZERS)
      # GCC 14-16 -fhardened enables:
      #   -D_FORTIFY_SOURCE=3, -D_GLIBCXX_ASSERTIONS, -ftrivial-auto-var-init=zero,
      #   -fstack-protector-strong, -fstack-clash-protection, -fcf-protection=full,
      #   -Wl,-z,relro,-z,now
      # Ensure optimization >= -O2 when CMAKE_BUILD_TYPE is unset so _FORTIFY_SOURCE=3 activates cleanly.
      if(NOT CMAKE_BUILD_TYPE)
        list(APPEND _cxx_flags -O2)
      endif()
      list(APPEND _cxx_flags -fhardened -Wno-hardened)
      # -Wno-hardened avoids spurious GCC notes when distro specs/flags already
      # specify _FORTIFY_SOURCE or -fcf-protection (or in Debug -O0 builds);
      # all remaining -fhardened protections stay enabled.
      target_link_options("${target}" PRIVATE -Wl,-z,relro,-z,now)
    elseif(LERP_ENABLE_HARDENING)
      list(APPEND _cxx_flags -D_GLIBCXX_ASSERTIONS -ftrivial-auto-var-init=zero)
    endif()
  elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    list(APPEND _cxx_flags
      -Wlifetime-safety
      -ftrivial-auto-var-init=zero
      -D_GLIBCXX_ASSERTIONS
    )
    if(LERP_WERROR_LIFETIME)
      list(APPEND _cxx_flags -Werror=return-stack-address)
    endif()
    if(NOT CMAKE_BUILD_TYPE AND NOT LERP_ENABLE_SANITIZERS)
      list(APPEND _cxx_flags -O2)
    endif()
  endif()

  if(LERP_ENABLE_SANITIZERS)
    set(_san_flags -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined,leak -fno-sanitize-recover=all)
    target_compile_options("${target}" PRIVATE
      $<$<COMPILE_LANGUAGE:CXX>:${_san_flags}>
      $<$<COMPILE_LANGUAGE:C>:${_san_flags}>
    )
    target_link_options("${target}" PRIVATE -fsanitize=address,undefined,leak)
  endif()

  if(NOT H_C_ONLY)
    target_compile_options("${target}" PRIVATE
      $<$<COMPILE_LANGUAGE:CXX>:${_cxx_flags}>
    )
  endif()

  if(NOT H_NO_QT_STRICT)
    target_compile_definitions("${target}" PRIVATE
      QT_NO_FOREACH
      QT_NO_URL_CAST_FROM_STRING
      QT_USE_QSTRINGBUILDER
      QT_DISABLE_DEPRECATED_UP_TO=0x060800
    )
  endif()
endfunction()
