# Builds one dependency into its own package. Called by cmake/SpfxDeps.cmake, never by hand.
cmake_minimum_required(VERSION 3.25)
project(spfx_dep C CXX)

if(APPLE)
  enable_language(OBJC)
endif()

set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_INSTALL_LIBDIR lib)
set(CMAKE_INSTALL_MESSAGE LAZY)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
# Finished games must not need the Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
if(NOT WIN32)
  # Line tables keep crash reports and profiles readable at little cost.
  add_compile_options(-gline-tables-only)
endif()

set(SPFX_DEP_IMPORT OFF)
include(recipes/${SPFX_DEP}.cmake)

# The licence files deps.json lists, each under its own path. cmake/SpfxLicenses.cmake stops the build when
# one of them isn't there.
string(REPLACE "|" ";" SPFX_DEP_LICENSES "${SPFX_DEP_LICENSES}")
foreach(file IN LISTS SPFX_DEP_LICENSES)
  if(EXISTS "${SPFX_DEP_SOURCE}/${file}")
    cmake_path(GET file PARENT_PATH folder)
    install(FILES "${SPFX_DEP_SOURCE}/${file}" DESTINATION "licenses/${folder}")
  endif()
endforeach()
