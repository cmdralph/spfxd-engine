if(SPFX_DEP_IMPORT)
  spfx_import(libunibreak LIBS unibreak INCLUDES include)
  return()
endif()

set(src "${SPFX_DEP_SOURCE}/src")
add_library(unibreak STATIC
  "${src}/unibreakbase.c" "${src}/unibreakdef.c" "${src}/linebreak.c" "${src}/linebreakdata.c"
  "${src}/linebreakdef.c" "${src}/graphemebreak.c" "${src}/wordbreak.c" "${src}/emojidef.c"
  "${src}/eastasianwidthdef.c")
install(TARGETS unibreak ARCHIVE DESTINATION lib)
install(FILES "${src}/unibreakbase.h" "${src}/unibreakdef.h" "${src}/linebreak.h" "${src}/graphemebreak.h"
  "${src}/wordbreak.h" DESTINATION include)
