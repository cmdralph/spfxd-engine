# libspfx: everything a finished game ships with.
spfx_sources(sources "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(spfx STATIC ${sources})
add_library(spfx::spfx ALIAS spfx)
target_include_directories(spfx PUBLIC "${PROJECT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(spfx PRIVATE spfx_flags
  dep::sdl dep::luau dep::freetype dep::harfbuzz dep::sheenbidi dep::libunibreak)
if(UNIX AND NOT APPLE)
  target_link_libraries(spfx PUBLIC m)
endif()
