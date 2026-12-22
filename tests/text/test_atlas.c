#include "text_util.h"

static txt_atlas atlas_of(const fixture *f) {
  txt_atlas a;
  txt_atlas_get(f->txt, &a);
  return a;
}

TEST(glyphs_land_on_whole_rows_and_quarter_columns) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, "H", 20, 0, 0);
  txt_glyph a, b, c, d;
  CHECK_INT(txt_layout_glyphs(f.txt, l, 10, 10, &a, 1), 1);
  CHECK_NEAR(a.x, roundf(a.x), 0);
  CHECK_NEAR(a.y, roundf(a.y), 0);
  CHECK_NEAR(a.w, a.uw, 0);
  // An H stands on the baseline and is 1456 of 2048 units high.
  float bottom = a.y + a.h, ascent = txt_layout_size(l).ascent;
  CHECK_NEAR(bottom, 10 + ascent, 0);
  CHECK_NEAR(a.h, 1456 * 20 / 2048.0, 0.8);
  // The same phase one pixel on shares the picture, another phase has its own.
  txt_layout_glyphs(f.txt, l, 11, 10.4f, &b, 1);
  CHECK(b.u == a.u && b.v == a.v);
  CHECK_NEAR(b.x, a.x + 1, 0);
  CHECK_NEAR(b.y, a.y, 0);
  txt_layout_glyphs(f.txt, l, 10.5f, 10, &c, 1);
  CHECK(c.u != a.u || c.v != a.v);
  txt_layout_glyphs(f.txt, l, 10.55f, 10, &d, 1);
  CHECK(d.u == c.u && d.v == c.v);
  // Above 32 px only whole pixels.
  l = lay_out(&f, "H", 33, 0, 0);
  txt_layout_glyphs(f.txt, l, 10, 10, &a, 1);
  txt_layout_glyphs(f.txt, l, 10.3f, 10, &b, 1);
  CHECK(b.u == a.u && b.v == a.v && b.x == a.x);
  fixture_close(&f);
}

TEST(glyphs_beyond_the_capacity_are_counted) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_glyph g[2] = {{0}, {.x = -7}};
  CHECK_INT(txt_layout_glyphs(f.txt, lay_out(&f, "a b c", 20, 0, 0), 0, 0, g, 1), 3); // Spaces draw nothing.
  CHECK_NEAR(g[1].x, -7, 0);
  CHECK_INT(txt_layout_glyphs(f.txt, lay_out(&f, "a", 20, 0, 0), NAN, INFINITY, g, 1), 1);
  CHECK(isfinite((double)g[0].x) && isfinite((double)g[0].y));
  fixture_close(&f);
}

TEST(only_the_changed_part_is_dirty) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_atlas a = atlas_of(&f);
  CHECK_INT(a.width, TXT_ATLAS_MIN);
  CHECK_INT(a.dirty_w, 0);
  txt_glyph g;
  txt_layout_glyphs(f.txt, lay_out(&f, "a", 20, 0, 0), 0, 0, &g, 1);
  a = atlas_of(&f);
  CHECK(a.dirty_x == g.u && a.dirty_y == g.v && a.dirty_w == g.uw && a.dirty_h == g.vh);
  txt_atlas_uploaded(f.txt);
  CHECK_INT(atlas_of(&f).dirty_w, 0);
  txt_layout_glyphs(f.txt, lay_out(&f, "a", 20, 0, 0), 0, 0, &g, 1);
  CHECK_INT(atlas_of(&f).dirty_w, 0);
  fixture_close(&f);
}

