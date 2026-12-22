# Small real projects that use the engine the way somebody outside it would: public headers only.

# The plain C program that plays examples/lantern. It links libspfx_tools only so that it can play the project
# straight from its folder, with saved changes showing at once; a game that ships a pack needs libspfx alone.
spfx_sources(sources "${CMAKE_CURRENT_SOURCE_DIR}/lantern_c")
add_executable(example_lantern ${sources})
set_target_properties(example_lantern PROPERTIES OUTPUT_NAME "lantern")
target_link_libraries(example_lantern PRIVATE spfx_flags spfx_tools spfx)

# The acceptance test starts the finished programs. tests/ comes after this folder, so the rule waits until
# its targets exist.
function(lantern_slice_needs)
  if(TARGET test_slice)
    add_dependencies(test_slice example_lantern)
    foreach(program IN ITEMS program_player program_spfx)
      if(TARGET ${program})
        add_dependencies(test_slice ${program})
      endif()
    endforeach()
  endif()
endfunction()
cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL lantern_slice_needs)
