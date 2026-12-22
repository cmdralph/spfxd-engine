if(SPFX_DEP_IMPORT)
  spfx_import(freetype LIBS freetype INCLUDES include/freetype2)
  if(APPLE)
    # Reads Apple's own outline format, which the system's Chinese font needs. New in macOS 15.4, so it's weak.
    find_library(SPFX_HVF NAMES hvf)
    if(SPFX_HVF)
      target_link_libraries(dep::freetype INTERFACE "-Wl,-weak-lhvf")
    endif()
  endif()
  return()
endif()

# Fonts come from the system or from a project, uncompressed. HarfBuzz shapes, FreeType only draws outlines.
foreach(feature ZLIB BZIP2 PNG HARFBUZZ BROTLI)
  set(FT_DISABLE_${feature} ON CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${SPFX_DEP_SOURCE}" freetype)
