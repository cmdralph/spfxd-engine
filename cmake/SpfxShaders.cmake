# Cooks .slang files with our own compiler program and puts the containers into a target. For shaders/sprite.slang
# the generated <name>.h declares `extern const unsigned char spfx_shader_sprite[]; extern const size_t
# spfx_shader_sprite_size;`, included as "gen/<name>.h".
include_guard(GLOBAL)

function(spfx_shaders target name)
  if(NOT EXISTS "${PROJECT_SOURCE_DIR}/programs/shaderc/main.c")
    return()
  endif()
  # A folder for each target, because several tests bring shaders under the same name.
  set(gen "${CMAKE_CURRENT_BINARY_DIR}/${target}/gen")
  if(EMSCRIPTEN)
    set(languages essl300)
  elseif(APPLE)
    set(languages msl,glsl410)
  elseif(WIN32)
    set(languages spirv,glsl410)
  else()
    set(languages spirv,glsl410,essl300)
  endif()
  file(GLOB modules CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/shaders/*.slang")
  add_custom_command(OUTPUT "${gen}/${name}.c" "${gen}/${name}.h"
    COMMAND program_shaderc --languages ${languages} --modules "${PROJECT_SOURCE_DIR}/shaders" --out "${gen}/${name}" ${ARGN}
    DEPENDS program_shaderc ${ARGN} ${modules} VERBATIM)
  target_sources(${target} PRIVATE "${gen}/${name}.c" "${gen}/${name}.h")
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${target}")
endfunction()
