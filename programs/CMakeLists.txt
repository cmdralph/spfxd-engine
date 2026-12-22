# Every folder here is one program with the folder's name. Programs use public headers only.
file(GLOB folders LIST_DIRECTORIES true CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*")
foreach(folder IN LISTS folders)
  get_filename_component(name "${folder}" NAME)
  if(NOT IS_DIRECTORY "${folder}" OR name STREQUAL "schemagen")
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

# Writes the code that comes from schema/. It is built without libspfx, whose sources it writes.
spfx_sources(sources "${CMAKE_CURRENT_SOURCE_DIR}/schemagen" "${PROJECT_SOURCE_DIR}/tools/schemagen"
  "${PROJECT_SOURCE_DIR}/src/base")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/schemagen/main.c")
  add_executable(program_schemagen ${sources})
  set_target_properties(program_schemagen PROPERTIES OUTPUT_NAME schemagen)
  target_include_directories(program_schemagen PRIVATE
    "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/tools")
  target_link_libraries(program_schemagen PRIVATE spfx_flags dep::tomlc17)
  if(UNIX AND NOT APPLE)
    target_link_libraries(program_schemagen PRIVATE m)
  endif()
endif()
