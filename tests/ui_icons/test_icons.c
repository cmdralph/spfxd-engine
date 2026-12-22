#include "test.h"
#include "ui/icons.h"

static const char *const names[SPFX_UI_ICON_COUNT] = {
#define NAME(name, shows) [SPFX_UI_ICON_##name] = #name,
    SPFX_UI_ICONS(NAME)
#undef NAME
};

static uint8_t picture[UI_ICON_MAX_PX * UI_ICON_MAX_PX];

static int strongest(int px, int row) {
  int most = 0;
  for (int i = 0; i < px; i++) most = BAS_MAX(most, picture[row * px + i]);
  return most;
}

TEST(every_icon_draws_at_every_size) {
  for (int icon = 1; icon < SPFX_UI_ICON_COUNT; icon++) {
    for (int px = 12; px <= 64; px++) {
      if (!ui_icon_coverage((spfx_ui_icon)icon, px, picture))
        test_fail(__FILE__, __LINE__, "%s", names[icon]);
      int most = 0;
      for (int row = 0; row < px; row++) most = BAS_MAX(most, strongest(px, row));
      if (most < 250) test_fail(__FILE__, __LINE__, "%s at %d is faint: %d", names[icon], px, most);
    }
  }
}

// A shape that touches the edge looks cut off beside the others.
TEST(every_icon_leaves_a_margin) {
  const int px = 64;
  for (int icon = 1; icon < SPFX_UI_ICON_COUNT; icon++) {
    CHECK(ui_icon_coverage((spfx_ui_icon)icon, px, picture));
    int edge = BAS_MAX(strongest(px, 0), strongest(px, px - 1));
    for (int row = 0; row < px; row++)
      edge = BAS_MAX(edge, BAS_MAX(picture[row * px], picture[row * px + px - 1]));
    if (edge) test_fail(__FILE__, __LINE__, "%s reaches the edge", names[icon]);
  }
}

// At least one full row of pixels, and beside it no grey one that would read as a shadow, whatever the size.
TEST(straight_lines_are_sharp) {
  for (int px = 14; px <= 64; px++) {
    CHECK(ui_icon_coverage(SPFX_UI_ICON_DASH, px, picture));
    int full = 0, grey = 0;
    for (int row = 0; row < px; row++) {
      int value = picture[row * px + px / 2];
      if (value > 250)
        full++;
      else if (value > 70)
        grey++;
    }
    if (full < 1 || grey) test_fail(__FILE__, __LINE__, "at %d: %d full rows, %d grey", px, full, grey);
  }
}

TEST(unknown_icons_and_sizes_are_refused) {
  memset(picture, 7, sizeof(picture));
  CHECK(!ui_icon_coverage(SPFX_UI_ICON_CHECK, 0, picture));
  CHECK(!ui_icon_coverage(SPFX_UI_ICON_CHECK, -4, picture));
  CHECK(!ui_icon_coverage(SPFX_UI_ICON_CHECK, UI_ICON_MAX_PX + 1, picture));
  CHECK_INT(picture[0], 7);
  CHECK(!ui_icon_coverage(SPFX_UI_ICON_NONE, 16, picture));
  CHECK(!ui_icon_coverage(SPFX_UI_ICON_COUNT, 16, picture));
  CHECK(!ui_icon_coverage((spfx_ui_icon)-1, 16, picture));
  for (int i = 0; i < 16 * 16; i++) CHECK_INT(picture[i], 0);
  CHECK_INT(picture[16 * 16], 7);
}

TEST(largest_size_fits) {
  CHECK(ui_icon_coverage(SPFX_UI_ICON_GROUP, UI_ICON_MAX_PX, picture));
}
