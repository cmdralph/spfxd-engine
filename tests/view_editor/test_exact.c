// What nobody has moved is exactly what it was after a panel, a change between 2D and 3D, another size of the
// window or another screen.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <math.h>

// The card goes back to where it stood, but not in the same moment.
static void check_view(desk *d, const seen *before, const char *what) {
  seen was = *before;
  was.card = seen_now(d).card;
  check_same_view(d, &was, what);
}

TEST(beside_a_pinned_card_the_outline_comes_and_goes_without_a_trace) {
  for (int deep = 0; deep < 2; deep++)
    for (int chosen = 0; chosen < 2; chosen++) {
      desk d;
      if (!open_with(&d, "traceless", deep, "Fox")) return;
      if (!chosen) desk_do(&d, LOOK_DO_NOTHING);
      seen first = seen_now(&d);
      press(&d, LOOK_DO_PIN_CARD);
      seen before = seen_now(&d);
      press(&d, LOOK_DO_PIN_OUTLINE);
      press(&d, LOOK_DO_PIN_OUTLINE);
      check_view(&d, &before, deep ? "with depth" : "flat");
      press(&d, LOOK_DO_PIN_CARD);
      check_view(&d, &first, "without any panel");
      desk_close(&d);
    }
}

TEST(a_panel_that_got_another_width_goes_without_a_trace) {
  desk d;
  if (!open_with(&d, "wider", false, "Fox")) return;
  seen before = seen_now(&d);
  press(&d, LOOK_DO_PIN_CARD);
  float edge = 1440 - d.look->sides.right;
  desk_drag(&d, edge, 450, edge - 100, 450);
  desk_frames(&d, 20);
  CHECK_NEAR(d.look->sides.right, 1440 - edge + 100, 6);
  press(&d, LOOK_DO_PIN_CARD);
  check_view(&d, &before, "flat");
  desk_close(&d);
}

TEST(a_panel_goes_without_a_trace_in_a_window_that_was_lower_for_a_while) {
  desk d;
  if (!open_with(&d, "lower", true, "High coin")) return;
  put_at_the_right(&d, 40);
  seen before = seen_now(&d);
  press(&d, LOOK_DO_PIN_CARD);
  desk_resize(&d, 1440, 860);
  desk_resize(&d, 1440, 900);
  desk_frames(&d, 20);
  press(&d, LOOK_DO_PIN_CARD);
  check_view(&d, &before, "with depth");
  desk_close(&d);
}

TEST(depth_and_back_is_exact_beside_an_open_outline_and_with_something_cut_off) {
  desk d;
  if (!open_with(&d, "exactly", false, "Fox")) return;
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 40);
  seen before = seen_now(&d);
  press(&d, LOOK_DO_MODE);
  press(&d, LOOK_DO_MODE);
  check_view(&d, &before, "beside the outline");
  desk_close(&d);
  const char *const names[] = {"Old tree", "Well", "High coin"};
  for (int i = 0; i < 3; i++) {
    if (!open_with(&d, "exactly", false, names[i])) return;
    spfx_rect r = {0};
    put_at_the_right(&d, 0);
    CHECK(whole_rect(&d, &r));
    put_at_the_right(&d, -0.4f * r.w);
    before = seen_now(&d);
    press(&d, LOOK_DO_MODE);
    press(&d, LOOK_DO_MODE);
    check_view(&d, &before, names[i]);
    desk_close(&d);
  }
}

static float across(desk *d) { // How many points of the pictures lie side by side in the view.
  return d->look->scene.w / ses_view_zoom(d->ses);
}

TEST(depth_and_back_in_another_arrangement_shows_the_same_stretch) {
  for (int to = LOOK_BENCH; to < LOOK_WAYS; to++) {
    desk d;
    if (!open_with(&d, "stretch", false, "Fox")) return;
    float before = across(&d);
    for (int round = 0; round < 2; round++) {
      press(&d, LOOK_DO_MODE);
      switch_to(&d, (look_way)to);
      press(&d, LOOK_DO_MODE);
      CHECK_NEAR(across(&d), before, before * 0.01f);
      check_in_view(&d, 0.99f, desk_way_names[to]);
      switch_to(&d, LOOK_CANVAS);
      CHECK_NEAR(across(&d), before, before * 0.01f);
    }
    desk_close(&d);
  }
}

