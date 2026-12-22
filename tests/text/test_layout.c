#include "text_util.h"

#define GEO "\u10D0" // A Georgian letter. The bundled face has none, so it's a box of exactly 0.6 em.

// At 32 px one unit of the bundled face, which has 2048 to the em, is 1/64 px: widths are exact.
TEST(sizes_come_from_the_font) {
  fixture f = {0};
  fixture_open(&f, false);
  CHECK_NEAR(width_of(&f, "n", 32), 1131 / 64.0, 1e-4);
  CHECK_NEAR(width_of(&f, "nnn", 32), 3 * 1131 / 64.0, 1e-4);
  CHECK_NEAR(width_of(&f, "n n", 32), (2 * 1131 + 508) / 64.0, 1e-4);
  txt_size size = txt_layout_size(lay_out(&f, "n", 32, 0, 0));
  CHECK_NEAR(size.ascent, 30, 0);      // 1900 / 64 = 29.7
  CHECK_NEAR(size.line_height, 38, 0); // and 500 / 64 = 7.8 below.
  CHECK_NEAR(size.capitals, 1456 / 64.0, 1e-4);
  CHECK_NEAR(size.height, 38, 0);
  CHECK_INT(size.lines, 1);
  CHECK(!size.cut);
  fixture_close(&f);
}

TEST(empty_text_still_has_a_line) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_size size = txt_layout_size(lay_out(&f, "", 32, 0, 0));
  CHECK_NEAR(size.width, 0, 0);
  CHECK_NEAR(size.line_height, 38, 0);
  CHECK_NEAR(size.capitals, 1456 / 64.0, 1e-4);
  CHECK_INT(size.lines, 1);
  txt_layout_desc none = {.px = 32};
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &none)).height, 38, 0);
  fixture_close(&f);
}

TEST(damaged_sizes_count_as_zero) {
  fixture f = {0};
  fixture_open(&f, false);
  float bad[] = {0, -12, NAN, -INFINITY, INFINITY};
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    const txt_layout *l = lay_out(&f, "abc", bad[i], TXT_WRAP, bad[i]);
    txt_size size = txt_layout_size(l);
    CHECK_NEAR(size.width, 0, 0);
    CHECK_NEAR(size.height, 0, 0);
    CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, NULL, 0), 0);
    CHECK(txt_layout_hit(l, NAN, NAN).byte <= 3);
  }
  fixture_close(&f);
}

// At 32 px the font's own line is 38 px high with its baseline at 30.
TEST(line_height_is_split_above_and_below) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_layout_desc d = {.text = SPFX_STR("n\nn"), .px = 32, .flags = TXT_WRAP, .line_height = 48};
  const txt_layout *l = txt_layout_get(f.txt, &d);
  txt_size size = txt_layout_size(l);
  CHECK_NEAR(size.line_height, 48, 0);
  CHECK_NEAR(size.ascent, 35, 0);
  CHECK_NEAR(size.height, 96, 0);
  txt_glyph own[2], wide[2], tight[2];
  txt_layout_glyphs(f.txt, lay_out(&f, "n\nn", 32, TXT_WRAP, 0), 0, 0, own, 2);
  CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, wide, 2), 2);
  CHECK_NEAR(wide[0].y, own[0].y + 5, 0);
  CHECK_NEAR(wide[1].y, wide[0].y + 48, 0);
  // The caret, clicks and selections use the same lines.
  spfx_rect caret = txt_layout_caret(l, (txt_pos){2, false}), r[2];
  CHECK_NEAR(caret.y, 48, 0);
  CHECK_NEAR(caret.h, 48, 0);
  CHECK_INT(txt_layout_hit(l, 0, 47).byte, 0);
  CHECK_INT(txt_layout_hit(l, 0, 49).byte, 2);
  CHECK_INT(txt_layout_rects(l, 0, 3, r, 2), 2);
  CHECK_NEAR(r[1].y, 48, 0);
  CHECK_NEAR(r[1].h, 48, 0);

  // Lower than the font's: the lines overlap and stay centred.
  d.line_height = 20;
  l = txt_layout_get(f.txt, &d);
  CHECK_NEAR(txt_layout_size(l).height, 40, 0);
  CHECK_NEAR(txt_layout_size(l).ascent, 21, 0);
  CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, tight, 2), 2);
  CHECK_NEAR(tight[1].y, tight[0].y + 20, 0);
  // Baselines need whole pixels, and a line at least one.
  d.line_height = 47.6f;
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).line_height, 48, 0);
  d.line_height = 0.1f;
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).line_height, 1, 0);
  float bad[] = {0, -5, NAN, INFINITY, -INFINITY};
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    d.line_height = bad[i];
    CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).line_height, 38, 0);
  }
  d.line_height = 48;
  d.px = 0;
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).height, 0, 0);
  // Large text is made smaller and scaled up, but its lines are given in final pixels.
  d.px = 1024;
  d.line_height = 1500;
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).line_height, 1500, 0);
  fixture_close(&f);
}

