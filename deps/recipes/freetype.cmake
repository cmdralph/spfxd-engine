if(SPFX_DEP_IMPORT)
  spfx_import(freetype LIBS freetype INCLUDES include/freetype2)
  return()
endif()

# Fonts come from the system or from a project, uncompressed. HarfBuzz shapes, FreeType only draws outlines.
foreach(feature ZLIB BZIP2 PNG HARFBUZZ BROTLI)
  set(FT_DISABLE_${feature} ON CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${SPFX_DEP_SOURCE}" freetype)
