// Adding things and components: the list, the place, and every way out of both.
#include "editor/support.h"

#define NEW "things to add"

static bool placing(desk *d) {
  return d->look->placing.name[0] != 0;
}

// Takes the first thing the filter finds, so that it waits for its place.
static void take(desk *d, look_do how, const char *name) {
  desk_do(d, how);
  CHECK(desk_has(d, NEW));
  desk_type(d, name);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 3);
  CHECK(!desk_has(d, NEW));
  CHECK(placing(d));
}

static spfx_vec2 middle(desk *d) {
  spfx_rect r = d->look->scene;
  return (spfx_vec2){r.x + r.w / 2, r.y + r.h / 2 - 80}; // Where no panel lies.
}

TEST(a_thing_is_put_where_the_click_is) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "click", (look_way)way, LOOK_DARK, 1)) return;
    size_t before = desk_things(&d);
    take(&d, LOOK_DO_ADD, "stone");
    CHECK(desk_has(&d, "scene/notice"));
    spfx_vec2 at = desk_place(&d, 3, 1.5f);
    desk_click(&d, at.x, at.y);
    CHECK_INT(desk_things(&d), before + 1);
    CHECK(!placing(&d));
    CHECK_NEAR(desk_number(&d, "transform.position"), 3, 0.05);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    const char *undo = ses_undo_label(d.ses);
    CHECK(undo && !strncmp(undo, "Add ", 4));
    desk_frames(&d, 30);
    CHECK(!desk_has(&d, "scene/notice"));
    desk_do(&d, LOOK_DO_UNDO); // One step.
    CHECK_INT(desk_things(&d), before);
    desk_close(&d);
  }
}

TEST(with_shift_the_next_one_is_ready_at_once) {
  desk d;
  if (!desk_open(&d, "wall", LOOK_BENCH, LOOK_DARK, 1)) return;
  size_t before = desk_things(&d);
  take(&d, LOOK_DO_ADD, "stone");
  desk_hold(&d, SPFX_KEY_LEFT_SHIFT, true);
  for (int i = 0; i < 3; i++) {
    spfx_vec2 at = desk_place(&d, (float)i * 2, 1.5f);
    desk_click(&d, at.x, at.y);
    CHECK(placing(&d));
  }
  desk_hold(&d, SPFX_KEY_LEFT_SHIFT, false);
  CHECK_INT(desk_things(&d), before + 3);
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  CHECK(!placing(&d));
  CHECK_INT(desk_things(&d), before + 3);
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1); // Escape went one step back and no further.
  desk_close(&d);
}

static void by_escape(desk *d) {
  desk_key(d, 0, SPFX_UI_KEY_ESCAPE);
}

static void by_right_click(desk *d) {
  spfx_vec2 at = middle(d);
  desk_right_click(d, at.x, at.y);
  CHECK(!desk_has(d, "Menu"));
}

static void by_choosing(desk *d) {
  CHECK(desk_press(d, "Outline/Hills"));
}

static void by_playing(desk *d) {
  desk_do(d, LOOK_DO_PLAY);
  desk_until(d, SES_PLAYING);
  CHECK(!placing(d));
  desk_stop(d);
}

static void by_leaving(desk *d) {
  desk_do(d, LOOK_DO_WAY);
  desk_frames(d, 4);
}

TEST(what_waits_for_its_place_can_be_given_up) {
  static void (*const ways_out[])(desk *d) = {by_escape, by_right_click, by_choosing, by_playing, by_leaving};
  desk d;
  if (!desk_open(&d, "given_up", LOOK_BENCH, LOOK_DARK, 1)) return;
  size_t before = desk_things(&d);
  for (size_t i = 0; i < LOOK_COUNT(ways_out); i++) {
    take(&d, LOOK_DO_ADD, "stone");
    ways_out[i](&d);
    CHECK(!placing(&d));
    desk_frames(&d, 20);
    CHECK(!desk_has(&d, "scene/notice"));
    CHECK_INT(desk_things(&d), before);
  }
  CHECK(ses_undo_label(d.ses) == NULL);

  desk_do(&d, LOOK_DO_ADD); // The list itself, too.
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  CHECK(!desk_has(&d, NEW));
  CHECK(!placing(&d));
  desk_close(&d);
}

TEST(the_view_moves_while_a_place_is_looked_for) {
  desk d;
  if (!desk_open(&d, "looking", LOOK_BENCH, LOOK_DARK, 1)) return;
  take(&d, LOOK_DO_ADD, "stone");
  spfx_vec2 at = middle(&d), before = desk_place(&d, 0, 0);
  desk_right_drag(&d, at.x, at.y, at.x + 90, at.y + 40);
  spfx_vec2 after = desk_place(&d, 0, 0);
  CHECK_NEAR(after.x - before.x, 90, 1);
  CHECK(placing(&d));
  desk_wheel(&d, 0, 2);
  CHECK(fabsf(desk_place(&d, 0, 0).y - after.y) > 20);
  float zoom = ses_view_zoom(d.ses);
  desk_do(&d, LOOK_DO_CLOSER);
  CHECK(ses_view_zoom(d.ses) > zoom);
  CHECK(placing(&d));
  desk_close(&d);
}

