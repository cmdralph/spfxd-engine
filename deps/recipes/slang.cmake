# A prebuilt package. The compiler is loaded on demand, so starting the editor doesn't pay for it.
if(SPFX_DEP_IMPORT)
  add_library(dep::slang INTERFACE IMPORTED GLOBAL)
  target_include_directories(dep::slang SYSTEM INTERFACE "${SPFX_DEP_PREFIX}/include")
  file(GLOB SPFX_SLANG_LIBRARIES "${SPFX_DEP_PREFIX}/bin/*")
  set(SPFX_SLANG_LIBRARIES "${SPFX_SLANG_LIBRARIES}" CACHE INTERNAL "Shared libraries to place beside a program")
  return()
endif()

install(FILES "${SPFX_DEP_SOURCE}/include/slang.h" "${SPFX_DEP_SOURCE}/include/slang-deprecated.h"
  "${SPFX_DEP_SOURCE}/include/slang-image-format-defs.h" DESTINATION include)
# Everything SPIR-V output needs. The 100 MB LLVM library is only for running shaders on the CPU.
if(WIN32)
  file(GLOB libraries "${SPFX_DEP_SOURCE}/bin/slang-compiler.dll" "${SPFX_DEP_SOURCE}/bin/slang-glslang*.dll")
elseif(APPLE)
  file(GLOB libraries "${SPFX_DEP_SOURCE}/lib/libslang-compiler.[0-9]*.dylib"
    "${SPFX_DEP_SOURCE}/lib/libslang-glslang-*.dylib")
else()
  file(GLOB libraries "${SPFX_DEP_SOURCE}/lib/libslang-compiler.so.[0-9]*"
    "${SPFX_DEP_SOURCE}/lib/libslang-glslang-*.so")
endif()
if(NOT libraries)
  message(FATAL_ERROR "The Slang package doesn't hold the libraries this recipe expects.")
endif()
install(FILES ${libraries} DESTINATION bin)
