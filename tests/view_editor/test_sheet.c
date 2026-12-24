// The sheet of a narrow window comes up over the scene. What is chosen stands above it, and the view that was
// there before gives way where the sheet lies over it.
#include "look/canvas.h"
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <string.h>

static void check_above_the_sheet(desk *d, const char *what) {
  spfx_rect thing = {0}, pill = {0};
  CHECK(look_chosen_rect(d->look, &thing) && desk_find(d, "pill", &pill));
  if (thing.y < 0 || thing.y + thing.h > pill.y)
    test_fail(__FILE__, __LINE__, "%s: it is at %.0f to %.0f, the pill at %.0f", what, (double)thing.y,
              (double)(thing.y + thing.h), (double)pill.y);
}

// Chosen there, or chosen here and the view moved there since. The way back shows the old view.
TEST(what_is_chosen_stands_above_the_sheet_after_a_switch) {
  for (int before = 0; before < 2; before++)
    for (int from = LOOK_BENCH; from < LOOK_WAYS; from++) {
      desk d;
      if (!desk_open_sized(&d, "sheet-switch", LOOK_CANVAS, 800, 700)) return;
      if (before) desk_select(&d, "Fox");
      switch_to(&d, (look_way)from);
      if (before) {
        spfx_rect s = d.look->scene;
        desk_right_drag(&d, s.x + s.w / 2, s.y + 60, s.x + s.w / 2 + 10, s.y + 100);
      } else {
        desk_select(&d, "Fox");
      }
      desk_frames(&d, 30);
      seen there = seen_now(&d);
      switch_to(&d, LOOK_CANVAS);
      check_above_the_sheet(&d, desk_way_names[from]);
      seen here = seen_now(&d);
      switch_to(&d, (look_way)from);
      check_same_view(&d, &there, "the way back");
      switch_to(&d, LOOK_CANVAS);
      check_same_view(&d, &here, "Canvas again");
      desk_close(&d);
    }
}

TEST(a_view_that_a_hand_left_under_the_sheet_stays) {
  desk d;
  if (!desk_open_sized(&d, "sheet-left", LOOK_CANVAS, 800, 700)) return;
  desk_select(&d, "Fox");
  desk_settle(&d);
  desk_right_drag(&d, 500, 60, 500, 260);
  desk_frames(&d, 30);
  check_round_trips(&d, "moved under the sheet");
  desk_close(&d);
}

// The sheet comes over both. Whoever clicked the soil wants to see it, but not nothing else.
TEST(a_sheet_that_comes_over_the_soil_leaves_the_player_in_view) {
  static const int sizes[][2] = {{800, 700}, {800, 640}, {800, 600}, {720, 600}, {880, 680}};
  for (int i = 0; i < 10; i++) { // In a low window the Fox stands where the sheet will be.
    desk d;
    if (!desk_open_sized(&d, "soil-sheet", LOOK_CANVAS, sizes[i / 2][0], sizes[i / 2][1])) return;
    if (i & 1) press(&d, LOOK_DO_MODE);
    CHECK(share_of(&d, "Fox") > 0.99f);
    click_under_the_fox(&d);
    CHECK(d.look->sides.sheet);
    CHECK(!strncmp(desk_chosen(&d), "Grass", 5) || !strcmp(desk_chosen(&d), "Ground"));
    CHECK(measured(see(&d, NULL)) > 0.1f);
    check_whole(&d, "Fox", "a sheet over the soil");
    desk_close(&d);
  }
}

// The Well is a little too high for the room above the sheet, and the Fox can't be shown beside it from here.
// Giving up a part of it would help nobody.
TEST(what_is_a_little_too_large_comes_in_whole_if_the_fox_is_lost_anyway) {
  desk d;
  if (!desk_open_sized(&d, "sheet-high", LOOK_CANVAS, 800, 700)) return;
  press(&d, LOOK_DO_MODE);
  desk_select(&d, "Low ledge");
  desk_settle(&d);
  ses_pose pose = ses_view_pose(d.ses);
  pose.focus = (spfx_vec3){-10.2315f, 2.3544f, 0};
  pose.distance = 4.8745f;
  pose.yaw = 28.09f;
  pose.pitch = -14.96f;
  ses_view_set_pose(d.ses, pose);
  desk_frames(&d, 4);
  CHECK(d.look->sides.sheet && free_share(&d, "Fox") < 0.01f);
  choose_in_list(&d, "Well");
  CHECK(free_share(&d, "Well") > 0.9f);
  CHECK(free_share(&d, "Fox") > 0.3f);
  desk_close(&d);
}