TEST(large_text_is_scaled_up) {
  fixture f = {0};
  fixture_open(&f, false);
  CHECK_NEAR(width_of(&f, "n", 1024), 1131 / 2.0, 0.1);
  txt_glyph g[2];
  int count = txt_layout_glyphs(f.txt, lay_out(&f, "nn", 1024, 0, 0), 0, 0, g, 2);
  CHECK_INT(count, 2);
  CHECK(g[0].vh < 256 && g[0].h > 512 && g[0].h < 600);
  CHECK_INT(g[0].u, g[1].u); // One picture serves both.
  fixture_close(&f);
}

static const char *line_text(const txt_layout *l, const char *text, int line, char *out) {
  float height = txt_layout_size(l).line_height, goal = -1;
  txt_pos at = txt_layout_hit(l, 0, height * ((float)line + 0.5f));
  uint32_t from = txt_layout_move(l, at, TXT_LINE_START, &goal).byte;
  uint32_t to = txt_layout_move(l, at, TXT_LINE_END, &goal).byte;
  memcpy(out, text + from, to - from);
  out[to - from] = 0;
  return out;
}

TEST(wrapping_breaks_at_words) {
  fixture f = {0};
  fixture_open(&f, false);
  char line[64];
  const char *text = "one two three";
  // Exactly the measured width must be enough.
  const txt_layout *l = lay_out(&f, text, 20, TXT_WRAP, width_of(&f, "one two", 20));
  CHECK_INT(txt_layout_size(l).lines, 2);
  CHECK_STR(line_text(l, text, 0, line), "one two");
  CHECK_STR(line_text(l, text, 1, line), "three");
  CHECK_NEAR(txt_layout_size(l).width, width_of(&f, "one two", 20), 0.01);
  l = lay_out(&f, text, 20, TXT_WRAP, width_of(&f, "one two", 20) - 1);
  CHECK_STR(line_text(l, text, 0, line), "one");
  CHECK_STR(line_text(l, text, 1, line), "two");
  l = lay_out(&f, text, 20, 0, 10);
  CHECK_INT(txt_layout_size(l).lines, 1);
  CHECK(!txt_layout_size(l).cut);
  fixture_close(&f);
}

TEST(wrapping_breaks_long_words_and_always_moves_on) {
  fixture f = {0};
  fixture_open(&f, false);
  char line[64];
  const char *text = "nnnnnnn";
  const txt_layout *l = lay_out(&f, text, 32, TXT_WRAP, 40); // Two of 17.7 px fit.
  CHECK_INT(txt_layout_size(l).lines, 4);
  CHECK_STR(line_text(l, text, 0, line), "nn");
  CHECK_STR(line_text(l, text, 3, line), "n");
  CHECK_INT(txt_layout_size(lay_out(&f, text, 32, TXT_WRAP, 1)).lines, 7);
  fixture_close(&f);
}

