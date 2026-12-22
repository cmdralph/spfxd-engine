# Every bench/<name>.c is a program that measures one promise from docs/plan.md or docs/modules. `./dev bench`
# runs them one after another in a release build. They are no tests, because a busy machine makes them slow, but
# every build compiles them so that they keep working.
file(GLOB files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.c")
foreach(file IN LISTS files)
  get_filename_component(name "${file}" NAME_WE)
  add_executable(bench_${name} "${file}")
  target_link_libraries(bench_${name} PRIVATE test_private)
endforeach()
