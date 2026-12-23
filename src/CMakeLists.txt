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

# The face used when a system offers none, and in tests that must look the same everywhere.
spfx_embed(spfx txt_builtin_font "${PROJECT_SOURCE_DIR}/assets/fonts/Roboto-Regular.ttf")

# Sources include "gen/engine_shaders.h". spfx.slang is a module the others import, not a shader.
file(GLOB shaders CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/shaders/*.slang")
list(REMOVE_ITEM shaders "${PROJECT_SOURCE_DIR}/shaders/spfx.slang")
spfx_shaders(spfx engine_shaders ${shaders})
