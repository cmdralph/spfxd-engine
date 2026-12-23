#include "text/txt_internal.h"
#include "text_util.h"

#include <SDL3/SDL.h>

#define KANJI "\u660E" // In one test font only,
#define ONE   "\u4E00" // and this one in another.

static float box(float px) {
  return 0.6f * px;
}

TEST(fallback_is_chosen_for_each_cluster) {
  fixture f = {.offers = {FONT_KANJI, FONT_ONE}};
  fixture_open(&f, true);
  // The kanji is as wide as an em, the other three quarters of one. The Latin letter stays in the bundled
  // face.
  float w = width_of(&f, KANJI ONE KANJI "n", 32);
  CHECK_NEAR(w, 32 + 24 + 32 + 1131 / 64.0, 0.1);
  CHECK_INT(f.asked_for_count, 2); // The second kanji is remembered.
  CHECK_INT(f.asked_for[0], 0x660E);
  CHECK_INT(f.asked_for[1], 0x4E00);
  CHECK_INT(f.asked, 3); // The second character needed a second attempt.
  int asked = f.asked;
  width_of(&f, ONE KANJI ONE, 20);
  CHECK_INT(f.asked, asked);
  CHECK_INT(f.reports, 0);
  fixture_close(&f);
  CHECK_INT(f.destroyed, 1);
}

TEST(characters_no_font_has_become_boxes) {
  fixture f = {.offers = {FONT_KANJI, FONT_ONE}};
  fixture_open(&f, true);
  CHECK_NEAR(width_of(&f, "\u05D0", 20), box(20), 0.01);
  CHECK_INT(f.asked, 3); // Both offers, then none.
  // A whole emoji family is one box, however many code points it has.
  CHECK_NEAR(width_of(&f, "\U0001F468\u200D\U0001F469\u200D\U0001F467", 20), box(20), 0.01);
  txt_glyph g[2];
  CHECK_INT(txt_layout_glyphs(f.txt, lay_out(&f, "\u05D0", 20, 0, 0), 0, 0, g, 2), 1);
  CHECK_NEAR(g[0].w, 10, 0);
  CHECK_NEAR(g[0].h, 14, 0);
  txt_atlas a;
  txt_atlas_get(f.txt, &a);
  const uint8_t *top = a.pixels + g[0].v * a.width + g[0].u;
  CHECK_INT(top[0], 255);
  CHECK_INT(top[5 * a.width + 5], 0); // Hollow.
  fixture_close(&f);
}

// Fifty different letters no font has, each a question of 5 ms. A frame stops asking after
// TXT_SYSTEM_FONT_MS, shows boxes, and carries on in the next.
TEST(asking_the_system_is_spread_over_frames) {
  fixture f = {.ask_costs = 5000000};
  fixture_open(&f, true);
  char text[256];
  int length = 0;
  for (uint32_t c = 0x5D0; c < 0x5D0 + 20; c++) length += bas_utf8_encode(c, text + length);
  text[length] = 0;
  int frames = 0, per_frame = (TXT_SYSTEM_FONT_MS + 4) / 5;
  for (; frames < 100; frames++) {
    txt_frame(f.txt);
    int before = f.asked;
    const txt_layout *l = lay_out(&f, text, 20, 0, 0);
    CHECK(f.asked - before <= per_frame);
    CHECK_NEAR(txt_layout_size(l).width, 20 * box(20), 0.01);
    // Within a frame it's the same layout, and costs nothing more.
    before = f.asked;
    CHECK(lay_out(&f, text, 20, 0, 0) == l);
    CHECK_INT(f.asked, before);
    CHECK(txt_pending(f.txt) == txt_layout_size(l).pending);
    if (!txt_layout_size(l).pending) break;
  }
  CHECK_INT(f.asked, 20); // Each was asked once; this provider has nothing to offer.
  CHECK_INT(frames, 20 / per_frame - 1 + (20 % per_frame != 0));
  txt_frame(f.txt);
  CHECK(!txt_layout_size(lay_out(&f, text, 20, 0, 0)).pending);
  CHECK_INT(f.asked, 20);
  fixture_close(&f);
}

