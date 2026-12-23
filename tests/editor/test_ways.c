// What has to hold in every arrangement: ways out, ways back, and changing the arrangement at any moment.
#include "support.h"

#include "session/internal.h"

static size_t tried(desk *d) {
  return spfx_tune_list(ses_inspector(d->ses), NULL, 0);
}

TEST(a_tried_value_is_kept_or_dropped_everywhere) {
  static const char *const keep[] = {JUMP "/was/Keep", JUMP "/other/keep", JUMP "/Keep"};
  static const char *const drop[] = {JUMP "/was/Discard", JUMP "/other/back", JUMP "/Discard"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "tried", (look_way)way, LOOK_DARK, 1)) return;
    desk_select(&d, "Fox");
    try_jump(&d, 3.4f);
    CHECK_INT(tried(&d), 1);
    CHECK(desk_press(&d, drop[way]));
    CHECK_INT(tried(&d), 0);
    CHECK(!ses_unsaved(d.ses));
    CHECK(!desk_has(&d, keep[way]));
    try_jump(&d, 3.4f);
    CHECK(desk_press(&d, keep[way]));
    CHECK_INT(tried(&d), 0);
    CHECK_NEAR(desk_number(&d, JUMP), 3.4, 1e-6);
    CHECK(ses_unsaved(d.ses));
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    CHECK_NEAR(desk_number(&d, JUMP), 2.5, 1e-6);
    desk_close(&d);
  }
}

TEST(the_problem_is_shown_and_fixed_everywhere) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "problem", (look_way)way, LOOK_DARK, 1)) return;
    CHECK_INT(d.look->trouble_count, 1);
    if (way != LOOK_BENCH) { // There it stands in the bottom line, with its way out.
      desk_key(&d, 0, SPFX_UI_KEY_F8);
      desk_settle(&d);
      CHECK(desk_has(&d, "trouble"));
    }
    CHECK(desk_press(&d, "fix"));
    desk_settle(&d);
    CHECK_INT(d.look->trouble_count, 0);
    CHECK(!desk_has(&d, "trouble"));
    CHECK(ses_undo_label(d.ses) != NULL);
    desk_close(&d);
  }
}

TEST(the_arrangement_changes_at_any_moment) {
  desk d;
  if (!desk_open(&d, "switch", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  for (int playing = 0; playing < 2; playing++) {
    for (int way = LOOK_WAYS - 1; way >= 0; way--) {
      desk_key(&d, SPFX_UI_MOD_PRIMARY, (uint32_t)('1' + way));
      desk_frames(&d, 4);
      CHECK_INT(look_get_way(d.look), way);
      CHECK(desk_has(&d, way == LOOK_CANVAS ? "pill" : way == LOOK_BENCH ? "bench" : "pages"));
      CHECK(desk_has(&d, JUMP));
      CHECK(desk_shows(&d, "Playing a copy") == (playing != 0));
      CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    }
    if (playing) break;
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
    desk_until(&d, SES_PLAYING);
  }
  CHECK_INT(ses_play_state(d.ses), SES_PLAYING);
  look_set_way(d.look, (look_way)9); // Not one of them: nothing happens.
  CHECK_INT(look_get_way(d.look), LOOK_CANVAS);
  desk_close(&d);
}

TEST(things_are_dragged_in_the_scene_and_put_back) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "drag", (look_way)way, LOOK_DARK, 1)) return;
    desk_select(&d, "Fox");
    spfx_vec2 fox = desk_place(&d, -6, 0.8f);
    double before = desk_number(&d, "transform.position");
    desk_drag(&d, fox.x, fox.y, fox.x + 80, fox.y);
    double after = desk_number(&d, "transform.position");
    CHECK(after > before + 0.5);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    CHECK_NEAR(desk_number(&d, "transform.position"), before, 1e-6);

    // Escape in the middle of it leaves no trace.
    desk_move(&d, fox.x, fox.y);
    desk_down(&d);
    desk_move(&d, fox.x + 30, fox.y);
    desk_move(&d, fox.x + 60, fox.y);
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_up(&d);
    CHECK_NEAR(desk_number(&d, "transform.position"), before, 1e-6);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    desk_close(&d);
  }
}

TEST(a_running_game_keeps_the_pointer_and_the_letters) {
  desk d;
  if (!desk_open(&d, "keys", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  bool grid = d.look->grid;
  desk_key(&d, 0, 'g');
  CHECK(d.look->grid != grid);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  desk_key(&d, 0, 'g');
  CHECK(d.look->grid != grid);
  size_t things = d.look->node_count;
  desk_key(&d, 0, SPFX_UI_KEY_DELETE);
  desk_click(&d, 300, 200); // A click for the game, not for the editor.
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_EDITING);
  CHECK_INT(d.look->node_count, things);
  desk_close(&d);
}

TEST(a_filter_that_finds_nothing_can_be_cleared) {
  desk d;
  if (!desk_open(&d, "filter", LOOK_BENCH, LOOK_DARK, 1)) return;
  CHECK(desk_press(&d, "tools/Filter"));
  desk_type(&d, "coin");
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "Outline/Coins"));
  CHECK(!desk_has(&d, "Outline/Signpost"));
  desk_type(&d, " of the realm");
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "Outline/Coins"));
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_key(&d, 0, SPFX_UI_KEY_BACKSPACE);
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "Outline/Coins"));
  CHECK_INT(ses_undo_label(d.ses) != NULL, 0); // Backspace was for the field, not for the selection.
  desk_close(&d);
}

