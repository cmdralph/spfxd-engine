// What somebody does in between must not cost them the view that they come back to.
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <math.h>
#include <stdio.h>

static bool open_at_fox(desk *d, const char *name, int width, int height) {
  if (!desk_open_sized(d, name, LOOK_CANVAS, width, height)) return false;
  desk_select(d, "Fox");
  desk_do(d, LOOK_DO_FRAME);
  desk_frames(d, 30);
  return true;
}

static spfx_rect chosen_at(desk *d) {
  spfx_rect r = {0};
  CHECK(look_chosen_rect(d->look, &r));
  return r;
}

// How much of what is chosen lies in the scene, from 0 to 1.
static float in_scene(desk *d) {
  spfx_rect r = chosen_at(d), s = d->look->scene;
  float w = fminf(r.x + r.w, s.x + s.w) - fmaxf(r.x, s.x), h = fminf(r.y + r.h, s.y + s.h) - fmaxf(r.y, s.y);
  return w > 0 && h > 0 ? w * h / (r.w * r.h) : 0;
}

static void back_with_nothing_chosen(int width, int height, bool deep) {
  desk d;
  if (!desk_open_sized(&d, "nothing", LOOK_CANVAS, width, height)) return;
  if (deep) desk_do(&d, LOOK_DO_MODE);
  for (int from = 0; from < LOOK_WAYS; from++)
    for (int by = 1; by < LOOK_WAYS; by++) {
      switch_to(&d, (look_way)from);
      desk_select(&d, "Fox");
      desk_do(&d, LOOK_DO_FRAME);
      desk_frames(&d, 30);
      seen before = seen_now(&d);
      before.card = (spfx_rect){0};
      switch_to(&d, (look_way)((from + by) % LOOK_WAYS));
      desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
      desk_frames(&d, 2);
      CHECK_INT(d.look->chosen_count, 0);
      switch_to(&d, (look_way)from);
      check_same_view(&d, &before, "back with nothing chosen");
    }
  desk_close(&d);
}

TEST(going_back_with_nothing_chosen_shows_what_was_there) {
  back_with_nothing_chosen(1440, 900, false);
}

TEST(going_back_with_nothing_chosen_shows_what_was_there_with_depth) {
  back_with_nothing_chosen(800, 700, true);
}

TEST(going_back_shows_what_was_there_when_the_thing_is_deleted) {
  desk d;
  if (!open_at_fox(&d, "deleted", 1440, 900)) return;
  seen before = seen_now(&d);
  before.card = (spfx_rect){0};
  switch_to(&d, LOOK_BENCH);
  desk_do(&d, LOOK_DO_DELETE);
  CHECK_INT(d.look->chosen_count, 0);
  switch_to(&d, LOOK_CANVAS);
  check_same_view(&d, &before, "the fox is gone");
  desk_close(&d);
}

// The card waits for the end of that movement, also if somebody looks elsewhere meanwhile.
TEST(the_card_is_clear_after_changes_while_f_still_moves_the_view) {
  desk d;
  if (!desk_open_sized(&d, "during", LOOK_CANVAS, 2560, 1440)) return;
  desk_select(&d, "Fox");
  desk_frames(&d, 20);
  desk_do(&d, LOOK_DO_FRAME);
  CHECK(ses_busy(d.ses));
  look_set_way(d.look, LOOK_BENCH);
  desk_frames(&d, 3);
  switch_to(&d, LOOK_CANVAS);
  CHECK(!touches_it(&d));
  desk_close(&d);
}

// Canvas brought into view what was chosen elsewhere. From then on that is what it shows.
TEST(what_canvas_brought_into_view_stays_there) {
  desk d;
  if (!desk_open_sized(&d, "stays", LOOK_CANVAS, 1440, 900)) return;
  float down = 0;
  desk_select(&d, "Well");
  while (chosen_at(&d).y < 900 && down < 2000) {
    desk_right_drag(&d, 700, 200, 700, 300);
    down += 100;
  }
  ses_select_none(d.ses);
  desk_frames(&d, 30);
  switch_to(&d, LOOK_BENCH);
  desk_select(&d, "Well");
  switch_to(&d, LOOK_CANVAS);
  CHECK_NEAR(in_scene(&d), 1, 1e-3);
  look_ask(d.look, LOOK_DO_PIN_CARD, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 60);
  CHECK(d.look->card_pinned);
  CHECK_NEAR(in_scene(&d), 1, 1e-3);
  switch_to(&d, LOOK_PAGES);
  CHECK_NEAR(in_scene(&d), 1, 1e-3);
  desk_close(&d);
}