// A cluster whose questions don't fit in one frame goes on where it stopped, not from the start.
TEST(a_cluster_that_takes_many_questions_is_finished_over_frames) {
  fixture f = {.offers = {FONT_ONE, FONT_EMOJI, FONT_KANJI},
               .ask_costs = (uint64_t)TXT_SYSTEM_FONT_MS * 1000000};
  fixture_open(&f, true);
  for (int frame = 1; frame <= 3; frame++) {
    txt_frame(f.txt);
    const txt_layout *l = lay_out(&f, KANJI, 20, 0, 0);
    CHECK_INT(f.asked, frame);
    CHECK(txt_layout_size(l).pending == (frame < 3));
    CHECK_NEAR(txt_layout_size(l).width, frame < 3 ? box(20) : 20, 0.01);
  }
  fixture_close(&f);
}

// Each frame has time for one question. A long text is made anew only every second frame, so the short one
// behind it gets to ask in between: neither may start the other's search over.
TEST(two_waiting_texts_do_not_undo_each_others_search) {
  fixture f = {.offers = {FONT_ONE, FONT_KANJI}, .ask_costs = (uint64_t)TXT_SYSTEM_FONT_MS * 1000000};
  fixture_open(&f, true);
  static char text[9100];
  int length = 0;
  while (length < 9000) {
    memcpy(text + length, "word ", 5);
    length += 5;
  }
  length += bas_utf8_encode(0x10D0, text + length); // Georgian, which no test font has.
  text[length] = 0;
  bool pending = true;
  for (int frame = 0; frame < 20 && pending; frame++) {
    txt_frame(f.txt);
    lay_out(&f, text, 20, TXT_WRAP, 400);
    lay_out(&f, "\u05D0", 20, 0, 0);
    pending = txt_pending(f.txt);
  }
  CHECK(!pending);
  CHECK_INT(f.asked, 6); // Both offers and then none, once for each letter.
  fixture_close(&f);
}

// Text in a script the system has already named a face for is shown at once.
TEST(a_face_that_is_open_already_is_tried_before_asking) {
  fixture f = {.offers = {FONT_KANJI}, .ask_costs = 100000000};
  fixture_open(&f, true);
  CHECK(!txt_layout_size(lay_out(&f, KANJI, 20, 0, 0)).pending);
  const txt_layout *l = lay_out(&f, "\u6975\u6E05\u5EA6", 20, 0, 0);
  CHECK(!txt_layout_size(l).pending);
  CHECK_NEAR(txt_layout_size(l).width, 60, 0.01);
  CHECK_INT(f.asked, 1);
  fixture_close(&f);
}

// Two requests can share a hash. The answer to one is not the answer to the other.
TEST(requests_with_one_hash_are_told_apart) {
  fixture f = {.offers = {FONT_ONE}};
  fixture_open(&f, true);
  CHECK_NEAR(width_of(&f, "\u05D0", 20), box(20), 0.01); // No font has it.
  uint64_t answer = 0;
  uint32_t alef = 0x5D0, one = 0x4E00;
  uint16_t wanted = f.txt->builtin_ui;
  txt_request first = {&alef, 1, wanted, 400, false, "en"}, second = {&one, 1, wanted, 400, false, "en"};
  CHECK(bas_map_get(&f.txt->fallbacks, txt_request_hash(&first), &answer));
  bas_map_set(&f.txt->fallbacks, txt_request_hash(&second), answer);
  CHECK_NEAR(width_of(&f, "\u4E00", 20), 15, 0.1);
  fixture_close(&f);
}