// Draws the letters of one size and returns their first glyph.
static txt_glyph draw_size(fixture *f, float px) {
  txt_glyph g[64];
  int count = txt_layout_glyphs(f->txt, lay_out(f, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", px, 0, 0), 0, 0, g, 64);
  CHECK_INT(count, 26);
  return g[0];
}

static void copy_glyph(const txt_atlas *a, const txt_glyph *g, uint8_t *out) {
  for (int y = 0; y < g->vh; y++) memcpy(out + y * g->uw, a->pixels + (g->v + y) * a->width + g->u, g->uw);
}

TEST(the_atlas_grows_once_and_then_starts_over) {
  fixture f = {0};
  fixture_open(&f, false);
  static uint8_t before[256 * 256], after[256 * 256];
  txt_glyph first = draw_size(&f, 100);
  txt_atlas a = atlas_of(&f);
  copy_glyph(&a, &first, before);
  uint32_t epoch = a.epoch;

  float px = 101;
  for (; atlas_of(&f).width == TXT_ATLAS_MIN && px < 300; px++) {
    txt_atlas_uploaded(f.txt);
    draw_size(&f, px);
  }
  a = atlas_of(&f);
  CHECK_INT(a.width, TXT_ATLAS_MAX);
  CHECK_INT(a.height, TXT_ATLAS_MAX);
  CHECK_INT(a.epoch, epoch); // What was recorded stays right,
  txt_glyph again = draw_size(&f, 100);
  CHECK(again.u == first.u && again.v == first.v);
  copy_glyph(&a, &first, after);
  CHECK(!memcmp(before, after, (size_t)first.uw * first.vh));
  CHECK_INT(a.dirty_w, TXT_ATLAS_MAX); // but the new texture needs all of it.

  for (; atlas_of(&f).epoch == epoch && px < 1000; px += 0.5f) {
    txt_atlas_uploaded(f.txt);
    draw_size(&f, BAS_MIN(px, 200) + (px - floorf(px)) + fmodf(px, 7) / 16);
  }
  a = atlas_of(&f);
  CHECK_INT(a.epoch, epoch + 1);
  CHECK_INT(a.width, TXT_ATLAS_MAX);
  CHECK_INT(a.dirty_h, TXT_ATLAS_MAX);
  // Everything still draws, with the same pictures in new places.
  again = draw_size(&f, 100);
  CHECK(again.uw == first.uw && again.vh == first.vh);
  a = atlas_of(&f);
  copy_glyph(&a, &again, after);
  CHECK(!memcmp(before, after, (size_t)first.uw * first.vh));
  CHECK_INT(f.reports, 0);
  fixture_close(&f);
}

TEST(one_text_too_large_for_the_atlas_loses_glyphs_but_ends) {
  fixture f = {0};
  fixture_open(&f, false);
  // 400 different letters at 256 px need several atlases.
  char text[1024];
  int length = 0;
  for (uint32_t c = 0xC0; c < 0x250; c++) length += bas_utf8_encode(c, text + length);
  txt_layout_desc d = {.text = {text, (size_t)length}, .px = 256};
  const txt_layout *l = txt_layout_get(f.txt, &d);
  static txt_glyph g[1024];
  uint32_t epoch = atlas_of(&f).epoch;
  int count = txt_layout_glyphs(f.txt, l, 0, 0, g, 1024);
  CHECK(count > 50 && count < 0x250 - 0xC0);
  CHECK_INT(atlas_of(&f).epoch, epoch + 1);
  CHECK_INT(f.reports, 1);
  CHECK_STR(f.last_code, "text.atlas-full");
  for (int i = 0; i < count; i++)
    CHECK(g[i].u + g[i].uw <= TXT_ATLAS_MAX && g[i].v + g[i].vh <= TXT_ATLAS_MAX);
  // Drawn again, frame after frame, it stays as it is: nothing moves and nothing needs another upload.
  for (int frame = 0; frame < 3; frame++) {
    txt_frame(f.txt);
    txt_atlas_uploaded(f.txt);
    CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, g, 1024), count);
    CHECK_INT(atlas_of(&f).epoch, epoch + 1);
    CHECK_INT(atlas_of(&f).dirty_w, 0);
  }
  CHECK_INT(f.reports, 1);
  // Beside other text it starts over once more at most, and leaves room for that text from then on.
  for (int frame = 0; frame < 6; frame++) {
    txt_frame(f.txt);
    CHECK(txt_layout_glyphs(f.txt, l, 0, 0, g, 1024) > 50);
    txt_glyph label[8];
    CHECK_INT(txt_layout_glyphs(f.txt, lay_out(&f, "Ready", 40, 0, 0), 0, 0, label, 8), 5);
  }
  CHECK(atlas_of(&f).epoch <= epoch + 2);
  fixture_close(&f);
}

TEST(neighbours_in_the_atlas_never_touch) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_glyph g[64];
  int count = txt_layout_glyphs(f.txt, lay_out(&f, "The quick brown fox #@%&{}", 23, 0, 0), 0, 0, g, 64);
  txt_atlas a = atlas_of(&f);
  for (int i = 0; i < count; i++) {
    CHECK(g[i].u > 0 && g[i].v > 0);
    for (int y = -1; y <= g[i].vh; y++) {
      CHECK_INT(a.pixels[(g[i].v + y) * a.width + g[i].u - 1], 0);
      CHECK_INT(a.pixels[(g[i].v + y) * a.width + g[i].u + g[i].uw], 0);
    }
  }
  fixture_close(&f);
}

