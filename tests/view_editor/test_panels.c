// What is in view stays there while panels come and go at the sides, in one way and not in jumps, and what
// was chosen, moved or tried since is shown.
#include "view_editor/switch.h"

#include <math.h>
#include <string.h>

// What is chosen goes from where it is to where it ends without a step that is far longer than the others.
static void check_smooth(desk *d, look_do panel) {
  spfx_rect r = {0};
  CHECK(whole_rect(d, &r));
  float at[40], longest = 0;
  look_ask(d->look, panel, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  for (int i = 0; i < 40; i++) {
    desk_frames(d, 1);
    CHECK(whole_rect(d, &r));
    at[i] = r.x + r.w / 2;
    if (i) longest = fmaxf(longest, fabsf(at[i] - at[i - 1]));
  }
  float all = fabsf(at[39] - at[0]);
  if (longest > 40 + all / 2)
    test_fail(__FILE__, __LINE__, "it jumped %.0f points on a way of %.0f", (double)longest, (double)all);
}

static bool open_small(desk *d, const char *name, bool deep) {
  if (!desk_open_sized(d, name, LOOK_CANVAS, 1000, 700)) return false;
  if (deep) desk_do(d, LOOK_DO_MODE);
  return true;
}

TEST(what_hardly_fits_beside_the_second_panel_stays_in_view_with_depth) {
  const char *const names[] = {"Low ledge", "Old tree", "Signpost"};
  for (int i = 0; i < 3; i++) {
    desk d;
    if (!open_small(&d, "hardly", true)) return;
    choose_in_list(&d, names[i]);
    spfx_rect r = {0};
    for (int more = 0; more < 12 && whole_rect(&d, &r) && r.w < 360 && r.h < 480; more++)
      press(&d, LOOK_DO_CLOSER);
    put_at_the_right(&d, 0);
    check_smooth(&d, LOOK_DO_PIN_CARD);
    check_in_view(&d, 0.95f, "beside the card");
    check_smooth(&d, LOOK_DO_PIN_OUTLINE);
    check_in_view(&d, 0.95f, "between both panels");
    switch_to(&d, LOOK_BENCH);
    switch_to(&d, LOOK_CANVAS);
    check_in_view(&d, 0.95f, "back in Canvas");
    desk_close(&d);
  }
}

// Half cut off at the edge, then a panel, and something beside it chosen that only this panel's room shows.
static void chosen_beside_a_panel(bool deep, const char *first, const char *then) {
  desk d;
  if (!open_with(&d, "beside", deep, first)) return;
  spfx_rect r = {0};
  CHECK(whole_rect(&d, &r));
  put_at_the_right(&d, -0.45f * r.w);
  press(&d, LOOK_DO_PIN_CARD);
  desk_select(&d, then);
  desk_frames(&d, 10);
  CHECK(part_in_view(&d, NULL) > 0.3f); // Else nobody could have clicked on it.
  check_smooth(&d, LOOK_DO_PIN_CARD);
  check_in_view(&d, 0.95f, "after the panel went");
  switch_to(&d, LOOK_BENCH);
  check_in_view(&d, 0.95f, "in the Workbench");
  switch_to(&d, LOOK_CANVAS);
  check_in_view(&d, 0.95f, "back in Canvas");
  desk_close(&d);
}

// A flat scene shows the same width beside a panel, and so more above and below.
TEST(what_was_chosen_beside_a_panel_stays_in_view_when_it_goes) {
  desk d;
  if (!open_with(&d, "beside", false, "High coin")) return;
  spfx_rect r = {0};
  CHECK(whole_rect(&d, &r));
  ses_pose pose = ses_view_pose(d.ses);
  ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, pose, (spfx_vec2){0, -10 - r.y - r.h}));
  desk_do(&d, LOOK_DO_NOTHING);
  desk_frames(&d, 4);
  press(&d, LOOK_DO_PIN_CARD);
  desk_select(&d, "High coin");
  check_in_view(&d, 0.95f, "beside the panel");
  press(&d, LOOK_DO_PIN_CARD);
  check_in_view(&d, 0.95f, "after it went");
  switch_to(&d, LOOK_BENCH);
  check_in_view(&d, 0.95f, "in the Workbench");
  switch_to(&d, LOOK_CANVAS);
  check_in_view(&d, 0.95f, "back in Canvas");
  desk_close(&d);
}

