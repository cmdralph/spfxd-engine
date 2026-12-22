#include "text_util.h"

// Writes a picture for people to look at. The checks only make sure that every size put something on it.
TEST(sample_sheet_from_the_test_fonts) {
  fixture f = {0};
  fixture_open(&f, false);
  add_font(&f, FONT_ARABIC);
  add_font(&f, FONT_KANJI);
  picture p = picture_new(1500, 560);
  picture_sheet(&p, f.txt);
  CHECK(picture_ink(&p) > 1000000);
  picture_save(&p, "text-sheet");
  fixture_close(&f);
}
