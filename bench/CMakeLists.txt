# Every bench/<name>.c is a program that measures one promise from docs/plan.md or docs/modules. `./dev bench`
# runs them one after another in a release build. They are no tests, because a busy machine makes them slow, but
# every build compiles them so that they keep working.
file(GLOB files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.c")
foreach(file IN LISTS files)
  get_filename_component(name "${file}" NAME_WE)
  add_executable(bench_${name} "${file}")
  target_link_libraries(bench_${name} PRIVATE test_private)
endforeach()

# This one exports a game, so it needs the player that goes into it.
if(TARGET bench_empty_game AND TARGET program_player)
  add_dependencies(bench_empty_game program_player)
endif()

# The editor is a program, so what this one measures of it is compiled into it.
spfx_sources(session "${PROJECT_SOURCE_DIR}/programs/editor/session")
target_sources(bench_crowd PRIVATE ${session})
target_include_directories(bench_crowd PRIVATE "${PROJECT_SOURCE_DIR}/programs/editor/session")
