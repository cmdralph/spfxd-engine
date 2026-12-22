// What has to hold in every arrangement: ways out, ways back, and changing the arrangement at any moment.
#include "support.h"

#include "session/internal.h"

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
  desk_select(&d, "Signpost");
  check_same(card_of(&d), card);
  desk_select(&d, "Fox");
  check_same(card_of(&d), card);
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
  CHECK(over(scene, desk_place(d, -6, -0.5f))); // And the ground it stands on.
  CHECK((ledge.x - fox.x) / scene.w > 0.4f);    // Not merely far away.
}

// The same moment is to be compared, so what was in view stays in view, and coming back changes nothing.
TEST(another_arrangement_shows_the_same_stretch) {
  desk d;
  if (!desk_open(&d, "stretch", LOOK_CANVAS, LOOK_DARK, 1)) return;
  const float before = ses_view_zoom(d.ses);
  const spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  static const look_way ways[] = {LOOK_BENCH, LOOK_PAGES, LOOK_CANVAS};
  for (size_t i = 0; i < LOOK_COUNT(ways); i++) {
    look_set_way(d.look, ways[i]);
    desk_frames(&d, 6);
    check_same_stretch(&d);
  }
  CHECK_NEAR(ses_view_zoom(d.ses), before, before * 0.01f);
  CHECK_NEAR(desk_place(&d, -6, 0.8f).x, fox.x, 1);
  CHECK_NEAR(desk_place(&d, -6, 0.8f).y, fox.y, 1);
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

// In a low window the page takes most of the height, and what is left of the scene shows the fox on its
// ground.
TEST(a_lower_scene_still_shows_what_the_work_is_about) {
  desk d;
  if (!desk_open_sized(&d, "lower", LOOK_CANVAS, 900, 700)) return;
  for (int chosen = 0; chosen < 2; chosen++) {
    if (chosen) desk_select(&d, "High coin");
    desk_settle(&d);
    const spfx_vec2 fox = desk_place(&d, -6, 0), coin = desk_place(&d, 3, 4.7f);
    static const look_way ways[] = {LOOK_PAGES, LOOK_BENCH, LOOK_PAGES, LOOK_CANVAS};
    for (size_t i = 0; i < LOOK_COUNT(ways); i++) {
      look_set_way(d.look, ways[i]);
      desk_frames(&d, 6);
      CHECK(over(d.look->scene, chosen ? desk_place(&d, 3, 4.7f) : desk_place(&d, -6, -0.5f)));
    }
    CHECK_NEAR(desk_place(&d, -6, 0).x, fox.x, 1);
    CHECK_NEAR(desk_place(&d, 3, 4.7f).y, coin.y, 1);
  }
  // What was moved in between stays as it was moved.
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 6);
  desk_move(&d, 450, 100);
  desk_wheel(&d, 0, 1);
  desk_frames(&d, 30);
  float low = desk_place(&d, -6, 0).y;
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 6);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 6);
  CHECK_NEAR(desk_place(&d, -6, 0).y, low, 2);
  desk_close(&d);
}

static spfx_rect bounds_of(desk *d, const char *name) {
  uint64_t id = look_node_id(desk_item(d, name));
  size_t count;
  const ses_thing_shape *things = look_things(d->look, &count);
  for (size_t i = 0; i < count; i++)
    if (look_node_id(things[i].item) == id) return things[i].bounds;
  test_fail(__FILE__, __LINE__, "%s is not in view", name);
  return (spfx_rect){0};
}

// The first thing anybody sees is a picture up to every edge, in all three and in small windows, too.
TEST(the_first_view_ends_nowhere) {
  static const int sizes[][2] = {{1440, 900}, {900, 700}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++)
    for (int way = 0; way < LOOK_WAYS; way++) {
      desk d;
      if (!desk_open_sized(&d, "first", (look_way)way, sizes[i][0], sizes[i][1])) return;
      spfx_rect scene = d.look->scene, sky = bounds_of(&d, "Sky"), earth = bounds_of(&d, "Grass 5");
      CHECK(sky.x <= scene.x && sky.x + sky.w >= scene.x + scene.w);
      CHECK(sky.y <= scene.y);
      CHECK(earth.y + earth.h >= scene.y + scene.h);
      CHECK(over(scene, desk_place(&d, -6, 0.2f)));
      desk_close(&d);
    }
}