// Canvas has the size that it had.
TEST(a_wider_panel_in_the_workbench_changes_nothing_in_canvas) {
  desk d;
  if (!open_at_fox(&d, "wider", 1440, 900)) return;
  seen before = seen_now(&d);
  switch_to(&d, LOOK_BENCH);
  float was = d.look->scene.w;
  spfx_rect line = {0};
  CHECK(desk_find(&d, "Width of the outline", &line));
  desk_drag(&d, line.x + line.w / 2, 450, line.x + line.w / 2 + 60, 450);
  CHECK_NEAR(d.look->scene.w, was - 60, 1);
  switch_to(&d, LOOK_CANVAS);
  check_same_view(&d, &before, "after a wider outline");
  desk_close(&d);
}

// Also in a window that is larger or smaller now, the fox is as large as F makes it there.
TEST(what_f_brought_close_is_close_in_a_window_of_another_size) {
  static const int sizes[][2] = {{800, 700}, {1440, 560}, {1600, 1000}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!open_at_fox(&d, "size", 1440, 900)) return;
    switch_to(&d, LOOK_BENCH);
    desk_resize(&d, sizes[i][0], sizes[i][1]);
    switch_to(&d, LOOK_CANVAS);
    CHECK(d.look->sides.sheet || !touches_it(&d));
    spfx_rect there = chosen_at(&d);
    desk_do(&d, LOOK_DO_FRAME); // The card may have another side now, but that is all.
    desk_frames(&d, 30);
    spfx_rect close = chosen_at(&d);
    if (fabsf(there.h - close.h) > 1 || fabsf(there.y - close.y) > 1)
      test_fail(__FILE__, __LINE__, "%d x %d: %.0f high at %.0f, and after F %.0f at %.0f", sizes[i][0],
                sizes[i][1], (double)there.h, (double)there.y, (double)close.h, (double)close.y);
    desk_close(&d);
  }
}

// A sheet gets its height in two steps: it cuts its rows once it knows how much room they have.
static void fitted_to_the_sheet(look_way way) {
  static const char *const names[] = {"Fox", "Well", "Signpost"};
  for (size_t i = 0; i < LOOK_COUNT(names); i++) {
    desk d;
    if (!desk_open_sized(&d, "sheet", way, 800, 700)) return;
    desk_select(&d, names[i]);
    desk_do(&d, LOOK_DO_FRAME);
    desk_frames(&d, 30);
    switch_to(&d, LOOK_CANVAS);
    float there = chosen_at(&d).h;
    desk_do(&d, LOOK_DO_FRAME);
    desk_frames(&d, 30);
    if (fabsf(there - chosen_at(&d).h) > 1)
      test_fail(__FILE__, __LINE__, "%s from %s: %.0f points high, and %.0f after F", names[i],
                desk_way_names[way], (double)there, (double)chosen_at(&d).h);
    desk_close(&d);
  }
}

TEST(the_view_is_fitted_to_the_sheet_as_it_ends_up) {
  fitted_to_the_sheet(LOOK_BENCH);
}

TEST(the_view_is_fitted_to_the_sheet_coming_from_pages) {
  fitted_to_the_sheet(LOOK_PAGES);
}

// Nobody touched the card or the view while the game ran.
TEST(the_card_stays_when_the_arrangement_went_and_came_during_a_game) {
  desk d;
  if (!open_at_fox(&d, "game", 1440, 900)) return;
  for (int i = 0; i < 3; i++) desk_do(&d, LOOK_DO_CLOSER);
  desk_frames(&d, 60);
  seen before = seen_now(&d);
  desk_play(&d);
  switch_to(&d, LOOK_BENCH);
  switch_to(&d, LOOK_CANVAS);
  desk_stop(&d);
  desk_frames(&d, 60);
  check_same_view(&d, &before, "after the game");
  desk_close(&d);
}

