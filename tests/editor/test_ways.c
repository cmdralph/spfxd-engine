// What has to hold in every arrangement: ways out, ways back, and changing the arrangement at any moment.
#include "support.h"

#include "session/internal.h"

#include <SDL3/SDL.h>

#define JUMP "script.fox.jump_height"

static void select_only(desk *d, const char *name) {
  ses_select_item(d->ses, desk_item(d, name), SES_SELECT_ONLY);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

// Tries another jump height while the game runs, then stops it.
static void try_jump(desk *d, float height) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_PLAYING);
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
  desk_until(d, SES_EDITING);
}

static size_t tried(desk *d) {
  return spfx_tune_list(ses_inspector(d->ses), NULL, 0);
}

TEST(a_tried_value_is_kept_or_dropped_everywhere) {
  static const char *const keep[] = {JUMP "/was/Keep", JUMP "/other/keep", JUMP "/Keep"};
  static const char *const drop[] = {JUMP "/was/Discard", JUMP "/other/back", JUMP "/Discard"};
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

static void check_all_drawn(desk *d, const char *when) {
  static const struct {
    const char *name;
    float x;
    spfx_vec2 low, high;
  } all[] = {{"Well", -8, {-8.5f, 0.2f}, {-7.5f, 0.8f}},
             {"Fox", -6, {-6.2f, 0.4f}, {-5.8f, 0.6f}},
             {"Arch", 12, {10.3f, 1.2f}, {10.8f, 1.8f}},
             {"Bars", 12, {11.9f, 1.05f}, {12.1f, 1.25f}}};
  bool playing = ses_play_state(d->ses) == SES_PLAYING;
  for (size_t i = 0; i < LOOK_COUNT(all); i++) {
    if (playing) { // The game's camera follows the fox, and never as far as the well in a narrow view.
      if (i < 2) continue;
      spfx_world *world = ses_world(d->ses);
      spfx_transform_edit(world, ses_entity(d->ses, desk_item(d, "Fox")))->position.x = 9;
      desk_frames(d, 120);
    } else {
      ses_select_item(d->ses, desk_item(d, all[i].name), SES_SELECT_ONLY);
      desk_key(d, 0, 'f');
      desk_frames(d, 30);
      ses_select_none(d->ses);
      desk_frames(d, 20);
    }
    desk_check_drawn(d, when, all[i].name, all[i].low, all[i].high);
  }
}

// The scene shows sprites and models together, or it isn't the scene.
TEST(sprites_and_models_are_in_the_picture_at_any_time) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open_uncooked(&d, "both", (look_way)way)) return;
    desk_move(&d, d.look->scene.x + 4, d.look->scene.y + 4);
    desk_check_drawn(&d, "first", "Well", SPFX_VEC2(-8.5f, 0.2f), SPFX_VEC2(-7.5f, 0.8f));
    check_all_drawn(&d, "at rest");
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
    desk_until(&d, SES_PLAYING);
    check_all_drawn(&d, "playing");
    char name[32];
    snprintf(name, sizeof(name), "arch-%d", way);
    desk_picture(&d, name);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
    desk_until(&d, SES_EDITING);
    check_all_drawn(&d, "after Stop");
    // What is made of the models is kept beside the project, and has to be found again there.
    if (!desk_open_again(&d)) return;
    CHECK_INT(d.look->trouble_count, 1);
    desk_move(&d, d.look->scene.x + 4, d.look->scene.y + 4);
    check_all_drawn(&d, "opened again");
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
  select_only(&d, "Fox");
  try_jump(&d, 3.4f);
  CHECK(!desk_has(&d, "changes"));
  select_only(&d, "Well");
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

static spfx_rect card_of(desk *d) {
  spfx_rect card = {0};
  desk_find(d, "card", &card);
  return card;
}

static void check_same(spfx_rect a, spfx_rect b) {
  CHECK_NEAR(a.x, b.x, 0.5);
  CHECK_NEAR(a.y, b.y, 0.5);
}

static bool over(spfx_rect card, spfx_vec2 p) {
  return p.x > card.x && p.y > card.y && p.x < card.x + card.w && p.y < card.y + card.h;
}

