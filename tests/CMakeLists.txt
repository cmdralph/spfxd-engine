# spfx_test(<name> SOURCES ... [LINK ...]) builds one program from its tests and runs it as one CTest entry.
add_library(test_main STATIC test_main.c)
target_include_directories(test_main PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_main PRIVATE spfx_flags)

function(spfx_test name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LINK")
  add_executable(test_${name} ${arg_SOURCES} $<TARGET_OBJECTS:test_main>)
  # Tests may reach private headers; programs may not.
  target_include_directories(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(test_${name} PRIVATE spfx_flags spfx ${arg_LINK})
  add_test(NAME ${name} COMMAND test_${name} WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
  set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

spfx_test(base SOURCES base/test_containers.c base/test_math.c base/test_text.c)
spfx_test(platform SOURCES platform/test_jobs.c LINK dep::sdl)
