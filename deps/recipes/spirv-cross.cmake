if(SPFX_DEP_IMPORT)
  spfx_import(spirv-cross CXX
    LIBS spirv-cross-c spirv-cross-msl spirv-cross-glsl spirv-cross-core INCLUDES include/spirv_cross)
  return()
endif()

foreach(option CLI ENABLE_TESTS ENABLE_HLSL ENABLE_CPP ENABLE_REFLECT ENABLE_UTIL)
  set(SPIRV_CROSS_${option} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${SPFX_DEP_SOURCE}" spirv-cross)