TEST(what_was_chosen_beside_a_panel_stays_in_view_when_it_goes_with_depth) {
  chosen_beside_a_panel(true, "Low ledge", "Ledge coin");
}

TEST(what_a_leaving_panel_uncovered_stays_in_view_beside_the_next_one) {
  desk d;
  if (!open_with(&d, "uncovered", true, "High coin")) return;
  press(&d, LOOK_DO_PIN_OUTLINE);
  put_at_the_right(&d, -60);
  desk_do(&d, LOOK_DO_NOTHING);
  press(&d, LOOK_DO_PIN_OUTLINE);
  desk_select(&d, "High coin");
  check_in_view(&d, 0.95f, "after the outline went");
  check_smooth(&d, LOOK_DO_PIN_CARD);
  check_in_view(&d, 0.95f, "beside the card");
  desk_close(&d);
}

// The Workbench shows more above and below than Canvas does of the same width.
TEST(with_nothing_chosen_the_player_stays_in_view_in_a_lower_scene) {
  desk d;
  if (!desk_open_sized(&d, "player", LOOK_BENCH, 1440, 900)) return;
  desk_select(&d, "Fox");
  spfx_rect r = {0};
  CHECK(whole_rect(&d, &r));
  ses_pose pose = ses_view_pose(d.ses);
  const spfx_rect at = look_scene_pixels(d.look);
  pose = ses_view_shifted(d.ses, NULL, pose, (spfx_vec2){0, at.y + at.h - 20 - (r.y + r.h)});
  ses_view_set_pose(d.ses, pose);
  desk_do(&d, LOOK_DO_NOTHING);
  desk_frames(&d, 4);
  switch_to(&d, LOOK_CANVAS);
  spfx_rect pill;
  CHECK(desk_find(&d, "pill", &pill));
  pose = ses_view_pose(d.ses);
  const ses_item fox = desk_item(&d, "Fox");
  ses_measure m;
  const spfx_rect scene = look_scene_pixels(d.look);
  CHECK(ses_view_measure(d.ses, &fox, &pose, scene, scene, &m)); // Without its lantern.
  CHECK(m.bounds.y >= 0 && m.bounds.y + m.bounds.h <= pill.y);
  desk_close(&d);
}

// ---- Depth ----

static spfx_vec2 middle_now(desk *d) {
  spfx_rect r = {0};
  CHECK(whole_rect(d, &r));
  return (spfx_vec2){r.x + r.w / 2, r.y + r.h / 2};
}

TEST(what_is_chosen_stays_where_it_is_when_the_view_gets_depth_and_loses_it) {
  const char *const names[] = {"Fox", "High coin", "Well", "Far coin", "Bent tree", "Path coin"};
  for (int i = 0; i < 6; i++) {
    desk d;
    if (!open_with(&d, "turned", false, "Fox")) return;
    choose_in_list(&d, names[i]);
    for (int turns = 0; turns < 2; turns++) {
      spfx_vec2 before = middle_now(&d);
      press(&d, LOOK_DO_MODE);
      check_in_view(&d, 0.9f, turns ? "without depth" : "with depth");
      spfx_vec2 now = middle_now(&d);
      CHECK_NEAR(now.x, before.x, 12); // A model is seen from its side now.
      CHECK_NEAR(now.y, before.y, 40);
      if (!turns) desk_right_drag(&d, 900, 300, 860, 310); // Else the way back would be the old view.
    }
    desk_close(&d);
  }
}

TEST(depth_and_back_shows_what_was_there) {
  desk d;
  if (!open_with(&d, "back", false, "Fox")) return;
  desk_do(&d, LOOK_DO_NOTHING);
  seen before = seen_now(&d);
  press(&d, LOOK_DO_MODE);
  spfx_rect r = {0}, s = d.look->scene;
  desk_select(&d, "Fox");
  CHECK(whole_rect(&d, &r)); // The work is about the one who is played, if nothing is chosen.
  CHECK(r.x >= s.x && r.x + r.w <= s.x + s.w && r.y >= s.y && r.y + r.h <= s.y + s.h);
  desk_do(&d, LOOK_DO_NOTHING);
  press(&d, LOOK_DO_MODE);
  check_same_view(&d, &before, "depth and back");
  desk_close(&d);
}

