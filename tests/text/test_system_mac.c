#include "text_util.h"

// The only tests that use the fonts of the machine they run on, so they check no exact sizes.
static void open_real(fixture *f) {
  fixture_open_with(f, txt_os_fonts_create((spfx_allocator){0}));
}

TEST(mac_ui_faces_load_in_every_weight) {
  fixture bundled = {0}, f = {0};
  fixture_open(&bundled, false);
  open_real(&f);
  const char *text = "Player speed 240";
  float regular = width_of(&f, text, 13);
  CHECK(fabsf(regular - width_of(&bundled, text, 13)) > 0.5f); // Not the bundled face.
  txt_layout_desc d = {.text = {text, strlen(text)}, .px = 13, .points = 13, .weight = 700};
  CHECK(txt_layout_size(txt_layout_get(f.txt, &d)).width > regular + 1);
  // The same point size at twice the pixels is the same shape, twice as large.
  d.weight = 400;
  d.px = 26;
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).width, 2 * regular, 0.5);
  float narrow = txt_layout_size(lay_out(&f, "iiii", 13, TXT_MONOSPACE, 0)).width;
  CHECK_NEAR(txt_layout_size(lay_out(&f, "MMMM", 13, TXT_MONOSPACE, 0)).width, narrow, 0.01);
  fixture_close(&bundled);
  fixture_close(&f);
}

TEST(mac_monospace_has_a_bold) {
  txt_os_fonts os = txt_os_fonts_create((spfx_allocator){0});
  txt_face_ref regular = {0}, bold = {0};
  CHECK(os.ui_face(os.user, true, 400, &regular) && os.ui_face(os.user, true, 700, &bold));
  CHECK(strcmp(regular.postscript_name, bold.postscript_name) != 0);
  os.destroy(os.user);
}

static bool all_boxes(fixture *f, const char *text) {
  size_t clusters = 0;
  spfx_str s = {text, strlen(text)};
  for (size_t at = 0; at < s.len; at = txt_grapheme_next(s, at)) clusters++;
  return fabsf(width_of(f, text, 20) - 12.0f * (float)clusters) < 0.01f;
}

TEST(mac_falls_back_for_other_scripts) {
  fixture f = {0};
  open_real(&f);
  // Kanji, hiragana and katakana, which no single Chinese face has.
  const char *japanese = "\u65E5\u672C\u8A9E\u306E\u5165\u529B\u30AB\u30CA";
  txt_layout_desc d = {.text = {japanese, strlen(japanese)}, .px = 20, .language = "ja"};
  const txt_layout *l = txt_layout_get(f.txt, &d);
  // Kanji are as wide as they are high; the system's kana for user interfaces are a little narrower.
  CHECK_NEAR(txt_layout_size(l).width, 150, 15);
  CHECK(!all_boxes(&f, japanese));
  txt_glyph g[16];
  CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, g, 16), 8);
  CHECK(!all_boxes(&f, "\u4E2D\u6587")); // Chinese, whose font has its own outline format.
  CHECK(!all_boxes(&f, "\u0627\u0644\u0633\u0644\u0627\u0645"));
  CHECK(!all_boxes(&f, "\u05E9\u05DC\u05D5\u05DD"));
  CHECK(!all_boxes(&f, "\u0939\u093F\u0928\u094D\u0926\u0940"));
  CHECK(!all_boxes(&f, "\uD55C\uAD6D\uC5B4"));
  CHECK(!all_boxes(&f, "\u0E44\u0E17\u0E22"));
  fixture_close(&f);
}

TEST(mac_offers_other_faces_when_the_first_cannot_be_used) {
  txt_os_fonts os = txt_os_fonts_create((spfx_allocator){0});
  uint32_t kanji = 0x65E5;
  txt_face_ref faces[3] = {0};
  int count = 0;
  while (count < BAS_COUNT(faces)) {
    txt_face_request request = {
        .code_points = &kanji, .count = 1, .language = "ja", .weight = 400, .attempt = count};
    if (!os.fallback_face(os.user, &request, &faces[count])) break;
    CHECK(faces[count].path[0] == '/' && faces[count].postscript_name[0]);
    for (int i = 0; i < count; i++)
      CHECK(strcmp(faces[i].postscript_name, faces[count].postscript_name) != 0);
    count++;
  }
  CHECK(count >= 2);
  uint32_t unassigned = 0x0378;
  txt_face_request nothing = {.code_points = &unassigned, .count = 1, .language = "en", .weight = 400};
  CHECK(!os.fallback_face(os.user, &nothing, &faces[0]));
  os.destroy(os.user);
}

TEST(mac_draws_emoji_as_boxes) {
  fixture f = {0};
  open_real(&f);
  CHECK(all_boxes(&f, "\U0001F600"));
  CHECK(all_boxes(&f, "\U0001F468\u200D\U0001F469\u200D\U0001F467\U0001F1E9\U0001F1EA"));
  fixture_close(&f);
}

TEST(mac_sample_sheet) {
  fixture f = {0};
  open_real(&f);
  picture p = picture_new(1500, 560);
  picture_sheet(&p, f.txt);
  CHECK(picture_ink(&p) > 1000000);
  picture_save(&p, "text-sheet-mac");
  fixture_close(&f);
}