TEST(newlines_break_only_when_wrapping) {
  fixture f = {0};
  fixture_open(&f, false);
  CHECK_INT(txt_layout_size(lay_out(&f, "a\nb\r\nc\u2028d", 20, TXT_WRAP, 0)).lines, 4);
  CHECK_INT(txt_layout_size(lay_out(&f, "a\n", 20, TXT_WRAP, 0)).lines, 2);
  CHECK_INT(txt_layout_size(lay_out(&f, "\n\n", 20, TXT_WRAP, 0)).lines, 3);
  CHECK_INT(txt_layout_size(lay_out(&f, "a\nb", 20, 0, 0)).lines, 1);
  CHECK_NEAR(width_of(&f, "a\nb", 20), width_of(&f, "a b", 20), 0.01);
  CHECK_NEAR(width_of(&f, "a\tb", 20), width_of(&f, "a b", 20), 0.01);
  fixture_close(&f);
}

TEST(an_ellipsis_marks_cut_text) {
  fixture f = {0};
  fixture_open(&f, false);
  float dots = 1370 / 64.0f, n = 1131 / 64.0f;
  const txt_layout *l = lay_out(&f, "nnnnnn", 32, TXT_ELLIPSIS, 3 * n + dots);
  txt_size size = txt_layout_size(l);
  CHECK(size.cut);
  CHECK_NEAR(size.width, 3 * n + dots, 0.01);
  txt_glyph g[8];
  CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, g, 8), 4);
  // The caret can't go behind what is hidden.
  CHECK_NEAR(txt_layout_caret(l, (txt_pos){6, false}).x, 3 * n, 0.01);
  CHECK_INT(txt_layout_hit(l, 1000, 0).byte, 3);
  // No space is left hanging before the dots.
  CHECK_NEAR(txt_layout_size(lay_out(&f, "nn nn", 32, TXT_ELLIPSIS, 2 * n + 10 + dots)).width, 2 * n + dots,
             0.01);
  // Text that fits is left alone, and so is everything without the flag.
  CHECK(!txt_layout_size(lay_out(&f, "nnn", 32, TXT_ELLIPSIS, 3 * n)).cut);
  // A space or newline at the end is not something worth cutting a name for, and stays inside the width.
  static const char *const trailing[] = {"nnn ", "nnn\n", "nnn    "};
  for (int i = 0; i < BAS_COUNT(trailing); i++) {
    const txt_layout *fits = lay_out(&f, trailing[i], 32, TXT_ELLIPSIS, 3 * n + 1);
    CHECK(!txt_layout_size(fits).cut);
    CHECK_INT(txt_layout_glyphs(f.txt, fits, 0, 0, g, 8), 3);
    CHECK_NEAR(txt_layout_size(fits).width, 3 * n + 1, 0.01);
  }
  // Too narrow even for the dots: they are still shown.
  CHECK_NEAR(txt_layout_size(lay_out(&f, "nnn", 32, TXT_ELLIPSIS, 1)).width, dots, 0.01);
  fixture_close(&f);
}

TEST(max_lines_cuts_wrapped_text) {
  fixture f = {0};
  fixture_open(&f, false);
  float n = 1131 / 64.0f;
  txt_layout_desc d = {
      .text = SPFX_STR("nn nn nn nn"), .px = 32, .flags = TXT_WRAP, .max_width = 2 * n + 1, .max_lines = 2};
  txt_size size = txt_layout_size(txt_layout_get(f.txt, &d));
  CHECK_INT(size.lines, 2);
  CHECK(size.cut);
  CHECK_NEAR(size.width, 2 * n, 0.01);
  d.flags |= TXT_ELLIPSIS;
  size = txt_layout_size(txt_layout_get(f.txt, &d));
  CHECK_INT(size.lines, 2);
  CHECK_NEAR(size.width, 2 * n, 0.01);
  d.max_lines = 4;
  CHECK(!txt_layout_size(txt_layout_get(f.txt, &d)).cut);
  d.max_lines = -1;
  CHECK_INT(txt_layout_size(txt_layout_get(f.txt, &d)).lines, 4);
  // Only a trailing newline is left over: nothing worth marking.
  d = (txt_layout_desc){.text = SPFX_STR("nn\n"), .px = 32, .flags = TXT_WRAP | TXT_ELLIPSIS, .max_lines = 1};
  size = txt_layout_size(txt_layout_get(f.txt, &d));
  CHECK_INT(size.lines, 1);
  CHECK(!size.cut);
  fixture_close(&f);
}

