// What was in view when somebody left an arrangement is in view on arrival in another, whatever was going on
// meanwhile: a game, a movement, a panel on its way, or the thing itself has moved.
#include "view_editor/switch.h"

#include <math.h>

static void check_in_view(desk *d, float least, const char *when) {
  float part = part_in_view(d, NULL);
  if (part < least)
    test_fail(__FILE__, __LINE__, "%s: %.0f %% of %s is in view", when, (double)(100 * part), desk_chosen(d));
}

// Puts the right edge of what is chosen this far from the right edge of the scene.
static void put_at_the_right(desk *d, float points) {
  spfx_rect r = {0}, s = d->look->scene;
  CHECK(whole_rect(d, &r));
  float k = look_pixels_per_point(d->look), by = (s.x + s.w - points - r.x - r.w) * k;
  ses_box box = {0};
  ses_lens lens = ses_lens_edit(d->ses);
  ses_bounds(d->ses, desk_item(d, desk_chosen(d)).entity, &lens, &box);
  if (box.layers) lens = ses_lens_of_layers(&lens);
  float metres = by / ses_lens_scale(&lens, spfx_vec3_lerp(box.min, box.max, 0.5f));
  ses_pose pose = ses_view_pose(d->ses);
  pose.center.x -= metres;
  pose.focus = spfx_vec3_sub(pose.focus, spfx_vec3_scale(lens.right, metres));
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 2);
}

static bool open_with(desk *d, const char *name, bool deep, const char *thing) {
  if (!desk_open_sized(d, name, LOOK_CANVAS, 1440, 900)) return false;
  if (deep) desk_do(d, LOOK_DO_MODE);
  desk_select(d, thing);
  desk_frames(d, 4);
  return true;
}

static void look_straight(desk *d) {
  ses_pose pose = ses_view_pose(d->ses);
  pose.yaw = 0;
  pose.pitch = -5;
  ses_view_set_pose(d->ses, pose);
}

TEST(a_model_at_the_side_comes_along_whole) {
  desk d;
  if (!open_with(&d, "side", true, "Well")) return;
  look_straight(&d);
  put_at_the_right(&d, 40);
  check_in_view(&d, 0.95f, "before");
  switch_to(&d, LOOK_BENCH);
  check_in_view(&d, 0.95f, "in the Workbench");
  desk_close(&d);
}

// An outline ends at the edge of the view, so all of the outline is in view, however little that is of a
// model.
TEST(a_model_of_which_little_is_in_view_comes_into_view_when_it_is_chosen) {
  desk d;
  if (!open_with(&d, "little", true, "Well")) return;
  look_straight(&d);
  spfx_rect r = {0};
  CHECK(whole_rect(&d, &r));
  put_at_the_right(&d, -0.75f * r.w);
  CHECK(part_in_view(&d, NULL) > 0.1f && part_in_view(&d, NULL) < 0.4f);
  d.look->wanted = desk_item(&d, "Well");
  look_ask(d.look, LOOK_DO_CHOOSE, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 40);
  check_in_view(&d, 0.99f, "chosen");
  desk_close(&d);
}

// The game has a camera of its own. What it showed says nothing about the editor's view.
static void through_a_game(bool in_view) {
  desk d;
  if (!open_with(&d, "game", false, "Fox")) return;
  if (in_view)
    put_at_the_right(&d, 40);
  else
    for (int i = 0; i < 2; i++) desk_right_drag(&d, 1300, 200, 300, 200);
  desk_frames(&d, 30);
  ses_pose before = ses_view_pose(d.ses);
  CHECK((part_in_view(&d, NULL) > 0.9f) == in_view);
  desk_play(&d);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 10);
  desk_stop(&d);
  desk_frames(&d, 40);
  if (in_view)
    check_in_view(&d, 0.99f, "after the game");
  else
    CHECK_NEAR(ses_view_pose(d.ses).center.x, before.center.x, 1e-3);
  desk_close(&d);
}

TEST(a_game_in_between_brings_nothing_into_view) {
  through_a_game(false);
}

TEST(a_game_in_between_loses_nothing_from_view) {
  through_a_game(true);
}

TEST(what_was_on_its_way_into_view_arrives_in_the_other_arrangement) {
  desk d;
  if (!open_with(&d, "way", true, "Fox")) return;
  ses_pose far = ses_view_pose(d.ses);
  far.focus.x -= 14;
  for (int frames = 2; frames <= 6; frames += 2) {
    switch_to(&d, LOOK_CANVAS);
    desk_select(&d, "Fox");
    ses_view_set_pose(d.ses, far);
    desk_frames(&d, 4);
    d.look->wanted = desk_item(&d, "High coin");
    look_ask(d.look, LOOK_DO_CHOOSE, 0);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, frames);
    CHECK_STR(desk_chosen(&d), "High coin");
    switch_to(&d, LOOK_BENCH);
    check_in_view(&d, 0.99f, "chosen a moment before");
  }
  desk_close(&d);
}

static void with_a_panel(look_do panel, bool deep, bool leave) {
  desk d;
  if (!open_with(&d, "panel", deep, "High coin")) return;
  put_at_the_right(&d, 60);
  check_in_view(&d, 0.99f, "before");
  look_ask(d.look, panel, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 3);
  if (leave) switch_to(&d, LOOK_BENCH);
  desk_frames(&d, 40);
  check_in_view(&d, 0.99f, leave ? "left while the panel was on its way" : "beside the panel");
  desk_close(&d);
}

