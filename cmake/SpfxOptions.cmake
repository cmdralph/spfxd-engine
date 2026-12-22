# Compiler settings for the engine's own code. Dependencies are built separately, with their own.
include_guard(GLOBAL)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(SPFX_WERROR "Treat warnings as errors" ON)
set(SPFX_SANITIZE "" CACHE STRING "Sanitizers for the engine's own code, such as address,undefined")
option(SPFX_FUZZ "Build the fuzz targets with libFuzzer instead of replaying their corpus" OFF)

# The engine's compile settings. Private to our own targets, so users of the library aren't affected.
add_library(spfx_flags INTERFACE)
target_compile_options(spfx_flags INTERFACE
  -Wall -Wextra -Wshadow -Wvla -Wundef -Wimplicit-fallthrough -Wdouble-promotion -Wnull-dereference
  -Wno-missing-field-initializers
  $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes>
  $<$<COMPILE_LANGUAGE:C>:-Wmissing-prototypes>
  $<$<COMPILE_LANGUAGE:C>:-Wold-style-definition>)
if(SPFX_WERROR)
  target_compile_options(spfx_flags INTERFACE -Werror)
endif()
if(WIN32)
  target_compile_definitions(spfx_flags INTERFACE
    _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
else()
  target_compile_options(spfx_flags INTERFACE -fvisibility=hidden)
endif()
if(APPLE)
  # Several C++ dependencies each ask for the standard library. That's harmless.
  add_link_options(-Wl,-no_warn_duplicate_libraries)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_compile_definitions(spfx_flags INTERFACE _GNU_SOURCE)
endif()
if(SPFX_FUZZ)
  # Lets the fuzzer see which code an input reaches. Apple's Clang has no libFuzzer.
  add_compile_options(-fsanitize=fuzzer-no-link)
endif()
if(SPFX_SANITIZE)
  add_compile_options(-fsanitize=${SPFX_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${SPFX_SANITIZE})
  # Our C++ is linked with dependencies that aren't sanitized. Containers that tell the sanitizer about their spare
  # room can't be mixed with those that don't: Visual Studio's library refuses, and Apple's reports false overflows.
  add_compile_definitions(_DISABLE_STL_ANNOTATION __SANITIZER_DISABLE_CONTAINER_OVERFLOW__)
endif()