// Chosen while only the header was there, it comes out when the sheet opens. The view from before is too low
// now.
TEST(the_way_back_from_another_depth_stays_above_a_sheet_that_opened_since) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!desk_open_sized(&d, "sheet-turn", LOOK_CANVAS, 800, 700)) return;
    if (deep) press(&d, LOOK_DO_MODE);
    desk_select(&d, "Well");
    desk_press(&d, "card/head/fold");
    desk_select(&d, "Fox");
    spfx_rect fox = {0};
    CHECK(whole_rect(&d, &fox));
    const spfx_vec2 by = {400 - fox.x - fox.w / 2, 500 - fox.y - fox.h / 2};
    ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
    desk_frames(&d, 4);
    press(&d, LOOK_DO_MODE);
    desk_press(&d, "card/head/fold");
    desk_settle(&d);
    check_above_the_sheet(&d, "the sheet opened");
    press(&d, LOOK_DO_MODE);
    check_above_the_sheet(&d, deep ? "back in 3D" : "back in 2D");
    desk_close(&d);
  }
}

TEST(the_way_back_goes_on_when_the_sheet_lifts_something) {
  desk d;
  if (!desk_open_sized(&d, "lifted", LOOK_CANVAS, 800, 700)) return;
  desk_do(&d, LOOK_DO_NOTHING);
  desk_frames(&d, 40);
  const seen before = seen_now(&d);
  press(&d, LOOK_DO_MODE);
  desk_select(&d, "Fox"); // The sheet comes.
  desk_frames(&d, 40);
  press(&d, LOOK_DO_NOTHING);
  press(&d, LOOK_DO_MODE);
  check_same_view(&d, &before, "D again");
  desk_close(&d);
}

TEST(what_was_cut_off_at_the_side_stands_above_the_sheet_as_a_whole) {
  static const float cut[] = {0.3f, 0.8f};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!desk_open_sized(&d, "sheet-cut", LOOK_PAGES, 800, 700)) return;
    desk_select(&d, "Well");
    spfx_rect r = {0};
    CHECK(whole_rect(&d, &r));
    put_at_the_right(&d, -cut[i] * r.w);
    switch_to(&d, LOOK_CANVAS);
    check_in_view(&d, 0.99f, "above the sheet");
    check_above_the_sheet(&d, "cut off at the side");
    desk_close(&d);
  }
}

// The sheet covers the lower half, so with depth the view steps back until both have room above it. A wider
// window has no sheet, and nothing is a reason for that any more.
TEST(a_window_made_narrow_and_wide_again_shows_the_same_as_before) {
  static const char *const pair[] = {"Fox", "Well"};
  static const int sizes[][2] = {{1440, 900}, {1280, 720}};
  for (int i = 0; i < 8; i++) {
    const bool deep = i & 1, pinned = i & 2;
    const int *size = sizes[i / 4];
    desk d;
    if (!desk_open_sized(&d, "narrow-wide", LOOK_CANVAS, size[0], size[1])) return;
    if (deep) press(&d, LOOK_DO_MODE);
    choose_both(&d, pair, 2);
    if (pinned) press(&d, LOOK_DO_PIN_OUTLINE);
    if (pinned) press(&d, LOOK_DO_PIN_CARD);
    desk_frames(&d, 60);
    const ses_pose before = ses_view_pose(d.ses);
    const spfx_rect fox = on_screen(&d, "Fox");
    for (int round = 0; round < 2; round++) {
      desk_resize(&d, 880, 700);
      desk_frames(&d, 60);
      CHECK(d.look->sides.sheet);
      for (int k = 0; k < 2; k++) check_whole(&d, pair[k], "above the sheet");
      desk_resize(&d, size[0], size[1]);
      desk_frames(&d, 60);
      const ses_pose now = ses_view_pose(d.ses);
      const spfx_rect is = on_screen(&d, "Fox");
      if (fabsf(now.distance / before.distance - 1) > 0.001f || fabsf(now.zoom / before.zoom - 1) > 0.001f ||
          fabsf(is.x - fox.x) > 0.5f || fabsf(is.y - fox.y) > 0.5f || fabsf(is.w - fox.w) > 0.5f)
        test_fail(__FILE__, __LINE__,
                  "%s%s%d wide: the Fox was at %.1f %.1f, %.1f wide, and is at %.1f %.1f, %.1f wide",
                  deep ? "with depth, " : "", pinned ? "pinned, " : "", size[0], (double)fox.x, (double)fox.y,
                  (double)fox.w, (double)is.x, (double)is.y, (double)is.w);
    }
    desk_close(&d);
  }
}