static void ask_soon_after(desk *d, look_do what, int frames, look_do then) {
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, frames);
  press(d, then);
}

TEST(depth_while_a_panel_comes_is_the_same_as_after_it) {
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "hurry", false, "High coin")) return;
    desk_do(&d, LOOK_DO_FRAME);
    desk_frames(&d, 40);
    ask_soon_after(&d, i ? LOOK_DO_PIN_CARD : LOOK_DO_PIN_OUTLINE, 4, LOOK_DO_MODE);
    check_in_view(&d, 0.99f, "with depth");
    CHECK(ses_view_pose(d.ses).distance < 3);
    CHECK_NEAR(ses_view_pose(d.ses).focus.y, 4.6f, 1.5f);
    desk_close(&d);
  }
}

// ---- What was chosen, moved or tried since ----

TEST(what_was_chosen_in_a_list_during_a_game_is_shown_in_the_next_arrangement) {
  desk d;
  if (!open_with(&d, "during", false, "High coin")) return;
  put_at_the_right(&d, -400);
  switch_to(&d, LOOK_BENCH);
  switch_to(&d, LOOK_CANVAS);
  desk_select(&d, "Fox");
  desk_play(&d);
  choose_in_list(&d, "High coin");
  switch_to(&d, LOOK_PAGES);
  desk_stop(&d);
  desk_frames(&d, 40);
  CHECK_STR(desk_chosen(&d), "High coin");
  check_in_view(&d, 0.95f, "changed before the stop");
  desk_close(&d);
}

TEST(what_was_chosen_during_a_game_is_shown_when_the_arrangement_changes_after_it) {
  desk d;
  if (!desk_open_sized(&d, "later", LOOK_BENCH, 1440, 900)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  choose_in_list(&d, "Far coin");
  desk_stop(&d);
  desk_frames(&d, 40);
  switch_to(&d, LOOK_PAGES);
  check_in_view(&d, 0.95f, "changed after the stop");
  desk_close(&d);
}

// As typing into both fields does.
static void put(desk *d, float x, float y) {
  spfx_property all[256];
  size_t count = ses_properties(d->ses, all, 256);
  for (size_t i = 0; i < count && i < 256; i++) {
    if (strcmp(all[i].key, "transform.position") != 0) continue;
    spfx_vec3 at = *(const spfx_vec3 *)ses_property_get(d->ses, &all[i], NULL);
    at.x += x;
    at.y += y;
    CHECK(ses_property_set(d->ses, &all[i], &at, SES_EDIT_DONE));
  }
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 40);
}

TEST(what_was_sent_far_away_comes_into_view_in_the_next_arrangement) {
  desk d;
  if (!open_with(&d, "far", false, "Fox")) return;
  put(&d, 14, 0);
  CHECK(part_in_view(&d, NULL) < 0.01f); // Where somebody is, nothing moves under the hand.
  switch_to(&d, LOOK_BENCH);
  check_in_view(&d, 0.95f, "in the Workbench");
  switch_to(&d, LOOK_PAGES);
  check_in_view(&d, 0.95f, "in Pages");
  switch_to(&d, LOOK_CANVAS); // Going back changes nothing.
  CHECK(part_in_view(&d, NULL) < 0.01f);
  desk_close(&d);
}

TEST(what_somebody_left_behind_stays_there) {
  desk d;
  if (!open_with(&d, "behind", false, "Fox")) return;
  put(&d, 1, 0);
  put_at_the_right(&d, -900);
  float middle = middle_of(&d);
  switch_to(&d, LOOK_BENCH);
  CHECK_NEAR(middle_of(&d), middle, 0.01f);
  switch_to(&d, LOOK_PAGES);
  CHECK_NEAR(middle_of(&d), middle, 0.01f);
  desk_close(&d);
}

