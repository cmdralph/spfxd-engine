#include "text/text.h"

// A web page can't read the fonts installed on a computer.
txt_os_fonts txt_os_fonts_create(spfx_allocator allocator) {
  (void)allocator;
  return (txt_os_fonts){0};
}