// The wheel glides to where it was turned, and somebody who is faster gets there all the same.
TEST(a_zoom_that_glides_is_not_cut_short) {
  desk d;
  if (!desk_open_sized(&d, "glide", LOOK_CANVAS, 1440, 900)) return;
  for (int deep = 0; deep < 2; deep++) {
    if (deep) desk_do(&d, LOOK_DO_MODE);
    float heights[2];
    for (int fast = 0; fast < 2; fast++) {
      desk_do(&d, LOOK_DO_HOME);
      desk_frames(&d, 30);
      // As the wheel does in a scene with depth, and with Cmd or Ctrl in a flat one.
      ses_view_scroll(d.ses, &(ses_pointer){.position = {500, 300}, .command = true}, (spfx_vec2){0, 120}, 0);
      desk_frames(&d, 1);
      CHECK(ses_busy(d.ses));
      if (fast) {
        look_set_way(d.look, LOOK_PAGES);
        desk_frames(&d, 2);
        look_set_way(d.look, LOOK_CANVAS);
      }
      desk_frames(&d, 90);
      heights[fast] = ses_lens_edit(d.ses).height;
    }
    CHECK_NEAR(heights[1], heights[0], heights[0] * 1e-3f);
  }
  desk_close(&d);
}

// F was the last thing that was about the view, so it still counts for an arrangement that wasn't there yet.
TEST(what_f_brought_close_is_close_after_something_else_was_chosen) {
  static const char *const between[] = {NULL, "Lantern"};
  for (size_t i = 0; i < LOOK_COUNT(between); i++) {
    desk d;
    if (!open_at_fox(&d, "detour", 1440, 900)) return;
    switch_to(&d, LOOK_BENCH);
    seen before = seen_now(&d);
    if (between[i])
      desk_select(&d, between[i]);
    else
      ses_select_none(d.ses);
    desk_frames(&d, 20);
    check_same_view(&d, &before, "choosing it moved nothing");
    switch_to(&d, LOOK_CANVAS);
    desk_select(&d, "Fox");
    switch_to(&d, LOOK_BENCH);
    switch_to(&d, LOOK_PAGES);
    spfx_rect there = chosen_at(&d);
    desk_do(&d, LOOK_DO_FRAME);
    desk_frames(&d, 30);
    CHECK_NEAR(there.h, chosen_at(&d).h, 1);
    CHECK_NEAR(there.y, chosen_at(&d).y, 1);
    desk_close(&d);
  }
}

// The window gets so narrow that the card becomes a sheet, which lifts the thing above it.
TEST(what_f_brought_close_is_close_after_a_sheet_came) {
  desk d;
  if (!open_at_fox(&d, "sheet-came", 1440, 900)) return;
  float before = chosen_at(&d).y;
  desk_resize(&d, 800, 700);
  desk_frames(&d, 60);
  CHECK(d.look->sides.sheet);
  CHECK(chosen_at(&d).y < before - 50);
  switch_to(&d, LOOK_PAGES);
  float there = chosen_at(&d).h;
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 30);
  CHECK_NEAR(there, chosen_at(&d).h, 1);
  desk_close(&d);
}

// The Workbench shows more of what lies below than Canvas did, and the window is lower when Canvas comes
// back.
TEST(what_was_chosen_elsewhere_is_in_view_in_a_window_of_another_size) {
  static const int sizes[][2] = {{1440, 600}, {1300, 600}, {1440, 900}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "lower", LOOK_CANVAS, 1440, 900)) return;
    desk_select(&d, "High coin");
    desk_right_drag(&d, 700, 200, 700, 380);
    desk_frames(&d, 30);
    switch_to(&d, LOOK_BENCH);
    desk_resize(&d, sizes[i][0], sizes[i][1]);
    desk_select(&d, "Signpost");
    desk_frames(&d, 30);
    CHECK_NEAR(in_scene(&d), 1, 1e-3);
    switch_to(&d, LOOK_CANVAS);
    if (in_scene(&d) < 0.5f)
      test_fail(__FILE__, __LINE__, "%d x %d: only %.2f of it is in view", sizes[i][0], sizes[i][1],
                (double)in_scene(&d));
    desk_close(&d);
  }
}

// With a handful of things the index of Pages is as high as its rows, so each thing more makes the scene
// lower.
TEST(another_thing_in_a_small_scene_changes_no_view) {
  static const char *const gone[] = {"Sky",       "Hills",      "Night",     "Coins",     "Ground",
                                     "Low ledge", "High ledge", "West edge", "East edge", "Arch",
                                     "Gate",      "Old tree",   "Bent tree", "Lantern"};
  desk d;
  if (!desk_open_sized(&d, "small", LOOK_CANVAS, 1440, 900)) return;
  for (size_t i = 0; i < LOOK_COUNT(gone); i++) {
    desk_select(&d, gone[i]);
    desk_do(&d, LOOK_DO_DELETE);
    desk_frames(&d, 2);
  }
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 30);
  switch_to(&d, LOOK_PAGES);
  seen before = seen_now(&d);
  float high = d.look->scene.h;
  switch_to(&d, LOOK_CANVAS);
  desk_do(&d, LOOK_DO_DUPLICATE);
  desk_frames(&d, 30);
  switch_to(&d, LOOK_PAGES);
  CHECK(d.look->scene.h < high);
  CHECK_NEAR(seen_now(&d).zoom, before.zoom, 1e-3);
  desk_close(&d);
}