TEST(the_card_is_clear_of_what_was_moved_in_another_arrangement) {
  const float up[] = {4, 7.3f};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "clear", false, "Fox")) return;
    desk_frames(&d, 40);
    switch_to(&d, LOOK_PAGES);
    put(&d, -1, up[i]);
    switch_to(&d, LOOK_CANVAS);
    check_in_view(&d, 0.95f, "in Canvas");
    CHECK(!touches_it(&d));
    desk_close(&d);
  }
}

TEST(what_a_kept_value_moved_during_a_game_is_in_view_in_both) {
  desk d;
  if (!open_with(&d, "kept", false, "High coin")) return;
  desk_play(&d);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 10);
  put(&d, 0, 3.9f);
  press(&d, LOOK_DO_KEEP_ALL);
  desk_stop(&d);
  desk_frames(&d, 40);
  check_in_view(&d, 0.5f, "in Pages");
  switch_to(&d, LOOK_CANVAS);
  check_in_view(&d, 0.95f, "in Canvas");
  desk_close(&d);
}

TEST(only_what_f_was_pressed_for_is_brought_close) {
  desk d;
  if (!open_with(&d, "pair", false, "Well")) return;
  ses_select_item(d.ses, desk_item(&d, "Fox"), SES_SELECT_ADD);
  desk_frames(&d, 4);
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 40);
  float wide = d.look->scene.w / ses_view_zoom(d.ses);
  desk_select(&d, "Signpost");
  ses_select_item(d.ses, desk_item(&d, "Fox"), SES_SELECT_ADD);
  desk_frames(&d, 4);
  switch_to(&d, LOOK_BENCH);
  CHECK_NEAR(d.look->scene.w / ses_view_zoom(d.ses), wide, wide * 5e-3f);
  desk_close(&d);
}

// The bar of what was tried stands there only once something else is chosen.
TEST(what_is_chosen_in_a_list_is_clear_of_the_bar_that_comes_with_it) {
  desk d;
  if (!open_with(&d, "bar", false, "Signpost")) return;
  desk_select(&d, "Fox");
  try_jump(&d, 4);
  desk_frames(&d, 40);
  desk_select(&d, "Signpost");
  spfx_rect r = {0};
  CHECK(whole_rect(&d, &r));
  ses_pose pose = ses_view_pose(d.ses);
  pose.center.y += (d.look->scene.h - 20 - r.y - r.h) * d.look->scene.w / 1440 / 90; // To the lower edge.
  ses_view_set_pose(d.ses, pose);
  for (int i = 0; i < 20 && whole_rect(&d, &r) && fabsf(r.y + r.h - 879) > 2; i++) {
    pose.center.y += (r.y + r.h < 879 ? 1 : -1) * 0.02f * fminf(fabsf(r.y + r.h - 879) / 2, 40);
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 1);
  }
  desk_select(&d, "Fox");
  desk_frames(&d, 20);
  choose_in_list(&d, "Signpost");
  spfx_rect bar;
  CHECK(desk_find(&d, "changes", &bar));
  CHECK(whole_rect(&d, &r));
  CHECK(r.y + r.h <= bar.y);
  desk_close(&d);
}

TEST(the_screen_is_built_once_a_frame_while_a_panel_goes) {
  desk d;
  if (!open_with(&d, "builds", false, "Fox")) return;
  press(&d, LOOK_DO_PIN_OUTLINE);
  look_ask(d.look, LOOK_DO_PIN_OUTLINE, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 2);
  size_t before = d.look->builds;
  desk_frames(&d, 8);
  CHECK(d.look->sides.sliding);
  CHECK(d.look->builds - before <= 2 * 8);
  desk_close(&d);
}

// The edge of a panel may be let go between two points. The slide has an end all the same, and what is asked
// for next isn't stopped after its first step.
TEST(a_panel_of_half_a_point_does_not_keep_the_view_from_moving) {
  static const float scales[] = {1.25f, 2};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!desk_open_scaled(&d, "half", LOOK_CANVAS, 1440, 900, scales[i / 2])) return;
    desk_select(&d, "Fox");
    press(&d, i % 2 ? LOOK_DO_PIN_CARD : LOOK_DO_PIN_OUTLINE);
    d.look->side[LOOK_CANVAS][i % 2] = 339.5f; // As a hand leaves it there.
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 40);
    CHECK(!d.look->slide.on && !d.look->sides.sliding);
    const ses_pose close =
        ses_view_framed(d.ses, NULL, ses_view_pose(d.ses), look_close_pixels(d.look), true);
    press(&d, LOOK_DO_FRAME);
    CHECK_NEAR(ses_view_zoom(d.ses), close.zoom, close.zoom * 1e-3f);
    desk_close(&d);
  }
}