// Fills with a pattern that starts at *user, and counts its calls by raising that.
static void fill_pattern(void *user, int w, int h, uint8_t *coverage) {
  int *start = user;
  for (int i = 0; i < w * h; i++) coverage[i] = (uint8_t)(*start + i);
  ++*start;
}

static void fill_nothing(void *user, int w, int h, uint8_t *coverage) {
  (void)user;
  for (int i = 0; i < w * h; i++) CHECK_INT(coverage[i], 0);
}

TEST(pictures_are_drawn_once_and_kept) {
  fixture f = {0};
  fixture_open(&f, false);
  int start = 7;
  txt_glyph a, b;
  CHECK(txt_atlas_picture(f.txt, 0x100000010, 20, 12, fill_pattern, &start, &a));
  CHECK(a.uw == 20 && a.vh == 12 && a.w == 20 && a.h == 12 && a.x == 0 && a.y == 0);
  txt_atlas atlas = atlas_of(&f);
  CHECK(atlas.dirty_x == a.u && atlas.dirty_y == a.v && atlas.dirty_w == 20 && atlas.dirty_h == 12);
  CHECK_INT(atlas.pixels[a.v * atlas.width + a.u], 7);
  CHECK_INT(atlas.pixels[(a.v + 1) * atlas.width + a.u + 3], 7 + 23);
  CHECK_INT(atlas.pixels[(a.v - 1) * atlas.width + a.u], 0);

  int calls = f.calls;
  CHECK(txt_atlas_picture(f.txt, 0x100000010, 20, 12, fill_pattern, &start, &b));
  CHECK(!memcmp(&a, &b, sizeof(a)));
  CHECK_INT(start, 8);
  CHECK_INT(f.calls, calls);
  // Either half of the key and the size tell pictures apart.
  CHECK(txt_atlas_picture(f.txt, 0x200000010, 20, 12, fill_pattern, &start, &b));
  CHECK(txt_atlas_picture(f.txt, 0x100000011, 20, 12, fill_pattern, &start, &b));
  CHECK(txt_atlas_picture(f.txt, 0x100000010, 12, 20, fill_pattern, &start, &b));
  CHECK_INT(start, 11);
  CHECK(txt_atlas_picture(f.txt, 1, 5, 5, fill_nothing, NULL, &b));
  fixture_close(&f);
}

TEST(pictures_of_impossible_sizes_are_refused) {
  fixture f = {0};
  fixture_open(&f, false);
  int start = 0;
  int sizes[][2] = {{0, 5}, {5, 0}, {-1, 5}, {TXT_ATLAS_MAX - 1, 5}, {5, TXT_ATLAS_MAX - 1}, {70000, 70000}};
  uint32_t epoch = atlas_of(&f).epoch;
  for (int i = 0; i < BAS_COUNT(sizes); i++) {
    txt_glyph g = {.uw = 9};
    CHECK(!txt_atlas_picture(f.txt, 1, sizes[i][0], sizes[i][1], fill_pattern, &start, &g));
    CHECK_INT(g.uw, 0);
  }
  CHECK_INT(start, 0);
  CHECK_INT(atlas_of(&f).epoch, epoch); // Nothing else was thrown out for them.
  fixture_close(&f);
}

TEST(pictures_come_back_after_the_atlas_starts_over) {
  fixture f = {0};
  fixture_open(&f, false);
  int start = 0;
  txt_glyph icon, large, again;
  CHECK(txt_atlas_picture(f.txt, 1, 16, 16, fill_pattern, &start, &icon));
  txt_glyph letter = draw_size(&f, 20);
  uint32_t epoch = atlas_of(&f).epoch;
  // The largest picture there can be needs the atlas for itself.
  CHECK(txt_atlas_picture(f.txt, 2, TXT_ATLAS_MAX - 2, TXT_ATLAS_MAX - 2, fill_pattern, &start, &large));
  CHECK_INT(atlas_of(&f).epoch, epoch + 1);
  CHECK_INT(start, 2);
  CHECK(txt_atlas_picture(f.txt, 1, 16, 16, fill_pattern, &start, &again));
  CHECK_INT(atlas_of(&f).epoch, epoch + 2);
  CHECK_INT(start, 3);
  txt_atlas a = atlas_of(&f);
  CHECK_INT(a.pixels[again.v * a.width + again.u + 1], 3);
  CHECK_INT(draw_size(&f, 20).uw, letter.uw);
  fixture_close(&f);
}