TEST(depth_and_back_beside_a_panel_that_came_shows_the_same_stretch) {
  desk d;
  if (!open_with(&d, "beside", false, "Fox")) return;
  float before = across(&d);
  press(&d, LOOK_DO_MODE);
  press(&d, LOOK_DO_PIN_CARD);
  press(&d, LOOK_DO_MODE);
  CHECK_NEAR(across(&d), before, before * 0.01f);
  press(&d, LOOK_DO_PIN_CARD);
  CHECK_NEAR(across(&d), before, before * 0.01f);
  desk_close(&d);
}

// Pictures and models lie at other places beside each other with depth, so the Well comes into view.
TEST(what_was_chosen_with_depth_stays_in_view_on_the_way_back) {
  desk d;
  if (!open_with(&d, "since", false, "Fox")) return;
  choose_in_list(&d, "Low ledge");
  press(&d, LOOK_DO_FRAME);
  for (int i = 0; i < 3; i++) press(&d, LOOK_DO_FURTHER);
  CHECK(share_of(&d, "Well") < 0.1f);
  press(&d, LOOK_DO_MODE);
  CHECK(share_of(&d, "Well") > 0.5f);
  desk_select(&d, "Well");
  desk_frames(&d, 5);
  press(&d, LOOK_DO_MODE);
  check_in_view(&d, 0.5f, "without depth");
  desk_close(&d);
}

TEST(another_arrangement_before_all_pictures_are_there_shows_the_first_view) {
  for (int from = 0; from < LOOK_WAYS; from++) {
    desk d;
    if (!desk_open_early(&d, "early", (look_way)from)) return;
    // In the first frame that shows the scene its pictures have only just been asked for, on any computer.
    for (int i = 0; i < 10 && !d.ses->view.looked; i++) desk_frames(&d, 1);
    CHECK(d.ses->view.looked && !d.ses->view.shown); // Else this test shows nothing.
    look_ask(d.look, LOOK_DO_WAY, (size_t)((from + 1) % LOOK_WAYS));
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_settle(&d);
    CHECK_INT(d.look->way, (from + 1) % LOOK_WAYS);
    CHECK_NEAR(across(&d), 2048, 20);
    switch_to(&d, (look_way)from);
    CHECK_NEAR(across(&d), 2048, 20);
    desk_close(&d);
  }
}

TEST(a_screen_with_another_scale_moves_no_view) {
  desk d;
  if (!open_with(&d, "screen", false, "Fox")) return;
  desk_drag(&d, 1250, 30, 450, 30);
  desk_drag(&d, 1250, 30, 450, 30);
  desk_frames(&d, 30);
  CHECK(share_of(&d, "Fox") <= 0);
  float middle = middle_of(&d);
  spfx_window_info *info = &d.app->window.info;
  info->scale = 2;
  info->pixel_width = 2880;
  info->pixel_height = 1800;
  app_ui_resize(d.app);
  d.app->stale = true;
  desk_frames(&d, 30);
  CHECK_NEAR(middle_of(&d), middle, 0.01f);
  switch_to(&d, LOOK_BENCH);
  CHECK_NEAR(middle_of(&d), middle, 0.01f);
  switch_to(&d, LOOK_CANVAS);
  CHECK_NEAR(middle_of(&d), middle, 0.01f);
  desk_close(&d);
}

// The narrow Workbench can't show as much as was in view, so it shows as much as it can. The next one shows
// as much as somebody chose to see.
TEST(as_far_away_as_it_goes_a_narrow_arrangement_changes_nothing_for_the_next) {
  desk d;
  if (!desk_open_sized(&d, "furthest", LOOK_PAGES, 800, 700)) return;
  ses_pose pose = ses_view_pose(d.ses);
  pose.zoom = ses_view_feel(d.ses)->zoom_min * 1.25f;
  pose.center = (spfx_vec2){-54, -192};
  ses_view_set_pose(d.ses, pose);
  desk_frames(&d, 4);
  const float from = stretch(&d);
  choose_both(&d, (const char *const[]){"Fox", "Well"}, 2); // Out of view, so the Workbench moves to them.
  CHECK(!see(&d, NULL).inside);
  switch_to(&d, LOOK_BENCH);
  CHECK(see(&d, NULL).inside > 0);
  CHECK(stretch(&d) < from * 0.9f);
  switch_to(&d, LOOK_CANVAS);
  CHECK(see(&d, NULL).inside > 0);
  CHECK_NEAR(stretch(&d), from, from * 0.01f);
  desk_close(&d);
}