TEST(only_the_three_have_names) {
  look_way way = LOOK_PAGES;
  CHECK(look_way_named("bench", &way));
  CHECK_INT(way, LOOK_BENCH);
  CHECK(!look_way_named("", &way));
  CHECK(!look_way_named("Bench", &way));
  CHECK_INT(way, LOOK_BENCH);
}

TEST(values_read_as_a_person_writes_them) {
  desk d;
  if (!desk_open(&d, "words", LOOK_BENCH, LOOK_DARK, 1)) return;
  static const struct {
    uint8_t kind;
    const char *unit, *text, *want;
  } all[] = {{SPFX_KIND_F64, "m", "3.4000000953674316", "3.4 m"},
             {SPFX_KIND_F32, NULL, "2.0", "2"},
             {SPFX_KIND_F32, NULL, "-0.0001", "0"},
             {SPFX_KIND_VEC3, "m", "[-6.0, 0.5, 0.0]", "-6, 0.5, 0 m"},
             {SPFX_KIND_I32, NULL, "120", "120"},
             {SPFX_KIND_BOOL, NULL, "true", "on"},
             {SPFX_KIND_STRING, NULL, "\"2.0 coins\"", "2.0 coins"},
             {SPFX_KIND_F32, NULL, "", ""},
             {SPFX_KIND_F32, "m", "none", "none"}};
  for (size_t i = 0; i < LOOK_COUNT(all); i++) {
    spfx_field_info info = {.kind = all[i].kind};
    spfx_property p = {.info = &info, .unit = all[i].unit};
    if (all[i].text[0])
      CHECK_STR(look_readable(d.look, &p, all[i].text), all[i].want);
    else
      CHECK_STR(look_readable(d.look, &p, NULL), all[i].want);
  }
  desk_close(&d);
}

TEST(the_canvas_names_the_scene_and_opens_its_outline) {
  desk d;
  if (!desk_open(&d, "named", LOOK_CANVAS, LOOK_DARK, 1)) return;
  CHECK(!desk_has(&d, "outline/Outline"));
  CHECK(desk_press(&d, "pill/before/outline"));
  desk_frames(&d, 4);
  CHECK(d.look->outline_open);
  desk_close(&d);
}

// The very first thing done, with the pointer still: nothing else may be needed to make the card show.
TEST(a_key_alone_opens_the_card) {
  desk d;
  if (!desk_open(&d, "key", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_key(&d, 0, SPFX_UI_KEY_F8);
  desk_frames(&d, 30);
  spfx_rect card;
  if (desk_find(&d, "card", &card)) CHECK(d.look->card.placed && card.x > 10 && card.y > 10 && card.h > 60);
  desk_close(&d);
}

TEST(a_problem_without_a_place_offers_no_way_there) {
  desk d;
  if (!desk_open(&d, "nowhere", LOOK_PAGES, LOOK_DARK, 1)) return;
  CHECK(desk_press(&d, "fix"));
  desk_frames(&d, 4);
  size_t before = d.look->trouble_count;
  bas_report(ses_diag(d.ses),
             (spfx_diag){.severity = SPFX_ERROR, .code = "test.nowhere", .asset = {0x123456789}},
             "Something is gone.");
  desk_frames(&d, 4);
  CHECK_INT(d.look->trouble_count, before + 1);
  CHECK(desk_has(&d, "trouble/what"));
  CHECK(!desk_has(&d, "trouble/go"));
  desk_close(&d);
}

TEST(the_bar_has_what_the_card_does_not_show) {
  desk d;
  if (!desk_open(&d, "bar", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  try_jump(&d, 3.4f);
  CHECK(!desk_has(&d, "changes"));
  desk_select(&d, "Well");
  CHECK(desk_has(&d, "changes"));
  CHECK(desk_press(&d, "changes/Keep"));
  CHECK_INT(tried(&d), 0);
  CHECK(!desk_has(&d, "changes"));
  desk_close(&d);
}

TEST(a_path_ends_on_the_ground_without_a_bend) {
  // Falls 4 for every 2, is caught 1 above where the next step would end, and runs on.
  spfx_vec2 fall[] = {{0, 0}, {2, 4}, {4, 5}, {6, 5}, {8, 5}};
  look_land(fall, 5);
  CHECK_NEAR(fall[2].x, 2.5, 1e-6);
  CHECK_NEAR(fall[2].y, 5, 1e-6);
  CHECK_NEAR(fall[3].x, 6, 1e-6);
  // Not at the top of a jump, on a slope, in a path that ends in the air, or in one that is too short.
  spfx_vec2 other[] = {{0, 8}, {2, 4}, {4, 2}, {6, 2}, {8, 5}, {10, 9}, {12, 10}}, before[7];
  memcpy(before, other, sizeof(before));
  look_land(other, 7);
  for (int i = 0; i < 7; i++) CHECK_NEAR(other[i].x, before[i].x, 0);
  look_land(other, 1);
}