TEST(a_thing_is_dragged_out_of_the_list) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "dragged", (look_way)way, LOOK_DARK, 1)) return;
    size_t before = desk_things(&d);
    spfx_vec2 to = desk_place(&d, -2, 3);
    for (int turn = 0; turn < 3; turn++) {
      desk_do(&d, LOOK_DO_ADD);
      spfx_rect row;
      if (!desk_find(&d, NEW "/Sprite", &row)) break;
      desk_move(&d, row.x + 20, row.y + row.h / 2);
      desk_down(&d);
      for (int i = 1; i <= 8; i++)
        desk_move(&d, row.x + 20 + (to.x - row.x - 20) * (float)i / 8, row.y + (to.y - row.y) * (float)i / 8);
      CHECK(placing(&d) && d.look->placing.carried);
      if (turn == 0) { // Escape while it is carried.
        desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
        CHECK(!placing(&d));
        desk_up(&d);
      } else if (turn == 1) { // Let go over a panel.
        spfx_rect panel;
        CHECK(desk_find(&d,
                        way == LOOK_CANVAS  ? "pill"
                        : way == LOOK_BENCH ? "Outline"
                                            : "controls",
                        &panel));
        desk_move(&d, panel.x + 12, panel.y + panel.h / 2);
        desk_up(&d);
      } else {
        desk_up(&d);
      }
      desk_frames(&d, 4);
      CHECK(!placing(&d));
      CHECK(!desk_has(&d, NEW));
      CHECK_INT(desk_things(&d), before + (turn == 2));
    }
    CHECK_NEAR(desk_number(&d, "transform.position"), -2, 0.05);
    desk_close(&d);
  }
}

TEST(a_new_thing_snaps_and_lies_in_what_it_was_added_to) {
  desk d;
  if (!desk_open(&d, "inside", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Coins");
  desk_do(&d, LOOK_DO_SNAP);
  desk_do(&d, LOOK_DO_ADD_INSIDE);
  CHECK(desk_shows(&d, "Goes into Coins"));
  desk_type(&d, "coin");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 3);
  CHECK(desk_shows(&d, "Click where coin.png goes. It will lie in Coins."));
  CHECK(look_steps_show(d.look));
  spfx_vec2 at = desk_place(&d, 2.3f, 3.2f);
  desk_click(&d, at.x, at.y);
  CHECK_STR(desk_parent(&d, desk_chosen(&d)), "Coins");
  CHECK_NEAR(desk_number(&d, "transform.position"), 2, 1e-4);
  CHECK(!look_steps_show(d.look));
  desk_close(&d);
}

TEST(a_filter_that_finds_nothing_adds_nothing) {
  desk d;
  if (!desk_open(&d, "none", LOOK_PAGES, LOOK_DARK, 1)) return;
  desk_do(&d, LOOK_DO_ADD);
  desk_type(&d, "dragon");
  desk_frames(&d, 3);
  CHECK(desk_shows(&d, "Nothing is called that."));
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  CHECK(desk_has(&d, NEW)); // It waits for another word.
  CHECK(!placing(&d));
  desk_close(&d);
}

TEST(an_empty_scene_says_how_to_begin) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "empty", (look_way)way, way == LOOK_PAGES ? LOOK_LIGHT : LOOK_DARK, 1)) return;
    CHECK(!desk_has(&d, "empty scene"));
    desk_do(&d, LOOK_DO_ALL);
    desk_do(&d, LOOK_DO_DELETE);
    CHECK_INT(desk_things(&d), 0);
    if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST);
    desk_frames(&d, 20);
    CHECK(desk_shows(&d, "Nothing here yet."));
    desk_picture(&d, way == 0 ? "empty-canvas" : way == 1 ? "empty-bench" : "empty-pages");
    CHECK(desk_press(&d, "empty scene/Add something"));
    desk_frames(&d, 5);
    CHECK(desk_has(&d, NEW));
    desk_type(&d, "sprite");
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 3);
    CHECK(!desk_has(&d, "empty scene")); // It would be in the way of the click.
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 5);
    CHECK_INT(desk_things(&d), 1);
    CHECK(!desk_has(&d, "empty scene"));
    desk_close(&d);
  }
}

// ---- Components ----

TEST(a_component_is_added_opened_and_removed) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "component", (look_way)way, LOOK_DARK, 1)) return;
    desk_select(&d, "Path coin");
    size_t before = d.look->section_count;
    CHECK(desk_press(&d, "add part"));
    desk_frames(&d, 20);
    CHECK(desk_press(&d, "components to add/Light"));
    desk_frames(&d, 30);
    CHECK_INT(d.look->section_count, before + 1);
    CHECK(desk_has(&d, "light.energy")); // Its values are there to be changed, also where most are folded.
    spfx_rect r;
    if (desk_find(&d, "light.energy", &r)) CHECK(r.y >= 0 && r.y + r.h <= (float)d.height);
    CHECK(desk_press(&d, "What can be done with Light"));
    desk_frames(&d, 3);
    CHECK(desk_press(&d, "Menu/Remove Light"));
    desk_frames(&d, 5);
    CHECK_INT(d.look->section_count, before);
    CHECK(!desk_has(&d, "light.energy"));
    desk_do(&d, LOOK_DO_UNDO);
    CHECK_INT(d.look->section_count, before + 1);
    CHECK(!desk_has(&d, "What can be done with Transform")); // Everything has a place.
    desk_close(&d);
  }
}
