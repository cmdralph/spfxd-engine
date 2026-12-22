cmake_minimum_required(VERSION 3.25)
project(spfxd VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
  enable_language(OBJC)
endif()
if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "SPFXD builds with Clang on every platform. Set CC=clang and CXX=clang++.")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(SpfxOptions)
include(SpfxDeps)
include(SpfxSources)
include(SpfxEmbed)
include(SpfxShaders)
include(SpfxLicenses)

enable_testing()

foreach(dep sdl luau freetype harfbuzz sheenbidi libunibreak tomlc17 wuffs cgltf spirv-cross slang)
  spfx_dep(${dep})
endforeach()

add_subdirectory(src)
add_subdirectory(tools)
spfx_licenses(spfx_tools) # What every copy of a game, and of the tools, must carry.
add_subdirectory(programs)
add_subdirectory(examples)
add_subdirectory(tests)
if(TARGET test_cli) # It runs the finished spfx, like the tests of the commands.
  add_dependencies(test_cli program_spfx)
endif()
add_subdirectory(fuzz)
add_subdirectory(bench)
