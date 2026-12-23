if(SPFX_DEP_IMPORT)
  spfx_import(tomlc17 LIBS tomlc17 INCLUDES include)
  return()
endif()

add_library(tomlc17 STATIC "${SPFX_DEP_SOURCE}/src/tomlc17.c")
install(TARGETS tomlc17 ARCHIVE DESTINATION lib)
install(FILES "${SPFX_DEP_SOURCE}/src/tomlc17.h" DESTINATION include)
