# Every folder here is one test program over the files inside it, and one CTest entry of the same name.
add_library(test_main OBJECT test_main.c image_compare.c)
target_include_directories(test_main PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_main PRIVATE spfx_flags dep::sdl)

# Programs may only use public headers. Tests may also reach the private ones.
add_library(test_private INTERFACE)
target_include_directories(test_private INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/tools")
target_link_libraries(test_private INTERFACE spfx_flags spfx_tools spfx
  dep::sdl dep::luau_tools dep::freetype dep::harfbuzz dep::tomlc17)

file(GLOB folders LIST_DIRECTORIES true CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*")
foreach(folder IN LISTS folders)
  get_filename_component(name "${folder}" NAME)
  if(NOT IS_DIRECTORY "${folder}" OR name STREQUAL "data")
    continue()
  endif()
  spfx_sources(sources "${folder}")
  if(NOT sources)
    continue()
  endif()
  add_executable(test_${name} ${sources} $<TARGET_OBJECTS:test_main>)
  target_link_libraries(test_${name} PRIVATE test_private)
  if(name MATCHES "^session(_files)?$") # The editor is a program, so its session is compiled into its tests.
    spfx_sources(session "${PROJECT_SOURCE_DIR}/programs/editor/session")
    target_sources(test_${name} PRIVATE ${session})
    target_include_directories(test_${name} PRIVATE "${PROJECT_SOURCE_DIR}/programs/editor/session")
  endif()
  if(name STREQUAL "session_files") # What concerns files and problems, with the same project and hands.
    target_sources(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/session/support.c")
  endif()
  if(name MATCHES "^((slice|scene|pictures)_)?editor$") # The same for its screen.
    spfx_sources(session "${PROJECT_SOURCE_DIR}/programs/editor/session")
    spfx_sources(look "${PROJECT_SOURCE_DIR}/programs/editor/look")
    target_sources(test_${name} PRIVATE ${session} ${look})
    target_include_directories(test_${name} PRIVATE "${PROJECT_SOURCE_DIR}/programs/editor")
  endif()
  if(name MATCHES "^(slice|scene|pictures)_editor$") # Use the editor with the same hands and eyes as its own test.
    target_sources(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/editor/support.c")
  endif()
  file(GLOB shaders CONFIGURE_DEPENDS "${folder}/*.slang")
  if(shaders)
    spfx_shaders(test_${name} test_shaders ${shaders})
  endif()
  add_test(NAME ${name} COMMAND test_${name} WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
  set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "SPFX_TEST_OUTPUT=${CMAKE_BINARY_DIR}/test-output")
endforeach()
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/test-output")

# These two run the finished programs.
if(TARGET test_commands)
  add_dependencies(test_commands program_spfx)
endif()
if(TARGET test_export_app)
  add_dependencies(test_export_app program_player)
endif()

# Every public header must compile alone, in C and in C++.
file(GLOB_RECURSE headers RELATIVE "${PROJECT_SOURCE_DIR}/include" CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/include/*.h")
set(sources)
foreach(header IN LISTS headers)
  string(REGEX REPLACE "[/.]" "_" name "${header}")
  foreach(language c cpp)
    set(file "${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.${language}")
    file(CONFIGURE OUTPUT "${file}" CONTENT "#include <${header}>\nextern int spfx_header_check;\n" @ONLY)
    list(APPEND sources "${file}")
  endforeach()
endforeach()
add_library(header_check OBJECT ${sources})
target_include_directories(header_check PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(header_check PRIVATE spfx_flags)
