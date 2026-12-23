// Shared by the text tests: a counting heap, test fonts, and a font provider that works from a list.
#ifndef TEXT_UTIL_H
#define TEXT_UTIL_H

#include "test.h"
#include "text/text.h"

extern const unsigned char txt_builtin_font[];
extern const size_t txt_builtin_font_size;

#define FONT_ARABIC     "tests/data/fonts/Qahiri-Regular.ttf"
#define FONT_DEVANAGARI "tests/data/fonts/NotoSansDevanagari-vowels.ttf"
#define FONT_KANJI      "tests/data/fonts/Mplus1p-six-kanji.ttf"
#define FONT_ONE        "tests/data/fonts/TestVRTR-Regular.otf"
#define FONT_VARIABLE   "tests/data/fonts/Roboto-Variable.abc.ttf"
#define FONT_EMOJI      "tests/data/fonts/NotoColorEmoji.subset.ttf"

typedef struct fixture {
  long long bytes; // Outstanding.
  int calls;       // Of the allocator that took memory.
  int reports;
  char last_code[64];
  // Files the fake system offers for any character, in this order, and what it was asked.
  const char *offers[4];
  const char *ui_face;
  bool repeats; // Offers the last file again and again.
  int asked, destroyed;
  uint64_t now, ask_costs; // The text system's clock, in ns, and what each question to the fake adds to it.
  uint32_t asked_for[8];   // The first request of each cluster: its first code point.
  int asked_for_count;
  txt_system *txt;
} fixture;

// Starts a system over the bundled face; `system_fonts` adds the fake provider.
void fixture_open(fixture *f, bool system_fonts);
void fixture_open_with(fixture *f, txt_os_fonts os);
// Ends it and checks that no memory is left.
void fixture_close(fixture *f);

txt_font add_font(fixture *f, const char *path);
const txt_layout *lay_out(fixture *f, const char *text, float px, uint32_t flags, float max_width);
float width_of(fixture *f, const char *text, float px);

// A grey picture to look at: dark text on a light ground, blended as the UI's painter does.
typedef struct picture {
  uint8_t *grey;
  int width, height;
} picture;
picture picture_new(int width, int height);
void picture_text(picture *p, txt_system *txt, const txt_layout_desc *desc, float x, float y);
// Draws the sample sheet: Latin in the sizes a UI uses at scale 1 and 2, then Arabic, Japanese and Hebrew.
void picture_sheet(picture *p, txt_system *txt);
long picture_ink(const picture *p);
// Writes <name>.bmp into the folder named by SPFX_TEST_OUTPUT, if there is one, and frees the picture.
void picture_save(picture *p, const char *name);

#endif