TEST(a_step_closer_right_after_f_goes_on_from_where_f_leads) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!open_with(&d, "after-f", deep, "Well")) return;
    look_ask(d.look, LOOK_DO_FRAME, 0);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 3);
    CHECK(ses_busy(d.ses)); // It is still on its way.
    const ses_pose to = ses_view_pose(d.ses);
    press(&d, LOOK_DO_FURTHER);
    const ses_pose is = ses_view_pose(d.ses);
    CHECK(deep ? is.distance > to.distance : is.zoom < to.zoom);
    CHECK_NEAR(deep ? is.focus.x : is.center.x, deep ? to.focus.x : to.center.x, 0.01f);
    check_in_view(&d, 0.99f, "further away than F");
    desk_close(&d);
  }
}

TEST(what_is_chosen_in_a_list_while_a_panel_slides_stays_in_view_with_depth) {
  for (int wait = 1; wait < 8; wait++) {
    desk d;
    if (!open_with(&d, "list-slide", false, "Fox")) return;
    look_ask(d.look, LOOK_DO_PIN_CARD, 0);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 3);
    CHECK(d.look->slide.on);
    d.look->wanted = desk_item(&d, "Gate");
    look_ask(d.look, LOOK_DO_CHOOSE, 0);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, wait);
    press(&d, LOOK_DO_MODE);
    desk_frames(&d, 30);
    CHECK_STR(desk_chosen(&d), "Gate");
    check_in_view(&d, 0.5f, "chosen while a panel came, then D");
    desk_close(&d);
  }
}

// As the system reports it while a hand drags the corner: a new size in every frame.
static void drag_window(desk *d, int from, int to, int step) {
  for (int w = from; step > 0 ? w <= to : w >= to; w += step) {
    spfx_window_info *info = &d->app->window.info;
    info->width = info->pixel_width = d->width = w;
    app_ui_resize(d->app);
    d->app->stale = true;
    desk_frames(d, 1);
  }
  desk_frames(d, 40);
}

TEST(a_window_dragged_narrow_and_wide_again_shows_the_same_stretch) {
  static const int steps[] = {20, 85, 680};
  for (int i = 0; i < 12; i++) {
    desk d;
    if (!open_with(&d, "narrow-wide", false, i & 1 ? "Well" : "Fox")) return;
    press(&d, i & 2 ? LOOK_DO_PIN_OUTLINE : LOOK_DO_PIN_CARD);
    desk_frames(&d, 40);
    const float across = d.look->scene.w / ses_view_zoom(d.ses);
    for (int round = 0; round < 3; round++) {
      drag_window(&d, 1440, 760, -steps[i / 4]);
      drag_window(&d, 760, 1440, steps[i / 4]);
      CHECK_NEAR(d.look->scene.w / ses_view_zoom(d.ses), across, across * 1e-3f);
    }
    desk_close(&d);
  }
}

// The second panel is asked for while the first is still on its way, or the first is let go again.
TEST(panels_that_come_and_go_at_once_leave_the_same_stretch) {
  for (int i = 0; i < 12; i++) {
    desk d;
    if (!open_with(&d, "both-panels", false, "Fox")) return;
    desk_frames(&d, 40);
    const float across = d.look->scene.w / ses_view_zoom(d.ses);
    look_ask(d.look, LOOK_DO_PIN_CARD, 0);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 1 + i / 2);
    press(&d, i & 1 ? LOOK_DO_PIN_CARD : LOOK_DO_PIN_OUTLINE);
    desk_frames(&d, 40);
    CHECK_NEAR(d.look->scene.w / ses_view_zoom(d.ses), across, across * 1e-3f);
    desk_close(&d);
  }
}
