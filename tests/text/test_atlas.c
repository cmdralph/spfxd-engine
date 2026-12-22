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
  txt_layout_glyphs(f.txt, l, 0, 0, g, 1024);
  CHECK_INT(f.reports, 1);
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