TEST(what_is_in_view_stays_there_while_a_panel_comes_and_somebody_leaves) {
  with_a_panel(LOOK_DO_PIN_OUTLINE, true, true);
}

TEST(what_is_in_view_stays_there_beside_a_new_panel) {
  with_a_panel(LOOK_DO_PIN_OUTLINE, false, false);
  with_a_panel(LOOK_DO_PIN_CARD, false, false);
}

TEST(what_is_in_view_stays_there_beside_a_new_panel_with_depth) {
  with_a_panel(LOOK_DO_PIN_OUTLINE, true, false);
  with_a_panel(LOOK_DO_PIN_CARD, true, false);
}

static void press(desk *d, look_do what) {
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 40);
}

static float across(const desk *d) {
  return d->look->scene.w / ses_view_zoom(d->ses);
}

TEST(a_panel_leaves_the_stretch_that_f_showed_in_a_window_of_another_height) {
  desk d;
  if (!open_with(&d, "height", false, "Fox")) return;
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 30);
  switch_to(&d, LOOK_PAGES);
  desk_resize(&d, 1440, 600);
  desk_frames(&d, 30);
  switch_to(&d, LOOK_CANVAS);
  seen before = seen_now(&d);
  float wide = across(&d);
  press(&d, LOOK_DO_PIN_OUTLINE);
  CHECK_NEAR(across(&d), wide, wide * 5e-3f);
  press(&d, LOOK_DO_PIN_OUTLINE);
  before.card = seen_now(&d).card;
  check_same_view(&d, &before, "the panel came and went");
  desk_select(&d, "Lantern");
  switch_to(&d, LOOK_BENCH);
  CHECK_NEAR(across(&d), wide, wide * 5e-3f);
  desk_close(&d);
}

TEST(what_was_moved_in_one_arrangement_is_in_view_in_the_other) {
  desk d;
  if (!open_with(&d, "moved", false, "High coin")) return;
  switch_to(&d, LOOK_PAGES);
  for (int i = 0; i < 80; i++) {
    desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_UP);
    if (whole_rect(&d, &(spfx_rect){0}) && part_in_view(&d, NULL) < 0.99f) {
      desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_DOWN);
      break;
    }
  }
  check_in_view(&d, 0.99f, "in Pages");
  switch_to(&d, LOOK_CANVAS);
  check_in_view(&d, 0.5f, "in Canvas");
  desk_close(&d);
}

TEST(both_panels_come_and_go_and_the_view_is_what_it_was_in_a_small_window) {
  desk d;
  if (!desk_open_sized(&d, "both", LOOK_CANVAS, 1000, 700)) return;
  desk_do(&d, LOOK_DO_CLOSER);
  desk_frames(&d, 60);
  desk_select(&d, "Fox");
  desk_frames(&d, 30);
  seen before = seen_now(&d);
  press(&d, LOOK_DO_PIN_OUTLINE);
  press(&d, LOOK_DO_PIN_CARD);
  press(&d, LOOK_DO_PIN_CARD);
  press(&d, LOOK_DO_PIN_OUTLINE);
  before.card = seen_now(&d).card;
  check_same_view(&d, &before, "both came and went");
  desk_close(&d);
}

// Whoever is quick is in time for the panel, but what they ask for still happens.
static void while_a_panel_comes(bool deep, bool frame) {
  desk d;
  if (!open_with(&d, "quick", deep, "High coin")) return;
  put_at_the_right(&d, frame ? 500 : -600);
  look_ask(d.look, LOOK_DO_PIN_OUTLINE, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 3);
  if (frame) {
    desk_do(&d, LOOK_DO_FRAME);
  } else {
    d.look->wanted = desk_item(&d, "High coin");
    look_ask(d.look, LOOK_DO_CHOOSE, 0);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
  }
  desk_frames(&d, 60);
  check_in_view(&d, 0.99f, "asked for while the panel was on its way");
  spfx_rect is = {0}, would = {0};
  CHECK(whole_rect(&d, &is));
  if (frame) desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 60);
  CHECK(whole_rect(&d, &would));
  CHECK_NEAR(is.h, would.h, would.h * 0.25f); // The scene was wider then.
  desk_close(&d);
}

TEST(what_is_chosen_while_a_panel_comes_is_shown) {
  while_a_panel_comes(false, false);
  while_a_panel_comes(true, false);
}

TEST(f_works_while_a_panel_comes) {
  while_a_panel_comes(false, true);
  while_a_panel_comes(true, true);
}

// During the game there is no sheet, so its height is only known some builds after the end.
TEST(what_f_brought_close_is_clear_of_the_sheet_after_a_game) {
  desk d;
  if (!desk_open_sized(&d, "after", LOOK_BENCH, 800, 700)) return;
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 40);
  desk_play(&d);
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 10);
  desk_stop(&d);
  desk_frames(&d, 40);
  spfx_rect is = {0}, would = {0};
  CHECK(d.look->sides.sheet && whole_rect(&d, &is));
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 40);
  CHECK(whole_rect(&d, &would));
  CHECK_NEAR(is.h, would.h, 1);
  CHECK_NEAR(is.y, would.y, 1);
  desk_close(&d);
}