TEST(the_card_opens_where_it_hides_least_and_stays_there) {
  desk d;
  if (!desk_open(&d, "card", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_click(&d, fox.x, fox.y);
  desk_frames(&d, 20);
  spfx_rect card = card_of(&d);
  // The fox, both ledges with their coins, and the sign: what a jump is about.
  static const spfx_vec2 seen[] = {{-6, 0.8f}, {-1, 2}, {-1, 2.7f}, {3, 4}, {3, 4.7f}, {-3.5f, 0.6f}};
  for (size_t i = 0; i < LOOK_COUNT(seen); i++) CHECK(!over(card, desk_place(&d, seen[i].x, seen[i].y)));
  try_jump(&d, 3.4f);
  check_same(card_of(&d), card);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  check_same(card_of(&d), card);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_EDITING);
  // Its ground is not the scene behind it.
  desk_click(&d, card.x + 4, card.y + card.h - 4);
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
  // A place it was dragged to wins, also for other things.
  desk_drag(&d, card.x + 150, card.y + 20, card.x + 450, card.y + 60);
  card = card_of(&d);
  select_only(&d, "Signpost");
  check_same(card_of(&d), card);
  select_only(&d, "Fox");
  check_same(card_of(&d), card);
  desk_close(&d);
}

static spfx_entity sky; // For the callback below.

static void hide_sky(desk *d) {
  spfx_set_active(ses_world(d->ses), sky, false);
  desk_frames(d, 1);
}

// The game's camera shows sky up to its upper edge wherever it can go, and no gap below the ground.
TEST(the_sample_has_sky_everywhere) {
  desk d;
  if (!desk_open(&d, "sky", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  // Both ends, and as high as a jump from the high ledge goes.
  static const spfx_vec2 places[] = {{-11, 0}, {30, 0}, {3, 6.5f}};
  static const char *const names[] = {"sky-left", "sky-right", "sky-high"};
  for (int i = 0; i < 3; i++) {
    for (int frame = 0; frame < 120; frame++) { // Held there until the camera has come.
      spfx_transform *fox = spfx_transform_edit(ses_world(d.ses), ses_entity(d.ses, desk_item(&d, "Fox")));
      fox->position = SPFX_VEC3(places[i].x, places[i].y, 0);
      desk_frames(&d, 1);
    }
    desk_picture(&d, names[i]);
    sky = ses_entity(d.ses, desk_item(&d, "Sky"));
    float w = d.look->scene.w, h = d.look->scene.h;
    CHECK(desk_changed_by(&d, (spfx_rect){4, 4, w - 8, 60}, hide_sky) > 0.95f);
    spfx_set_active(ses_world(d.ses), sky, true);
    // The earth reaches the lower edge: without the sky nothing changes there.
    CHECK(desk_changed_by(&d, (spfx_rect){4, h - 40, 300, 30}, hide_sky) < 0.05f);
    spfx_set_active(ses_world(d.ses), sky, true);
  }
  desk_close(&d);
}

TEST(the_scene_page_lists_everything_with_a_script_when_asked) {
  desk d;
  if (!desk_open(&d, "lively", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  CHECK(desk_press(&d, "lively/more"));
  desk_frames(&d, 4);
  CHECK(d.look->all_lively);
  CHECK(!desk_has(&d, "lively/more"));
  desk_close(&d);
}

// Before the first jump there is no path to keep clear, but the card must not stand where it will go.
TEST(the_card_leaves_the_middle_free_in_a_small_window) {
  desk d;
  if (!desk_open_sized(&d, "middle", LOOK_CANVAS, 1280, 720)) return;
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_click(&d, fox.x, fox.y);
  desk_frames(&d, 20);
  spfx_rect card = card_of(&d);
  CHECK(card.x < 20 || card.x + card.w > 1280 - 20);
  CHECK(!over(card, desk_place(&d, -6, 0.8f)));
  CHECK(!over(card, desk_place(&d, -3.5f, 0.6f)));
  desk_close(&d);
}

static void check_same_stretch(desk *d) {
  spfx_rect scene = d->look->scene;
  spfx_vec2 fox = desk_place(d, -6, 0.8f), ledge = desk_place(d, 3, 4);
  CHECK(over(scene, fox));
  CHECK(over(scene, ledge));
  CHECK((ledge.x - fox.x) / scene.w > 0.4f); // Not merely far away.
}

// The same moment is to be compared, so what was in view stays in view, and coming back changes nothing.
TEST(another_arrangement_shows_the_same_stretch) {
  desk d;
  if (!desk_open(&d, "stretch", LOOK_CANVAS, LOOK_DARK, 1)) return;
  const float before = ses_view_zoom(d.ses);
  static const look_way ways[] = {LOOK_BENCH, LOOK_PAGES, LOOK_CANVAS};
  for (size_t i = 0; i < LOOK_COUNT(ways); i++) {
    look_set_way(d.look, ways[i]);
    desk_frames(&d, 6);
    check_same_stretch(&d);
  }
  CHECK_NEAR(ses_view_zoom(d.ses), before, before * 0.01f);
  // While the game runs its camera shows it. The view follows after Stop.
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 6);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_EDITING);
  check_same_stretch(&d);
  desk_close(&d);
}

// An outline that ends where the view ends is left open there: the thing goes on.
TEST(an_outline_is_open_where_the_view_ends) {
  look_line line[SES_OUTLINE_POINTS];
  ses_outline_point p[4] = {{{0, 0}, false}, {{9, 0}, false}, {{9, 5}, false}, {{0, 5}, false}};
  CHECK_INT(look_outline_lines(p, 4, line), 1);
  CHECK_INT(line[0].count, 5); // Back to where it began.
  CHECK_NEAR(line[0].at[4].x, 0, 0);
  CHECK_NEAR(line[0].at[4].y, 0, 0);

  p[1].cut = true; // One line from the third point round to the second.
  CHECK_INT(look_outline_lines(p, 4, line), 1);
  CHECK_INT(line[0].count, 4);
  CHECK_NEAR(line[0].at[0].y, 5, 0);
  CHECK_NEAR(line[0].at[3].x, 9, 0);
  CHECK_NEAR(line[0].at[3].y, 0, 0);

  p[3].cut = true; // Two sides that don't touch.
  CHECK_INT(look_outline_lines(p, 4, line), 2);
  CHECK_INT(line[0].count, 2);
  CHECK_INT(line[1].count, 2);

  p[0].cut = p[2].cut = true; // It covers the whole view.
  CHECK_INT(look_outline_lines(p, 4, line), 0);
  CHECK_INT(look_outline_lines(p, 0, line), 0);
}

// In 3D, a model that is larger than the view, as the ground under a player is.
TEST(a_model_that_goes_on_outside_can_be_seen_to_be_chosen) {
  desk d;
  if (!desk_open(&d, "ground", LOOK_CANVAS, LOOK_DARK, 1)) return;
  select_only(&d, "Well");
  desk_press(&d, "all");
  size_t count = ses_properties(d.ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d.ses, all, count);
  const spfx_vec3 flat = {14, 0.1f, 30};
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, "transform.scale")) CHECK(ses_property_set(d.ses, &all[i], &flat, SES_EDIT_DONE));
  free(all);
  ses_view_set_mode(d.ses, SES_VIEW_3D);
  desk_frames(&d, 30);
  static const char *const names[] = {"ground-canvas", "ground-bench", "ground-pages"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_frames(&d, 30);
    ses_outline_shape shapes[4]; // Also of what is under the pointer.
    size_t got = ses_view_shapes(d.ses, shapes, 4), chosen = 0;
    for (size_t i = 0; i < got && i < 4; i++) chosen += shapes[i].selected;
    CHECK_INT(chosen, 1);
    desk_picture(&d, names[way]);
  }
  desk_close(&d);
}

static spfx_id model_of(desk *d) {
  spfx_id out = {0};
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, "mesh.mesh")) memcpy(&out, ses_property_get(d->ses, &all[i], NULL), sizeof(out));
  free(all);
  return out;
}