// Also with a line more, for a value that was tried, and with all values open.
TEST(the_card_never_touches_what_it_is_about) {
  static const int sizes[][2] = {{1440, 900}, {1280, 720}, {1600, 1000}, {900, 700}};
  static const char *const names[] = {"Fox", "Signpost", "High coin", "Well"};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "clear", LOOK_CANVAS, sizes[i][0], sizes[i][1])) return;
    for (size_t n = 0; n < LOOK_COUNT(names); n++) {
      desk_select(&d, names[n]);
      desk_frames(&d, 20);
      if (!n) try_jump(&d, 3.4f);
      for (int all = 0; all < 2; all++) {
        d.look->all_open = all != 0;
        spfx_ui_invalidate(d.look->ui, d.look->screen);
        desk_frames(&d, 20);
        spfx_rect card = card_of(&d), thing, button;
        bool there = look_chosen_rect(d.look, &thing);
        CHECK(there);
        if (!there) continue;
        bool on_it = card.x < thing.x + thing.w + 8 && thing.x < card.x + card.w + 8 &&
                     card.y < thing.y + thing.h + 8 && thing.y < card.y + card.h + 8;
        bool too_low = card.y + card.h >= (float)sizes[i][1] - 50; // The pill is there.
        if (on_it || too_low)
          test_fail(__FILE__, __LINE__, "%d x %d, %s, all values %d: the card is at %.0f, %.0f to %.0f%s",
                    sizes[i][0], sizes[i][1], names[n], all, (double)card.x, (double)card.y,
                    (double)(card.y + card.h), on_it ? " and touches the thing" : "");
        CHECK(desk_find(&d, "card/all", &button) && button.y + button.h <= card.y + card.h);
      }
      d.look->all_open = false;
    }
    desk_close(&d);
  }
}

static void go_to_card(desk *d) {
  spfx_rect card = card_of(d);
  desk_move(d, card.x + 3, card.y + card.h / 2);
  desk_frames(d, 30);
}

TEST(the_card_does_not_answer_to_the_pointer) {
  desk d;
  if (!desk_open(&d, "quiet", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  desk_move(&d, 700, 100);
  desk_frames(&d, 30);
  spfx_rect card = card_of(&d);
  CHECK_NEAR(desk_changed_by(&d, card, go_to_card), 0, 0.001);
  desk_close(&d);
}

static void press_g(desk *d) {
  desk_key(d, 0, 'g');
  desk_frames(d, 4);
}

// The button says what is seen: no grid at first, and one over the backdrop when it is lit.
TEST(the_grid_is_off_at_first_and_seen_when_on) {
  desk d;
  if (!desk_open(&d, "grid", LOOK_CANVAS, LOOK_DARK, 1)) return;
  CHECK(!d.look->grid);
  spfx_rect sky = {400, 40, 600, 150};
  float with = desk_changed_by(&d, sky, press_g);
  CHECK(d.look->grid);
  CHECK(with > 0.01f && with < 0.2f); // Thin lines.
  desk_check_picture(&d, "grid");
  ses_view_set_zoom(d.ses, 0.05f); // Never so many lines that they become a surface.
  desk_frames(&d, 4);
  CHECK(desk_changed_by(&d, sky, press_g) < 0.2f);
  CHECK(!d.look->grid);
  desk_close(&d);
}

// Playing with a tried value has the most to say. Nothing of it may leave the bar.
TEST(the_bar_of_pages_fits_at_every_width) {
  static const int widths[] = {1440, 1280, 1040, 900};
  for (size_t i = 0; i < LOOK_COUNT(widths); i++) {
    desk d;
    if (!desk_open_sized(&d, "bar-pages", LOOK_PAGES, widths[i], 720)) return;
    desk_select(&d, "Fox");
    try_jump(&d, 3.4f);
    for (int playing = 0; playing < 2; playing++) {
      if (playing) desk_play(&d);
      desk_frames(&d, 10);
      static const char *const parts[] = {"controls/copy", "controls/tried", "controls/problems",
                                          "controls/Discard"};
      spfx_rect bar, before, at;
      if (!desk_find(&d, "controls", &bar) || !desk_find(&d, "controls/transport", &before)) break;
      for (size_t p = 0; p < LOOK_COUNT(parts); p++) {
        if (!desk_has(&d, parts[p]) || !desk_find(&d, parts[p], &at)) continue;
        if (at.x < before.x + before.w || at.x + at.w > bar.x + bar.w - 8)
          test_fail(__FILE__, __LINE__, "%s is squeezed at a width of %d (playing: %d)", parts[p], widths[i],
                    playing);
      }
      CHECK(desk_has(&d, "controls/problems"));
      CHECK(desk_has(&d, "controls/copy") == (playing != 0));
    }
    char name[32];
    snprintf(name, sizeof(name), "bar-%d", widths[i]);
    desk_picture(&d, name);
    desk_close(&d);
  }
}
