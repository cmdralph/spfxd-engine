// What has to hold in every arrangement: ways out, ways back, and changing the arrangement at any moment.
#include "support.h"

#define JUMP "script.fox.jump_height"

static ses_item find(desk *d, const char *name) {
  for (size_t i = 1; i < d->look->node_count; i++)
    if (!strcmp(d->look->nodes[i].row.name, name)) return d->look->nodes[i].row.item;
  test_fail(__FILE__, __LINE__, "there is no \"%s\" in the outline", name);
  return (ses_item){0};
}

static void select_only(desk *d, const char *name) {
  ses_select_item(d->ses, find(d, name), SES_SELECT_ONLY);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

static void until(desk *d, ses_play state) {
  for (int i = 0; i < 600 && ses_play_state(d->ses) != state; i++) desk_frames(d, 1);
  CHECK_INT(ses_play_state(d->ses), state);
  desk_frames(d, 10);
}

// Tries another jump height while the game runs, then stops it.
static void try_jump(desk *d, float height) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  until(d, SES_PLAYING);
  spfx_property p = {0};
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, JUMP)) p = all[i];
  double value = (double)height;
  float small = height;
  ses_property_set(d->ses, &p, p.info->kind == SPFX_KIND_F64 ? (void *)&value : (void *)&small,
                   SES_EDIT_DONE);
  free(all);
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  until(d, SES_EDITING);
}

static size_t tried(desk *d) {
  return spfx_tune_list(ses_inspector(d->ses), NULL, 0);
}

TEST(a_tried_value_is_kept_or_dropped_everywhere) {
  static const char *const keep[] = {"changes/Keep", JUMP "/other/keep", JUMP "/Keep"}, *const drop[] = {
                                                                                            "changes/Discard",
                                                                                            JUMP
                                                                                            "/other/back",
                                                                                            JUMP "/Discard"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "tried", (look_way)way, LOOK_DARK, 1)) return;
    select_only(&d, "Fox");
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
  select_only(&d, "Fox");
  for (int playing = 0; playing < 2; playing++) {
    for (int way = LOOK_WAYS - 1; way >= 0; way--) {
      desk_key(&d, SPFX_UI_MOD_PRIMARY, (uint32_t)('1' + way));
      desk_frames(&d, 4);
      CHECK_INT(look_get_way(d.look), way);
      CHECK(desk_has(&d, way == LOOK_CANVAS ? "pill" : way == LOOK_BENCH ? "bench" : "pages"));
      CHECK(desk_has(&d, JUMP));
      CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    }
    if (playing) break;
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
    until(&d, SES_PLAYING);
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
    select_only(&d, "Fox");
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
  select_only(&d, "Fox");
  bool grid = d.look->grid;
  desk_key(&d, 0, 'g');
  CHECK(d.look->grid != grid);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  until(&d, SES_PLAYING);
  desk_key(&d, 0, 'g');
  CHECK(d.look->grid != grid);
  size_t things = d.look->node_count;
  desk_key(&d, 0, SPFX_UI_KEY_DELETE);
  desk_click(&d, 300, 200); // A click for the game, not for the editor.
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  until(&d, SES_EDITING);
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

static void delete_chosen(desk *d) {
  desk_key(d, 0, SPFX_UI_KEY_DELETE);
  desk_frames(d, 4);
}

// What is where the thing with this name stands: the picture changes there when the thing is deleted.
static float drawn(desk *d, const char *name, spfx_vec2 low, spfx_vec2 high) {
  ses_item item = {0};
  for (size_t i = 1; i < d->look->node_count; i++)
    if (!strcmp(d->look->nodes[i].row.name, name)) item = d->look->nodes[i].row.item;
  CHECK(item.id.value != 0);
  spfx_vec2 a = desk_place(d, low.x, high.y), b = desk_place(d, high.x, low.y);
  desk_move(d, d->look->scene.x + 4, d->look->scene.y + 4);
  ses_select_item(d->ses, item, SES_SELECT_ONLY);
  // Inside the outline of what is selected, and without it: neither line nor card may count.
  return desk_changed_by(d, (spfx_rect){a.x, a.y, b.x - a.x, b.y - a.y}, delete_chosen);
}

// The scene shows sprites and models together, or it isn't the scene.
TEST(the_fox_and_the_well_are_both_in_the_picture) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "both", (look_way)way, LOOK_DARK, 1)) return;
    float well = drawn(&d, "Well", SPFX_VEC2(-8.5f, 0.2f), SPFX_VEC2(-7.5f, 0.8f));
    if (well < 0.5f)
      test_fail(__FILE__, __LINE__, "way %d: only %.2f of the well is drawn", way, (double)well);
    float fox = drawn(&d, "Fox", SPFX_VEC2(-6.2f, 0.4f), SPFX_VEC2(-5.8f, 0.6f));
    if (fox < 0.5f) test_fail(__FILE__, __LINE__, "way %d: only %.2f of the fox is drawn", way, (double)fox);
    desk_close(&d);
  }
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