// Opens the list of models with the pointer and goes to another line of it with the keys.
static void choose_model(desk *d, uint32_t key, int times) {
  desk_press(d, "mesh.mesh/Model");
  desk_frames(d, 20);
  for (int i = 0; i < times; i++) desk_key(d, 0, key);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 20);
}

TEST(a_model_is_chosen_by_its_name) {
  desk d;
  if (!desk_open(&d, "models", LOOK_CANVAS, LOOK_DARK, 1)) return;
  static const char *const names[] = {"model-canvas", "model-bench", "model-pages"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    select_only(&d, "Well");
    desk_settle(&d);
    CHECK(desk_shows(&d, "well.glb"));
    const spfx_id well = model_of(&d);
    CHECK(well.value != 0);

    desk_press(&d, "mesh.mesh/Model");
    desk_frames(&d, 20);
    CHECK(desk_shows(&d, "arch.glb") && desk_shows(&d, "gate.glb") && desk_shows(&d, "None"));
    desk_picture(&d, names[way]);
    // Escape closes the list and nothing else.
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK(!desk_shows(&d, "arch.glb"));
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    CHECK(model_of(&d).value == well.value);
    CHECK(!ses_unsaved(d.ses));

    choose_model(&d, SPFX_UI_KEY_UP, 2); // None, arch, gate, well.
    CHECK(desk_shows(&d, "arch.glb") && !desk_shows(&d, "well.glb"));
    CHECK(model_of(&d).value != well.value && model_of(&d).value != 0);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    CHECK(model_of(&d).value == well.value);
    choose_model(&d, SPFX_UI_KEY_UP, 3);
    CHECK(model_of(&d).value == 0);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    CHECK(model_of(&d).value == well.value);
  }
  desk_close(&d);
}