// ---- Letters remember their place ----

// Draws a text the way a frame does and checks each letter against a copy of the text that remembers nothing:
// the same positions and the same pictures, wherever they lie.
static void check_like_new(fixture *f, fixture *fresh, const char *text, float px, float x) {
  static txt_glyph now[64], plain[64];
  int count = txt_layout_glyphs(f->txt, lay_out(f, text, px, 0, 0), x, 0, now, 64);
  int expected = txt_layout_glyphs(fresh->txt, lay_out(fresh, text, px, 0, 0), x, 0, plain, 64);
  CHECK_INT(count, expected);
  txt_atlas a = atlas_of(f), b = atlas_of(fresh);
  for (int i = 0; i < count && i < expected; i++) {
    const txt_glyph *g = &now[i], *p = &plain[i];
    CHECK(g->x == p->x && g->y == p->y && g->w == p->w && g->h == p->h);
    CHECK(g->uw == p->uw && g->vh == p->vh);
    for (int row = 0; row < g->vh && g->uw == p->uw && g->vh == p->vh; row++)
      if (memcmp(a.pixels + (g->v + row) * a.width + g->u, b.pixels + (p->v + row) * b.width + p->u, g->uw)) {
        test_fail(__FILE__, __LINE__, "letter %d of \"%s\" at %g px has another picture", i, text,
                  (double)px);
        return;
      }
  }
}

// `fresh` is opened anew for each comparison, so it never remembers anything.
static void compare(fixture *f, const char *text, float px, float x) {
  fixture fresh = {0};
  fixture_open(&fresh, false);
  check_like_new(f, &fresh, text, px, x);
  fixture_close(&fresh);
}

TEST(remembered_letters_survive_an_atlas_that_starts_over_within_a_frame) {
  fixture f = {0};
  fixture_open(&f, false);
  // Letters that need most of the atlas, twice over in different sizes, so it starts over between two others.
  char large[512];
  int length = 0;
  for (uint32_t c = 0xC0; c < 0xC0 + 60; c++) length += bas_utf8_encode(c, large + length);
  static txt_glyph many[128];
  int restarts = 0;
  for (int frame = 0; frame < 6; frame++) {
    txt_frame(f.txt);
    compare(&f, "Ready, steady", 20, 0);
    uint32_t epoch = atlas_of(&f).epoch;
    txt_layout_desc d = {.text = {large, (size_t)length}, .px = 230 + (float)frame};
    CHECK(txt_layout_glyphs(f.txt, txt_layout_get(f.txt, &d), 0, 0, many, 128) > 0);
    restarts += atlas_of(&f).epoch != epoch;
    // Something else takes the first places of the new atlas, where the old text had its own.
    compare(&f, "ydaetS", 21, 0);
    compare(&f, "Ready, steady", 20, 0);
  }
  CHECK(restarts > 0);
  CHECK_INT(f.reports, 0);
  fixture_close(&f);
}

TEST(remembered_letters_follow_size_scale_and_phase) {
  fixture f = {0};
  fixture_open(&f, false);
  for (int round = 0; round < 2; round++) {
    for (int phase = 0; phase < 4; phase++) compare(&f, "Phase", 20, 0.25f * (float)phase);
    compare(&f, "Phase", 40, 0); // Another scale factor of the display.
    compare(&f, "Phase", 20, 0);
    compare(&f, "Phase", 2.0f * TXT_GLYPH_MAX_PX, 0); // Made smaller than shown.
    compare(&f, "Phase", TXT_GLYPH_MAX_PX, 0);
  }
  fixture_close(&f);
}

TEST(a_block_used_again_for_another_text_remembers_nothing_of_the_first) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *first = lay_out(&f, "abcdefgh", 20, 0, 0);
  compare(&f, "abcdefgh", 20, 0);
  bool reused = false;
  for (int frame = 0; frame < 2000 && !reused; frame++) {
    txt_frame(f.txt);
    char text[16];
    snprintf(text, sizeof(text), "hgfe%04d", frame);
    reused = lay_out(&f, text, 20, 0, 0) == first;
    compare(&f, text, 20, 0);
  }
  CHECK(reused);
  fixture_close(&f);
}