TEST(very_long_text_is_cut) {
  fixture f = {0};
  fixture_open(&f, false);
  static char text[TXT_PARAGRAPH_MAX_BYTES + 100];
  memset(text, 'n', sizeof(text));
  txt_layout_desc d = {.text = {text, TXT_LINE_MAX_BYTES}, .px = 32};
  CHECK(!txt_layout_size(txt_layout_get(f.txt, &d)).cut);
  d.text.len = sizeof(text);
  txt_size size = txt_layout_size(txt_layout_get(f.txt, &d));
  CHECK(size.cut);
  CHECK_NEAR(size.width, TXT_LINE_MAX_BYTES * 1131 / 64.0, 1);
  d.flags = TXT_WRAP | TXT_ELLIPSIS;
  d.max_width = 1000;
  size = txt_layout_size(txt_layout_get(f.txt, &d));
  CHECK(size.cut);
  CHECK(size.width <= 1000.1f);
  CHECK_INT(size.lines, (TXT_PARAGRAPH_MAX_BYTES + 55) / 56); // 56 of 17.67 px to a line.
  fixture_close(&f);
}

TEST(broken_bytes_show_as_replacement_characters) {
  fixture f = {0};
  fixture_open(&f, false);
  CHECK_NEAR(width_of(&f, "\xff\xc3", 32), 2 * width_of(&f, "\uFFFD", 32), 0.01);
  CHECK_NEAR(width_of(&f, "\x01", 32), width_of(&f, "\uFFFD", 32), 0.01);
  spfx_str nul = {"a\0b", 3};
  const txt_layout *l = txt_layout_get(f.txt, &(txt_layout_desc){.text = nul, .px = 32});
  CHECK_NEAR(txt_layout_size(l).width, width_of(&f, "a\uFFFDb", 32), 0.01);
  CHECK_INT(txt_layout_hit(l, 1000, 0).byte, 3);
  fixture_close(&f);
}

TEST(passwords_show_one_bullet_per_character) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, "pa e\u0301\u05D0", 32, TXT_PASSWORD, 0);
  float bullet = 691 / 64.0f;
  CHECK_NEAR(txt_layout_size(l).width, 5 * bullet, 0.01);
  // Offsets are those of the real text.
  CHECK_NEAR(txt_layout_caret(l, (txt_pos){6, false}).x, 4 * bullet, 0.01);
  CHECK_INT(txt_layout_hit(l, 3.1f * bullet, 0).byte, 3);
  // Moving by word mustn't tell where the words are.
  CHECK_INT(txt_layout_move(l, (txt_pos){0}, TXT_WORD_RIGHT, NULL).byte, 8);
  fixture_close(&f);
}

TEST(direction_controls_can_be_shown) {
  fixture f = {0};
  fixture_open(&f, false);
  // "exe" seems to end in "txt" once the override turns it around.
  const char *name = "a\u202Etxt.exe";
  const txt_layout *hidden = lay_out(&f, name, 32, 0, 0);
  CHECK_NEAR(txt_layout_size(hidden).width, width_of(&f, "a", 32) + width_of(&f, "txt.exe", 32), 1.5);
  CHECK(txt_layout_caret(hidden, (txt_pos){5, false}).x > txt_layout_caret(hidden, (txt_pos){9, false}).x);
  const txt_layout *shown = lay_out(&f, name, 32, TXT_SHOW_CONTROLS, 0);
  CHECK_NEAR(txt_layout_size(shown).width, width_of(&f, "a[RLO]txt.exe", 32), 0.01);
  CHECK(txt_layout_caret(shown, (txt_pos){5, false}).x < txt_layout_caret(shown, (txt_pos){9, false}).x);
  // The mark is one step for the caret.
  CHECK_INT(txt_layout_move(shown, (txt_pos){1}, TXT_RIGHT, NULL).byte, 4);
  fixture_close(&f);
}

