# libspfx: everything a finished game ships with.
add_library(spfx STATIC
  base/containers.c
  base/math.c
  base/memory.c
  base/text.c
  platform/jobs.c)
add_library(spfx::spfx ALIAS spfx)
target_include_directories(spfx PUBLIC "${PROJECT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(spfx PRIVATE spfx_flags dep::sdl)
if(UNIX AND NOT APPLE)
  target_link_libraries(spfx PUBLIC m)
endif()
