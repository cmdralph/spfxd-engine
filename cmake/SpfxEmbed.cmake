# Puts a file into a library as `const unsigned char <symbol>[]` with its length in `const size_t <symbol>_size`.
if(CMAKE_SCRIPT_MODE_FILE)
  file(READ "${INPUT}" bytes HEX)
  file(SIZE "${INPUT}" size)
  string(REGEX REPLACE "(................................)" "\\1\n" bytes "${bytes}")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
  file(WRITE "${OUTPUT}" "#include <stddef.h>\nextern const unsigned char ${SYMBOL}[];\nextern const size_t ${SYMBOL}_size;\n"
    "const unsigned char ${SYMBOL}[] = {\n${bytes}};\nconst size_t ${SYMBOL}_size = ${size};\n")
  return()
endif()
include_guard(GLOBAL)

function(spfx_embed target symbol file)
  set(output "${CMAKE_CURRENT_BINARY_DIR}/embed/${symbol}.c")
  add_custom_command(OUTPUT "${output}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${file}" "-DOUTPUT=${output}" "-DSYMBOL=${symbol}"
      -P "${PROJECT_SOURCE_DIR}/cmake/SpfxEmbed.cmake"
    DEPENDS "${file}" "${PROJECT_SOURCE_DIR}/cmake/SpfxEmbed.cmake" VERBATIM)
  target_sources(${target} PRIVATE "${output}")
endfunction()