TEST(a_view_that_was_moved_above_the_sheet_stays_in_a_wide_window) {
  desk d;
  if (!desk_open_sized(&d, "moved-narrow", LOOK_CANVAS, 1440, 900)) return;
  desk_select(&d, "Fox");
  desk_resize(&d, 800, 700);
  desk_frames(&d, 60);
  desk_right_drag(&d, 500, 60, 540, 90);
  desk_frames(&d, 30);
  const ses_pose moved = ses_view_pose(d.ses);
  desk_resize(&d, 1440, 900);
  desk_frames(&d, 60);
  const ses_pose now = ses_view_pose(d.ses);
  CHECK_NEAR(now.center.x, moved.center.x, 0.001f);
  CHECK_NEAR(now.center.y, moved.center.y, 0.001f);
  desk_close(&d);
}

// The narrow window has shown it for a while, but where somebody goes on to work it hasn't been seen yet.
TEST(what_only_a_narrow_window_showed_still_comes_into_view_in_the_next_arrangement) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!desk_open_sized(&d, "sheet-since", LOOK_CANVAS, 1440, 900)) return;
    if (deep) desk_do(&d, LOOK_DO_MODE);
    for (int i = 0; i < 2; i++) desk_right_drag(&d, 1300, 200, 300, 200);
    desk_select(&d, "Fox");
    desk_frames(&d, 30);
    CHECK(free_share(&d, "Fox") < 0.01f);
    seen before = seen_now(&d);
    desk_resize(&d, 800, 700);
    desk_frames(&d, 40);
    check_whole(&d, "Fox", "above the sheet");
    desk_resize(&d, 1440, 900);
    desk_frames(&d, 40);
    check_same_view(&d, &before, "wide again");
    switch_to(&d, LOOK_PAGES);
    check_whole(&d, "Fox", "in the next arrangement");
    desk_close(&d);
  }
}

// Above the sheet it was in view already. But where the window is wide again it isn't, and that it was chosen
// once more still counts. Without that, somebody has left it out of view.
TEST(what_is_chosen_again_above_the_sheet_comes_into_the_next_arrangement) {
  for (int i = 0; i < 4; i++) {
    const bool deep = i & 1, again = i & 2;
    desk d;
    if (!open_with(&d, "sheet-again", deep, "Fox")) return;
    go_far_away(&d);
    CHECK(free_share(&d, "Fox") < 0.01f);
    desk_resize(&d, 800, 700);
    desk_frames(&d, 40);
    check_whole(&d, "Fox", "above the sheet");
    if (again) desk_select(&d, "Fox");
    desk_resize(&d, 1440, 900);
    desk_frames(&d, 40);
    CHECK(free_share(&d, "Fox") < 0.01f);
    switch_to(&d, LOOK_BENCH);
    if (again)
      check_whole(&d, "Fox", "in the Workbench");
    else
      CHECK(free_share(&d, "Fox") < 0.01f);
    desk_close(&d);
  }
}