TEST(repeated_texts_come_from_the_cache_without_allocating) {
  fixture f = {0};
  fixture_open(&f, false);
  const char *texts[] = {"Player", "Speed 240", GEO GEO, "\u05D0\u05D1 mixed", ""};
  const txt_layout *first[BAS_COUNT(texts)];
  txt_glyph g[32];
  int calls = 0;
  for (int frame = 0; frame < 500; frame++) {
    txt_frame(f.txt);
    for (int i = 0; i < BAS_COUNT(texts); i++) {
      const txt_layout *l = lay_out(&f, texts[i], 13, TXT_WRAP, 200);
      if (!frame) first[i] = l;
      CHECK(l == first[i]);
      txt_layout_glyphs(f.txt, l, 3.25f, 7, g, BAS_COUNT(g));
    }
    if (!frame) calls = f.calls;
  }
  CHECK_INT(f.calls, calls);
  fixture_close(&f);
}

TEST(a_changing_number_stops_allocating) {
  fixture f = {0};
  fixture_open(&f, false);
  int calls = 0;
  for (int frame = 0; frame < 2000; frame++) {
    if (frame == 1000) calls = f.calls;
    txt_frame(f.txt);
    char text[32];
    snprintf(text, sizeof(text), "Score %05d", frame % 1000 * 7);
    txt_glyph g[32];
    txt_layout_glyphs(f.txt, lay_out(&f, text, 16, TXT_TABULAR, 0), 10, 10, g, BAS_COUNT(g));
  }
  CHECK_INT(f.calls, calls);
  fixture_close(&f);
}

TEST(every_part_of_the_description_makes_a_different_layout) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_layout_desc base = {.text = SPFX_STR("abc def"), .px = 20, .flags = TXT_WRAP, .max_width = 50};
  txt_layout_desc other[8];
  for (int i = 0; i < BAS_COUNT(other); i++) other[i] = base;
  other[0].text = SPFX_STR("abc deg");
  other[1].px = 21;
  other[2].flags |= TXT_TABULAR;
  other[3].max_width = 51;
  other[4].max_lines = 1;
  other[5].language = "ja";
  other[6].weight = 700;
  other[7].line_height = 40;
  const txt_layout *l = txt_layout_get(f.txt, &base);
  for (int i = 0; i < BAS_COUNT(other); i++) CHECK(txt_layout_get(f.txt, &other[i]) != l);
  CHECK(txt_layout_get(f.txt, &base) == l);
  // Without wrapping or dots the width changes nothing.
  CHECK(lay_out(&f, "abc", 20, 0, 50) == lay_out(&f, "abc", 20, 0, 60));
  fixture_close(&f);
}

TEST(unused_layouts_are_given_back) {
  fixture f = {0};
  fixture_open(&f, false);
  static char text[60000];
  memset(text, 'n', sizeof(text));
  txt_layout_get(f.txt, &(txt_layout_desc){.text = {text, sizeof(text)}, .px = 20, .flags = TXT_WRAP});
  txt_frame(f.txt);
  long long held = f.bytes;
  for (int i = 0; i < 300; i++) txt_frame(f.txt);
  CHECK(f.bytes < held - 1000000);
  fixture_close(&f);
}

TEST(memory_of_layouts_of_many_sizes_is_given_back) {
  fixture f = {0};
  fixture_open(&f, false);
  static char text[20000];
  memset(text, 'n', sizeof(text));
  long long before = f.bytes;
  for (int i = 0; i < 600; i++) {
    if (i % 50 == 0) txt_frame(f.txt);
    size_t length = 200 + (size_t)i * 33;
    txt_layout_get(f.txt, &(txt_layout_desc){.text = {text, length}, .px = 20, .flags = TXT_WRAP});
  }
  for (int i = 0; i < 1000; i++) txt_frame(f.txt);
  // What is left is room to work in for the longest of them, not the layouts.
  CHECK(f.bytes - before < 4 << 20);
  fixture_close(&f);
}