TEST(a_provider_that_repeats_itself_is_not_asked_forever) {
  fixture f = {.offers = {FONT_ONE}, .repeats = true};
  fixture_open(&f, true);
  CHECK_NEAR(width_of(&f, KANJI, 20), box(20), 0.01);
  CHECK_INT(f.asked, 2);
  fixture_close(&f);
}

// Both fontconfig and DirectWrite can name one face several times in a row: the named styles of a variable
// font, and families that share a file.
TEST(a_provider_counts_each_face_once) {
  static const struct {
    const char *path;
    int32_t index;
  } list[] = {{"a", 0}, {"a", 0}, {"b", 0}, {"a", 0}, {"a", 1}, {"b", 0}, {"c", 0}};
  static const char *const wanted[] = {"a0", "b0", "a1", "c0", ""};
  for (int skip = 0; skip < BAS_COUNT(wanted); skip++) {
    txt_face_picker picker = {.skip = skip};
    char got[8] = "";
    for (int i = 0; i < BAS_COUNT(list) && !got[0]; i++) {
      txt_face_ref ref = {.index = list[i].index};
      snprintf(ref.path, sizeof(ref.path), "%s", list[i].path);
      if (txt_face_pick(&picker, &ref)) snprintf(got, sizeof(got), "%s%d", ref.path, (int)ref.index);
    }
    CHECK_STR(got, wanted[skip]);
  }
  // A face that was refused already isn't offered again.
  txt_face_picker picker = {0};
  txt_face_ref a = {.path = "a"}, b = {.path = "b"};
  txt_face_pass(&picker, &a);
  CHECK(!txt_face_pick(&picker, &a));
  CHECK(txt_face_pick(&picker, &b));
}

TEST(unusable_system_fonts_are_skipped_and_reported_once) {
  fixture f = {
      .offers = {"tests/data/fonts/missing.ttf", "tests/data/fonts/OFL.txt", FONT_EMOJI, FONT_KANJI}};
  fixture_open(&f, true);
  CHECK_NEAR(width_of(&f, KANJI, 32), 32, 0.1);
  // One report each for the missing and the damaged file. The font of pictures is fine, only not for us.
  CHECK_INT(f.reports, 2);
  CHECK_STR(f.last_code, "text.font-unreadable");
  width_of(&f, "\u6E05", 32);
  CHECK_INT(f.reports, 2);
  fixture_close(&f);
}

TEST(the_system_face_is_used_when_it_works) {
  fixture f = {.ui_face = FONT_ARABIC};
  fixture_open(&f, true);
  float arabic_n = width_of(&f, "n", 32);
  CHECK(fabsf(arabic_n - 1131 / 64.0f) > 0.1f);
  fixture_close(&f);
  fixture broken = {.ui_face = "tests/data/fonts/README.md"};
  fixture_open(&broken, true);
  CHECK_NEAR(width_of(&broken, "n", 32), 1131 / 64.0, 1e-3);
  CHECK_INT(broken.reports, 1);
  fixture_close(&broken);
}

TEST(added_fonts_come_before_the_system) {
  fixture f = {.offers = {FONT_ONE}};
  fixture_open(&f, true);
  const txt_layout *before = lay_out(&f, KANJI, 32, 0, 0);
  CHECK_NEAR(txt_layout_size(before).width, box(32), 0.01);
  txt_font kanji = add_font(&f, FONT_KANJI);
  CHECK(kanji.id != 0);
  // Texts laid out before are looked at again.
  const txt_layout *after = lay_out(&f, KANJI, 32, 0, 0);
  CHECK(after != before);
  CHECK_NEAR(txt_layout_size(after).width, 32, 0.1);
  CHECK_NEAR(txt_layout_size(before).width, box(32), 0.01); // Still valid this frame.
  fixture_close(&f);
}

