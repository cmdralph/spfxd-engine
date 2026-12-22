# libspfx_tools: what making a game needs and playing it doesn't.
spfx_sources(sources "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(spfx_tools STATIC ${sources})
add_library(spfx::tools ALIAS spfx_tools)
target_include_directories(spfx_tools PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(spfx_tools PUBLIC spfx PRIVATE spfx_flags
  dep::sdl dep::luau_tools dep::tomlc17 dep::wuffs dep::cgltf dep::spirv-cross dep::slang)
