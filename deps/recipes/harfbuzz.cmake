if(SPFX_DEP_IMPORT)
  spfx_import(harfbuzz CXX LIBS harfbuzz INCLUDES include/harfbuzz)
  return()
endif()

# The single-file build with its own font functions; HarfBuzz reads metrics itself, so it doesn't need FreeType.
add_library(harfbuzz STATIC "${SPFX_DEP_SOURCE}/src/harfbuzz.cc")
target_compile_definitions(harfbuzz PRIVATE HB_NO_FALLBACK_SHAPE HB_NO_BUFFER_SERIALIZE HB_NO_BUFFER_VERIFY)
if(NOT WIN32)
  target_compile_options(harfbuzz PRIVATE -fno-exceptions -fno-rtti -fno-threadsafe-statics)
  target_compile_definitions(harfbuzz PRIVATE HAVE_PTHREAD)
endif()
install(TARGETS harfbuzz ARCHIVE DESTINATION lib)
install(DIRECTORY "${SPFX_DEP_SOURCE}/src/" DESTINATION include/harfbuzz FILES_MATCHING PATTERN "hb*.h"
  PATTERN "OT" EXCLUDE PATTERN "graph" EXCLUDE PATTERN "rust" EXCLUDE PATTERN "wasm" EXCLUDE)