TEST(a_font_can_be_asked_for) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_font arabic = add_font(&f, FONT_ARABIC);
  txt_layout_desc d = {.text = SPFX_STR("n"), .px = 32, .font = arabic};
  float asked = txt_layout_size(txt_layout_get(f.txt, &d)).width;
  CHECK(fabsf(asked - 1131 / 64.0f) > 0.1f);
  // What the font lacks comes from the bundled face.
  d.text = SPFX_STR("\u0416");
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).width, width_of(&f, "\u0416", 32), 0.01);
  // An unknown number draws with the default face. So does the number of the bundled face, which isn't given
  // out.
  d.text = SPFX_STR("n");
  for (uint16_t id = 1; id < 50; id = (uint16_t)(id + 48)) {
    d.font.id = id;
    CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).width, 1131 / 64.0, 1e-3);
  }
  fixture_close(&f);
}

TEST(unreadable_fonts_are_refused) {
  fixture f = {0};
  fixture_open(&f, false);
  CHECK_INT(txt_font_add(f.txt, (spfx_bytes){0}).id, 0);
  CHECK_INT(txt_font_add(f.txt, (spfx_bytes){"nonsense", 8}).id, 0);
  CHECK_INT(add_font(&f, FONT_EMOJI).id, 0);
  CHECK_INT(f.reports, 3);
  CHECK_STR(f.last_code, "text.font-unreadable");
  // Cut short anywhere, a font is refused or works; it never crashes.
  size_t size = 0;
  void *data = SDL_LoadFile(FONT_ARABIC, &size);
  for (size_t cut = 0; cut < size; cut += size / 40) {
    txt_font font = txt_font_add(f.txt, (spfx_bytes){data, cut});
    txt_layout_desc d = {.text = SPFX_STR("n\u0644\u0627"), .px = 20, .font = font};
    txt_glyph g[8];
    txt_layout_glyphs(f.txt, txt_layout_get(f.txt, &d), 0, 0, g, 8);
  }
  SDL_free(data);
  fixture_close(&f);
}

static void count_report(void *user, const spfx_diag *diag) {
  (void)diag;
  ++*(int *)user;
}

TEST(a_system_needs_its_bundled_face) {
  int reports = 0;
  txt_desc desc = {.builtin_ui = {"nonsense", 8}, .diag = {count_report, &reports}};
  CHECK(txt_create(&desc) == NULL);
  CHECK_INT(reports, 1);
  txt_destroy(NULL);
}

TEST(weight_changes_a_variable_font_only) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_font variable = add_font(&f, FONT_VARIABLE);
  txt_layout_desc d = {.text = SPFX_STR("abc"), .px = 200, .font = variable, .weight = 400};
  float regular = txt_layout_size(txt_layout_get(f.txt, &d)).width;
  d.weight = 0;
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).width, regular, 0);
  d.weight = 900;
  float heavy = txt_layout_size(txt_layout_get(f.txt, &d)).width;
  CHECK(fabsf(heavy - regular) > 0.5f);
  d.weight = 65535; // Beyond the axis counts as its end.
  CHECK_NEAR(txt_layout_size(txt_layout_get(f.txt, &d)).width, heavy, 0.01);
  // The drawn shape changes too: more ink.
  long ink[2] = {0, 0};
  for (int i = 0; i < 2; i++) {
    d.weight = i ? 900 : 400;
    d.text = SPFX_STR("b");
    txt_glyph g;
    CHECK_INT(txt_layout_glyphs(f.txt, txt_layout_get(f.txt, &d), 0, 0, &g, 1), 1);
    txt_atlas a;
    txt_atlas_get(f.txt, &a);
    for (int y = 0; y < g.vh; y++)
      for (int x = 0; x < g.uw; x++) ink[i] += a.pixels[(g.v + y) * a.width + g.u + x];
  }
  CHECK(ink[1] > ink[0] * 5 / 4);
  // The bundled face has one weight, so both share a glyph.
  d.font.id = 0;
  txt_glyph g[2];
  for (int i = 0; i < 2; i++) {
    d.weight = i ? 900 : 400;
    txt_layout_glyphs(f.txt, txt_layout_get(f.txt, &d), 0, 0, &g[i], 1);
  }
  CHECK(g[0].u == g[1].u && g[0].v == g[1].v);
  fixture_close(&f);
}