// ---- Chosen again ----

static void leave_the_fox(desk *d) { // It is chosen, but a hand has moved the view away.
  for (int k = 0; k < 4; k++) desk_right_drag(d, 1300, 200, 300, 200);
  desk_select(d, "Fox");
  desk_frames(d, 30);
  CHECK(share_of(d, "Fox") < 0.01f);
}

// Whoever points at something wants to see it in the next arrangement, also if it is what was chosen there.
TEST(what_is_chosen_again_elsewhere_is_shown_on_the_way_back) {
  for (int i = 0; i < 6; i++) {
    const int times = i / 2; // How often something is chosen: the Fox at once, or something else before it.
    desk d;
    if (!open_with(&d, "again", i & 1, "Signpost")) return;
    leave_the_fox(&d);
    const seen left = seen_now(&d);
    switch_to(&d, LOOK_BENCH);
    check_whole(&d, "Fox", "chosen since the view was moved");
    if (times > 1) {
      desk_select(&d, "Signpost");
      desk_frames(&d, 4);
    }
    if (times) {
      desk_select(&d, "Fox");
      desk_frames(&d, 4);
    }
    switch_to(&d, LOOK_CANVAS);
    if (times)
      check_whole(&d, "Fox", "chosen again");
    else
      check_same_view(&d, &left, "nothing chosen since");
    desk_close(&d);
  }
}

// Each has a view of its own here, and nothing new to show. However fast somebody goes through them, they
// find it.
TEST(an_arrangement_shown_for_a_moment_changes_no_view) {
  for (int i = 0; i < 12; i++) {
    static const int waits[] = {1, 2, 4};
    const look_way from = i & 2 ? LOOK_BENCH : LOOK_PAGES, by = i & 2 ? LOOK_PAGES : LOOK_BENCH;
    desk d;
    if (!open_with(&d, "moment", i & 1, "Signpost")) return;
    leave_the_fox(&d);
    seen own[LOOK_WAYS];
    own[LOOK_CANVAS] = seen_now(&d);
    switch_to(&d, by);
    own[by] = seen_now(&d);
    switch_to(&d, from);
    look_set_way(d.look, by);
    desk_frames(&d, waits[i / 4]);
    switch_to(&d, LOOK_CANVAS);
    check_same_view(&d, &own[LOOK_CANVAS], "Canvas after a moment elsewhere");
    look_set_way(d.look, from);
    desk_frames(&d, waits[i / 4]);
    switch_to(&d, by);
    check_same_view(&d, &own[by], "and back");
    desk_close(&d);
  }
}

static void go_far_away(desk *d) { // To where nothing is.
  ses_pose pose = ses_view_pose(d->ses);
  pose.center.x += 60, pose.center.y += 30;
  pose.focus.x += 60, pose.focus.y += 30;
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 4);
}

// While a game runs, what is chosen may be gone from it. It is back once the game stops, and nobody has
// chosen anything meanwhile.
TEST(a_game_that_takes_away_what_is_chosen_changes_no_view) {
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "taken", i, "Path coin")) return;
    go_far_away(&d);
    CHECK(share_of(&d, "Path coin") < 0.01f);
    desk_select(&d, "Signpost");
    desk_select(&d, "Path coin"); // It comes into view there, and somebody moves the view away again.
    switch_to(&d, LOOK_BENCH);
    go_far_away(&d);
    CHECK(share_of(&d, "Path coin") < 0.01f);
    const seen left = seen_now(&d);
    switch_to(&d, LOOK_CANVAS);
    desk_play(&d);
    ses_item coin = {0};
    CHECK_INT(ses_selection(d.ses, &coin, 1), 1);
    spfx_despawn(ses_world(d.ses), coin.entity);
    desk_frames(&d, 5);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
    desk_stop(&d);
    desk_frames(&d, 40);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    switch_to(&d, LOOK_BENCH);
    check_same_view(&d, &left, "after a game that took the coin");
    desk_close(&d);
  }
}