// First its header moves the view, and then the whole sheet does. A wide window has neither.
TEST(a_sheet_that_opened_later_leaves_nothing_behind_in_a_wide_window) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!desk_open_sized(&d, "sheet-twice", LOOK_CANVAS, 1440, 900)) return;
    if (deep) press(&d, LOOK_DO_MODE);
    desk_select(&d, "Fox");
    const spfx_rect fox = on_screen(&d, "Fox");
    const spfx_vec2 by = {200 - fox.x, 890 - fox.y - fox.h}; // Low, where a lower window ends above it.
    ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
    desk_frames(&d, 30);
    seen before = seen_now(&d);
    d.look->sheet_closed = true;
    desk_resize(&d, 800, 700);
    desk_frames(&d, 60);
    check_whole(&d, "Fox", "above the header");
    const spfx_rect above = on_screen(&d, "Fox");
    desk_press(&d, "card/head/fold");
    desk_frames(&d, 60);
    check_whole(&d, "Fox", "above the sheet");
    CHECK(on_screen(&d, "Fox").y < above.y - 1);
    desk_resize(&d, 1440, 900);
    desk_frames(&d, 60);
    check_same_view(&d, &before, "wide again");
    desk_close(&d);
  }
}

// While a rectangle is drawn, what is chosen changes all the time. Once it is let go, that is a choice like a
// click, so the wide window doesn't go back to the view from before it.
static void choose_above_the_sheet(bool by_rectangle, bool game) {
  desk d;
  if (!open_with(&d, "sheet-box", false, "Fox")) return;
  static const char *const backdrops[] = {"Sky", "Hills"}; // Or the rectangle would begin on them.
  for (int i = 0; i < 2; i++)
    CHECK(spfx_doc_remove(d.ses->store, ses_at(d.ses, desk_item(&d, backdrops[i]).id)));
  const spfx_rect at = on_screen(&d, "Fox");
  const spfx_vec2 by = {500 - at.x, 890 - at.y - at.h};
  ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
  desk_frames(&d, 30);
  desk_resize(&d, 800, 700);
  desk_frames(&d, 40);
  check_whole(&d, "Fox", "above the sheet");
  const ses_item coin = desk_item(&d, "Path coin");
  put_thing(&d, "Path coin", 0, 0, 0);
  const spfx_rect fox = on_screen(&d, "Fox"), was = on_screen(&d, "Path coin");
  put_thing(&d, "Path coin", 1, 0, 0);
  const float metre = on_screen(&d, "Path coin").x - was.x;
  // Beside the Fox in the open sky.
  put_thing(&d, "Path coin", (fox.x + fox.w + 40 - was.x) / metre, (was.y - fox.y + 60) / metre, 0);
  const spfx_rect r = on_screen(&d, "Path coin");
  if (by_rectangle) {
    desk_hold(&d, SPFX_KEY_LEFT_SHIFT, true);
    desk_move(&d, r.x - 15, r.y - 15);
    desk_down(&d);
    desk_move(&d, r.x + r.w / 2, r.y + r.h / 2);
    desk_move(&d, r.x + r.w + 5, r.y + r.h + 5);
    CHECK(ses_view_box(d.ses, NULL));
    desk_frames(&d, 4);
    desk_up(&d);
    desk_hold(&d, SPFX_KEY_LEFT_SHIFT, false);
  } else {
    ses_select_item(d.ses, coin, SES_SELECT_ADD); // The panels are built again later.
  }
  desk_frames(&d, 4);
  CHECK(ses_selected(d.ses, coin));
  if (game) { // It takes the coin, so for a while only the Fox is chosen, as at first.
    desk_play(&d);
    spfx_despawn(ses_world(d.ses), ses_entity(d.ses, coin));
    desk_frames(&d, 5);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    desk_stop(&d);
    desk_frames(&d, 40);
    CHECK(ses_selected(d.ses, coin));
  }
  const float height = ses_view_pose(d.ses).center.y;
  desk_resize(&d, 1440, 900);
  desk_frames(&d, 40);
  CHECK_NEAR(ses_view_pose(d.ses).center.y, height, 0.01f);
  desk_close(&d);
}

TEST(what_a_rectangle_chose_above_the_sheet_counts_as_chosen) {
  choose_above_the_sheet(true, false);
}

TEST(what_was_chosen_before_the_panels_know_counts_as_chosen) {
  choose_above_the_sheet(false, false);
}

TEST(what_was_chosen_above_the_sheet_counts_as_chosen_also_after_a_game) {
  choose_above_the_sheet(true, true);
}