TEST(vowel_signs_stay_with_their_letter) {
  fixture f = {0};
  fixture_open(&f, false);
  add_font(&f, FONT_DEVANAGARI);
  // A letter with a sign, twice: two steps for the caret, six bytes each.
  const txt_layout *l = lay_out(&f, "\u0930\u0941\u0930\u0947", 32, 0, 0);
  CHECK_INT(txt_layout_move(l, (txt_pos){0}, TXT_RIGHT, NULL).byte, 6);
  CHECK_INT(txt_layout_move(l, (txt_pos){6}, TXT_RIGHT, NULL).byte, 12);
  CHECK_INT(txt_layout_hit(l, txt_layout_size(l).width * 0.55f, 0).byte, 6);
  fixture_close(&f);
}

TEST(accents_combine_or_fall_back_as_a_whole) {
  fixture f = {0};
  fixture_open(&f, false);
  CHECK_NEAR(width_of(&f, "e\u0301", 32), width_of(&f, "\u00E9", 32), 0.1);
  // The bundled face has the letter but not this mark (a Hebrew point), so neither is drawn from it.
  CHECK_NEAR(width_of(&f, "e\u05B8", 20), box(20), 0.01);
  CHECK_INT(f.reports, 1);
  CHECK_STR(f.last_code, "text.no-system-fonts");
  width_of(&f, "\u4E8C", 20);
  CHECK_INT(f.reports, 1); // Said once.
  fixture_close(&f);
}

static float capitals_of(fixture *f, txt_font font, float px) {
  CHECK(font.id != 0);
  txt_layout_desc d = {.font = font, .px = px, .line_height = 20};
  return txt_layout_size(txt_layout_get(f->txt, &d)).capitals;
}

TEST(height_of_capitals_has_two_fallbacks) {
  fixture f = {0};
  fixture_open(&f, false);
  // Large text is scaled up, and the line height of 20 above changes nothing.
  CHECK_NEAR(txt_layout_size(lay_out(&f, "", 1024, 0, 0)).capitals, 1456 / 2.0, 0.1);
  CHECK_NEAR(txt_layout_size(lay_out(&f, "", 0, 0, 0)).capitals, 0, 0);

  // What the font states, which is 88 bytes into its OS/2 table. This one's H is 560 of 750 units high.
  size_t size = 0;
  uint8_t *data = SDL_LoadFile(FONT_ARABIC, &size);
  CHECK(data != NULL);
  size_t at = 0;
  for (size_t i = 12; !at && i + 16 <= size && i < 12 + 16 * (size_t)data[5]; i += 16)
    if (!memcmp(data + i, "OS/2", 4))
      at = 88 +
           ((size_t)data[i + 8] << 24 | (size_t)data[i + 9] << 16 | (size_t)data[i + 10] << 8 | data[i + 11]);
  CHECK(at != 0 && at + 2 <= size);
  struct {
    int stated, expected;
  } cases[] = {{300, 300}, {0, 560}, {-200, 560}, {32000, 560}};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    data[at] = (uint8_t)((unsigned)cases[i].stated >> 8);
    data[at + 1] = (uint8_t)cases[i].stated;
    txt_font font = txt_font_add(f.txt, (spfx_bytes){data, size});
    CHECK_NEAR(capitals_of(&f, font, 48), cases[i].expected * 48 / 750.0, 0.02);
  }
  SDL_free(data);
  // Neither a stated height nor an H.
  CHECK_NEAR(capitals_of(&f, add_font(&f, FONT_KANJI), 48), 0.7 * 48, 0.001);
  fixture_close(&f);
}
