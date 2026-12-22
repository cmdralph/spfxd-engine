# Every folder here is one program with the folder's name. Programs use public headers only. The two that write
# parts of the engine library are built without it, from the sources they need.
file(GLOB folders LIST_DIRECTORIES true CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*")
foreach(folder IN LISTS folders)
  get_filename_component(name "${folder}" NAME)
  if(NOT IS_DIRECTORY "${folder}" OR name MATCHES "^(schemagen|shaderc)$")
    continue()
  endif()
  if(NOT EXISTS "${folder}/main.c")
    continue()
  endif()
  spfx_sources(sources "${folder}")
  if(NOT sources)
    continue()
  endif()
  add_executable(program_${name} ${sources})
  set_target_properties(program_${name} PROPERTIES OUTPUT_NAME "${name}")
  target_link_libraries(program_${name} PRIVATE spfx_flags spfx_tools spfx)
endforeach()
if(TARGET program_editor) # Its two halves include each other by folder: "session/session.h".
  target_include_directories(program_editor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/editor")
endif()

function(build_program name)
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${name}/main.c")
    return()
  endif()
  cmake_parse_arguments(arg "" "" "SOURCES;LIBRARIES" ${ARGN})
  spfx_sources(sources "${CMAKE_CURRENT_SOURCE_DIR}/${name}" "${PROJECT_SOURCE_DIR}/src/base" ${arg_SOURCES})
  add_executable(program_${name} ${sources})
  set_target_properties(program_${name} PROPERTIES OUTPUT_NAME "${name}")
  target_include_directories(program_${name} PRIVATE
    "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/tools")
  target_link_libraries(program_${name} PRIVATE spfx_flags ${arg_LIBRARIES})
  if(UNIX AND NOT APPLE)
    target_link_libraries(program_${name} PRIVATE m)
  endif()
endfunction()

# Writes the code that comes from schema/.
build_program(schemagen SOURCES "${PROJECT_SOURCE_DIR}/tools/schemagen" LIBRARIES dep::tomlc17)

# Compiles shaders/ into the containers the engine library embeds.
build_program(shaderc SOURCES "${PROJECT_SOURCE_DIR}/tools/shader" LIBRARIES dep::sdl dep::spirv-cross dep::slang)