TEST(a_model_whose_file_is_gone_is_marked) {
  desk d;
  if (!desk_open(&d, "gone", LOOK_CANVAS, LOOK_DARK, 1)) return;
  char file[1000];
  snprintf(file, sizeof(file), "%s/models/well.glb", d.root);
  CHECK(SDL_RemovePath(file));
  snprintf(file, sizeof(file), "%s/models/well.glb.meta.toml", d.root);
  CHECK(SDL_RemovePath(file));
  if (!desk_open_again(&d)) return;
  static const char *const names[] = {"gone-canvas", "gone-bench", "gone-pages"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    select_only(&d, "Well");
    desk_settle(&d);
    CHECK(desk_shows(&d, "Missing: well.glb, well"));
    desk_picture(&d, names[way]);
  }
  desk_close(&d);
}

// Several things show what they share, and one step changes all of them. Also with high contrast, as a person
// can choose it in their system while the editor runs.
TEST(several_things_are_changed_together) {
  desk d;
  if (!desk_open(&d, "several", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  static const char *const path[] = {"coin-canvas", "coin-bench", "coin-pages"};
  static const char *const coins[] = {"Ledge coin", "High coin", "Path coin"};
  for (int contrast = 0; contrast < 2; contrast++) {
    app_prefs_take(d.app, &(app_prefs){.high_contrast = contrast});
    for (int way = 0; way < LOOK_WAYS; way++) {
      look_set_way(d.look, (look_way)way);
      select_only(&d, coins[0]);
      for (int i = 1; i < 3; i++) ses_select_item(d.ses, desk_item(&d, coins[i]), SES_SELECT_ADD);
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      desk_settle(&d);
      CHECK(desk_shows(&d, "3 things"));
      CHECK(d.look->prefs.high_contrast == contrast);
      char name[40];
      snprintf(name, sizeof(name), "%s%s", path[way], contrast ? "-contrast" : "");
      desk_picture(&d, name);

      const spfx_vec3 large = {2, 2, 1};
      for (size_t i = 0; i < d.look->prop_count; i++)
        if (!strcmp(d.look->props[i].p.key, "transform.scale")) {
          CHECK(ses_property_set(d.ses, &d.look->props[i].p, &large, SES_EDIT_DONE));
          break;
        }
      spfx_vec3 scale[3] = {0};
      for (int i = 0; i < 3; i++) {
        select_only(&d, coins[i]);
        for (size_t p = 0; p < d.look->prop_count; p++)
          if (!strcmp(d.look->props[p].p.key, "transform.scale"))
            memcpy(&scale[i], d.look->props[p].value, sizeof(scale[i]));
        CHECK_NEAR(scale[i].x, 2, 1e-6);
      }
      desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
      CHECK(!ses_unsaved(d.ses)); // It was one step.
    }
  }
  desk_close(&d);
}

// What is chosen in the scene is in view in the list of things, wherever its row was before.
TEST(the_chosen_row_is_in_view) {
  desk d;
  if (!desk_open(&d, "in-view", LOOK_BENCH, LOOK_DARK, 1)) return;
  static const char *const names[] = {"Fox", "Camera", "Far coin", "Sky"};
  for (int way = LOOK_BENCH; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    for (size_t i = 0; i < LOOK_COUNT(names); i++) {
      select_only(&d, names[i]);
      char path[80];
      snprintf(path, sizeof(path), way == LOOK_BENCH ? "Outline/%s" : "index/%s", names[i]);
      spfx_rect row, list;
      if (!desk_find(&d, path, &row)) continue;
      if (!desk_find(&d, way == LOOK_BENCH ? "Outline" : "index", &list)) continue;
      if (row.y < list.y - 1 || row.y + row.h > list.y + list.h + 1)
        test_fail(__FILE__, __LINE__, "%s is out of view: %.0f to %.0f", names[i], (double)row.y,
                  (double)(row.y + row.h));
    }
  }
  desk_picture(&d, "index-reveals");
  desk_close(&d);
}
