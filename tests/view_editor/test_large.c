// What is chosen may be larger than the view, like the ground, or lie at both ends of it. Then the work is
// about the one who is played, or about whatever is in the middle.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <math.h>

TEST(with_the_ground_chosen_the_player_stays_in_view_in_every_arrangement) {
  const char *const large[] = {"Ground", "Coins", "Sky", "Level"};
  for (int i = 0; i < 4; i++)
    for (int from = 0; from < LOOK_WAYS; from++) {
      desk d;
      if (!desk_open_sized(&d, "ground", (look_way)from, 1440, 900)) return;
      choose_in_list(&d, large[i]);
      if (share_of(&d, "Fox") > 0.99f) // Choosing the coins may have brought them into view, without the Fox.
        for (int k = 1; k < 2 * LOOK_WAYS; k++) {
          switch_to(&d, (look_way)((from + k) % LOOK_WAYS));
          if (share_of(&d, "Fox") > 0.99f) continue;
          test_fail(__FILE__, __LINE__, "with %s chosen, from %s to %s: %.0f %% of the Fox is in view",
                    large[i], desk_way_names[from], desk_way_names[d.look->way],
                    (double)(100 * share_of(&d, "Fox")));
        }
      desk_close(&d);
    }
}

static spfx_vec2 middle_of_the_fox(desk *d) {
  spfx_rect r = {0};
  desk_select(d, "Fox");
  CHECK(whole_rect(d, &r));
  return (spfx_vec2){r.x + r.w / 2, r.y + r.h / 2};
}

TEST(with_the_ground_chosen_the_player_stays_in_place_when_the_view_gets_depth) {
  const char *const large[] = {"Ground", "Sky", "Hills", "Level", "Camera"};
  for (int i = 0; i < 5; i++)
    for (int near = 0; near < 2; near++) {
      desk d;
      if (!open_with(&d, "deep-ground", false, "Fox")) return;
      if (near) press(&d, LOOK_DO_FRAME);
      put_at_the_right(&d, near ? 500 : 100);
      const spfx_vec2 before = middle_of_the_fox(&d);
      desk_select(&d, large[i]);
      desk_frames(&d, 2);
      press(&d, LOOK_DO_MODE);
      const float part = share_of(&d, "Fox");
      const spfx_vec2 now = middle_of_the_fox(&d);
      if (part < 0.9f || fabsf(now.x - before.x) > 2 || fabsf(now.y - before.y) > 2)
        test_fail(__FILE__, __LINE__, "with %s chosen, %s: the Fox went by %.0f and %.0f, %.0f %% in view",
                  large[i], near ? "close to the Fox" : "from the first view", (double)(now.x - before.x),
                  (double)(now.y - before.y), (double)(100 * part));
      desk_close(&d);
    }
}

TEST(with_nothing_chosen_any_more_the_player_stays_in_view_in_a_narrow_scene) {
  desk d;
  if (!desk_open_sized(&d, "narrow", LOOK_CANVAS, 800, 700)) return;
  desk_do(&d, LOOK_DO_MODE);
  choose_in_list(&d, "Ledge coin"); // Chosen since the view was, and then no longer.
  desk_select(&d, "Fox");
  desk_frames(&d, 5);
  put_at_the_right(&d, 700);
  desk_select(&d, "Ledge coin");
  desk_frames(&d, 5);
  desk_resize(&d, 800, 690);
  desk_do(&d, LOOK_DO_NOTHING);
  CHECK(share_of(&d, "Fox") > 0.99f);
  switch_to(&d, LOOK_BENCH);
  CHECK(share_of(&d, "Fox") > 0.99f);
  desk_close(&d);
}

TEST(of_a_group_whose_parts_lie_apart_all_come_into_view) {
  static const char *const coins[] = {"Path coin", "Ledge coin", "High coin", "Far coin"};
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!open_with(&d, "apart", deep, "Fox")) return;
    press(&d, LOOK_DO_FRAME);
    choose_in_list(&d, "Coins"); // Halfway between them there is nothing to see.
    for (int i = 0; i < 4; i++) CHECK(share_of(&d, coins[i]) > 0.99f);
    desk_close(&d);
  }
}

TEST(with_depth_a_group_of_pictures_and_models_is_brought_close_as_a_whole) {
  static const char *const parts[] = {"Well", "Arch", "Gate", "Low ledge", "Old tree"};
  desk d;
  if (!open_with(&d, "mixed", true, "Level")) return;
  press(&d, LOOK_DO_FRAME);
  for (int i = 0; i < 5; i++) CHECK(share_of(&d, parts[i]) > 0.99f);
  const ses_pose pose = ses_view_pose(d.ses);
  press(&d, LOOK_DO_FRAME);
  const ses_pose again = ses_view_pose(d.ses);
  CHECK_NEAR(again.distance, pose.distance, 1e-3f);
  CHECK_NEAR(again.focus.x, pose.focus.x, 1e-3f);
  desk_close(&d);
}

// Moves the view closer until the chosen thing fills most of the height, and still lies in it altogether.
static void come_close(desk *d) {
  spfx_rect r = {0};
  const spfx_rect s = d->look->scene;
  press(d, LOOK_DO_FRAME);
  CHECK(whole_rect(d, &r));
  ses_pose pose = ses_view_pose(d->ses);
  pose.zoom *= (s.h - 70) / r.h;
  ses_view_set_pose(d->ses, pose);
  CHECK(whole_rect(d, &r));
  const float k = look_pixels_per_point(d->look);
  const spfx_vec2 by = {(s.x + s.w / 2 - r.x - r.w / 2) * k, (s.y + s.h / 2 - r.y - r.h / 2) * k};
  ses_view_set_pose(d->ses, ses_view_shifted(d->ses, NULL, pose, by));
  desk_frames(d, 5);
  check_in_view(d, 0.99f, "close");
}

TEST(what_fills_the_height_gets_smaller_where_there_is_less_of_it) {
  static const char *const names[] = {"High coin", "Far coin", "Gate", "Fox"};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!desk_open_sized(&d, "fills", LOOK_BENCH, 1440, 900)) return;
    choose_in_list(&d, names[i]);
    come_close(&d);
    seen before = seen_now(&d);
    for (int k = 1; k < LOOK_WAYS; k++) {
      switch_to(&d, (look_way)((LOOK_BENCH + k) % LOOK_WAYS));
      check_in_view(&d, 0.99f, desk_way_names[d.look->way]);
    }
    switch_to(&d, LOOK_BENCH);
    check_same_view(&d, &before, "back in the Workbench");
    desk_close(&d);
  }
}

TEST(what_gets_smaller_keeps_its_middle) {
  desk d;
  if (!desk_open_sized(&d, "keeps-middle", LOOK_BENCH, 1440, 900)) return;
  choose_in_list(&d, "High coin");
  come_close(&d);
  spfx_rect r = {0}, s = d.look->scene;
  CHECK(whole_rect(&d, &r));
  const spfx_vec2 by = {(s.x + 10 - r.x) * look_pixels_per_point(d.look), 0}; // To the left side.
  ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
  CHECK(whole_rect(&d, &r));
  const float was = (r.x + r.w / 2 - s.x) / s.w;
  desk_frames(&d, 2);
  switch_to(&d, LOOK_CANVAS);
  s = d.look->scene;
  CHECK(whole_rect(&d, &r));
  CHECK_NEAR((r.x + r.w / 2 - s.x) / s.w, was, 2e-3f);
  desk_close(&d);
}

// Turned to the side, a picture needs more room than F has left for it. It gets that, and stays where it is.
TEST(depth_leaves_what_f_brought_close_at_its_place) {
  static const int heights[] = {600, 640, 700, 760};
  for (int i = 0; i < 12; i++) {
    desk d;
    if (!desk_open_sized(&d, "close-turned", LOOK_CANVAS, 1200, heights[i / 3])) return;
    press(&d, LOOK_DO_MODE);
    ses_pose pose = ses_view_pose(d.ses);
    pose.yaw = 25 + 15 * (float)(i % 3);
    pose.pitch = -55;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    press(&d, LOOK_DO_MODE);
    desk_select(&d, "Signpost");
    press(&d, LOOK_DO_FRAME);
    spfx_rect flat = {0}, deep = {0};
    CHECK(whole_rect(&d, &flat));
    press(&d, LOOK_DO_MODE);
    CHECK(whole_rect(&d, &deep));
    CHECK_NEAR(deep.x + deep.w / 2, flat.x + flat.w / 2, 3);
    CHECK_NEAR(deep.y + deep.h / 2, flat.y + flat.h / 2, 25); // Or it would be cut off below.
    check_in_view(&d, 0.98f, "D after F");
    desk_close(&d);
  }
}

TEST(what_fills_the_height_gets_smaller_when_a_pinned_card_goes) {
  desk d;
  if (!open_with(&d, "card-goes", false, "High coin")) return;
  press(&d, LOOK_DO_PIN_CARD);
  come_close(&d);
  press(&d, LOOK_DO_PIN_CARD);
  check_in_view(&d, 0.99f, "without the card");
  desk_close(&d);
}

TEST(what_is_brought_into_view_stands_on_something) {
  desk d;
  if (!open_with(&d, "room", true, "Fox")) return;
  put_at_the_right(&d, 0);
  press(&d, LOOK_DO_PIN_CARD); // With depth the scene doesn't get smaller, so the panel would cover it.
  const spfx_rect s = d.look->scene;
  spfx_rect r = {0};
  CHECK(whole_rect(&d, &r));
  CHECK_NEAR(s.x + s.w - r.x - r.w, 48, 1);
  desk_close(&d);
}

TEST(a_player_who_was_cut_off_is_not_fetched_in_a_narrow_window) {
  for (int most = 0; most < 2; most++) { // Of the Fox is in view, or a sliver.
    desk d;
    if (!desk_open_sized(&d, "sliver", LOOK_BENCH, 800, 700)) return;
    desk_select(&d, "Fox");
    spfx_rect r = {0};
    put_at_the_right(&d, 0);
    CHECK(whole_rect(&d, &r));
    put_at_the_right(&d, most ? -0.3f * r.w : -0.85f * r.w);
    desk_do(&d, LOOK_DO_NOTHING);
    float middle = middle_of(&d);
    switch_to(&d, LOOK_PAGES);
    CHECK_NEAR(middle_of(&d), middle, 0.01f);
    switch_to(&d, LOOK_CANVAS);
    CHECK_NEAR(middle_of(&d), middle, 0.01f);
    desk_close(&d);
  }
}

// With nothing to go by, what is in the middle of the view stays there. Somebody who has chosen the ground
// looks at a part of it.
TEST(where_nobody_is_the_middle_stays_in_the_middle_when_the_view_gets_depth) {
  for (int ground = 0; ground < 2; ground++) {
    desk d;
    if (!open_with(&d, "nobody", false, "Fox")) return;
    desk_do(&d, LOOK_DO_NOTHING);
    desk_drag(&d, 1250, 200, 350, 200);
    desk_drag(&d, 1250, 200, 350, 200);
    if (ground) desk_select(&d, "Ground");
    desk_frames(&d, 30);
    CHECK(share_of(&d, "Fox") <= 0);
    const spfx_vec3 eye = ses_lens_edit(d.ses).position; // Flat pictures lie before the eye in both.
    press(&d, LOOK_DO_MODE);
    spfx_vec3 now = ses_lens_edit(d.ses).position;
    CHECK_NEAR(now.x, eye.x, 0.01f);
    CHECK_NEAR(now.y, eye.y, 0.01f);
    desk_right_drag(&d, 900, 300, 860, 310); // Else the way back would be the old view.
    const spfx_vec3 turned = ses_lens_edit(d.ses).position;
    press(&d, LOOK_DO_MODE);
    now = ses_lens_edit(d.ses).position;
    CHECK_NEAR(now.x, turned.x, 0.01f);
    CHECK_NEAR(now.y, turned.y, 0.01f);
    desk_close(&d);
  }
}

TEST(two_things_at_both_ends_of_the_view_stay_in_view_with_depth) {
  const char *const pairs[][2] = {
      {"Path coin", "Far coin"}, {"Ledge coin", "High coin"}, {"Ledge coin", "Path coin"}};
  for (int i = 0; i < 3; i++) {
    desk d;
    if (!open_with(&d, "pair", true, pairs[i][0])) return;
    ses_select_item(d.ses, desk_item(&d, pairs[i][1]), SES_SELECT_TOGGLE);
    desk_frames(&d, 2);
    press(&d, LOOK_DO_FRAME);
    desk_right_drag(&d, 700, 120, 716, 124); // So that F no longer counts.
    desk_frames(&d, 30);
    CHECK(share_of(&d, pairs[i][0]) + share_of(&d, pairs[i][1]) > 1.98f);
    for (int k = 1; k < 4; k++) {
      switch_to(&d, (look_way)(k % LOOK_WAYS));
      if (share_of(&d, pairs[i][0]) + share_of(&d, pairs[i][1]) < 1.98f)
        test_fail(__FILE__, __LINE__, "%s: %.0f %% of %s and %.0f %% of %s are in view",
                  desk_way_names[d.look->way], (double)(100 * share_of(&d, pairs[i][0])), pairs[i][0],
                  (double)(100 * share_of(&d, pairs[i][1])), pairs[i][1]);
    }
    press(&d, LOOK_DO_PIN_CARD);
    press(&d, LOOK_DO_PIN_OUTLINE);
    CHECK(share_of(&d, pairs[i][0]) + share_of(&d, pairs[i][1]) > 1.98f);
    desk_close(&d);
  }
}

// The Fox is somewhere else, and still nobody wants to look at nothing but earth.
TEST(only_the_upper_edge_of_the_ground_comes_up_for_a_choice_in_the_list) {
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "ground-edge", i, "Ground")) return;
    const sight s = see(&d, NULL);
    const spfx_vec2 by = {-1500, s.free.y + s.free.h - 60 - s.bounds.y}; // The Fox is at the left.
    ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
    desk_do(&d, LOOK_DO_NOTHING);
    desk_frames(&d, 4);
    CHECK(share_of(&d, "Fox") < 0.01f);
    choose_in_list(&d, "Ground");
    const sight now = see(&d, NULL);
    CHECK(measured(now) >= 1);
    if (now.inside > 0.8f * now.free.w * now.free.h)
      test_fail(__FILE__, __LINE__, "%s: the ground fills %.0f %% of the scene", i ? "3D" : "2D",
                (double)(100 * now.inside / (now.free.w * now.free.h)));
    desk_close(&d);
  }
}

static float earth_of(const sight *s) { // How much of the free part it fills.
  return s->inside / (s->free.w * s->free.h);
}

// On a slope the surface lies far below the highest point of the ground, wherever one stands.
TEST(a_slope_comes_in_with_its_surface) {
  static const struct {
    float tilt;
    spfx_vec2 center;
  } cases[] = {{30, {-20, -7.75f}}, {35, {-12, -4.75f}}, {-30, {20, 4}}, {45, {-12, -8.75f}}};
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!open_with(&d, "slope", false, "Signpost")) return;
    char turned[64];
    snprintf(turned, sizeof(turned), "[0, 0, %f]", (double)cases[i].tilt);
    CHECK(
        spfx_doc_set(d.ses->store, ses_at(d.ses, desk_item(&d, "Ground").id), "transform.rotation", turned));
    ses_pose pose = ses_view_pose(d.ses);
    pose.center = cases[i].center;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    const sight before = see_named(&d, "Ground");
    CHECK(earth_of(&before) < 0.01f);
    choose_in_list(&d, "Ground");
    const sight now = see(&d, NULL);
    if (earth_of(&now) < 0.1f || earth_of(&now) > 0.2f)
      test_fail(__FILE__, __LINE__, "%.0f degrees: the ground fills %.0f %% of the scene",
                (double)cases[i].tilt, (double)(100 * earth_of(&now)));
    desk_close(&d);
  }
}

// Deep in the earth beside its left end. That end stays in view, or there would be nothing but earth.
TEST(what_is_too_long_comes_in_from_the_side_no_further_than_it_has_to) {
  desk d;
  if (!open_with(&d, "from-the-side", false, "Signpost")) return;
  ses_pose pose = ses_view_pose(d.ses);
  pose.center = (spfx_vec2){-28.2f, -7};
  ses_view_set_pose(d.ses, pose);
  desk_frames(&d, 4);
  const sight before = see_named(&d, "Ground");
  CHECK(earth_of(&before) > 0 && earth_of(&before) < 0.125f);
  choose_in_list(&d, "Ground");
  const sight now = see(&d, NULL);
  CHECK(measured(now) >= 1);
  CHECK(earth_of(&now) < 0.7f);
  desk_close(&d);
}

// Three points of the Fox are at the edge, and it is gone either way.
TEST(a_trace_of_the_fox_keeps_nothing_else_out_of_view) {
  desk d;
  if (!open_with(&d, "trace", false, "Signpost")) return;
  ses_pose pose = ses_view_pose(d.ses);
  pose.zoom *= 2.6f;
  ses_view_set_pose(d.ses, pose);
  const ses_item player = desk_item(&d, "Fox");
  const spfx_rect fox = on_screen(&d, "Fox"), s = look_scene_pixels(d.look);
  const spfx_vec2 by = {s.x + 3 - fox.x - fox.w, s.y + s.h * 0.4f - fox.y};
  ses_view_set_pose(d.ses, ses_view_shifted(d.ses, &player, ses_view_pose(d.ses), by));
  put_thing(&d, "Old tree", 0, 0, 0);
  const spfx_rect here = on_screen(&d, "Old tree");
  put_thing(&d, "Old tree", 1, 0, 0);
  const float metre = on_screen(&d, "Old tree").x - here.x; // Now its upper left corner at the lower right:
  put_thing(&d, "Old tree", (s.x + s.w - 60 - here.x) / metre, (here.y - s.y - s.h + 60) / metre, 0);
  CHECK(share_of(&d, "Old tree") < 0.05f && share_of(&d, "Fox") < 0.1f);
  choose_in_list(&d, "Old tree");
  CHECK(share_of(&d, "Old tree") > 0.85f);
  desk_close(&d);
}

// Something that fits comes in as a whole, also if the one who is played has to leave for it.
TEST(what_fits_comes_in_as_a_whole_and_the_fox_leaves_for_it) {
  desk d;
  if (!open_with(&d, "fox-leaves", false, "Fox")) return;
  const sight fox = see(&d, NULL);
  const spfx_vec2 by = {fox.free.x + 4 - fox.bounds.x, 0};
  ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
  desk_frames(&d, 4);
  for (float x = 0; x < 40; x += 0.25f) {
    put_thing(&d, "Well", x, 0, 0);
    if (free_share(&d, "Well") < 0.4f) break;
  }
  CHECK(free_share(&d, "Fox") > 0.99f && share_of(&d, "Well") > 0.01f);
  choose_in_list(&d, "Well");
  check_whole(&d, "Well", "chosen in the list");
  desk_close(&d);
}

// Two that have no room together, however small they get. Then as much of them is shown as from any place.
TEST(where_nothing_shows_all_of_it_the_view_that_loses_least_is_taken) {
  static const char *const pair[] = {"Old tree", "Ground"};
  static const int widths[] = {800, 760, 640};
  for (int i = 0; i < 3; i++) {
    desk d;
    if (!desk_open_sized(&d, "loses-least", LOOK_CANVAS, widths[i], 700)) return;
    choose_both(&d, pair, 2);
    ses_pose pose = ses_view_pose(d.ses);
    pose.zoom = ses_view_feel(d.ses)->zoom_min;
    pose.distance = 200;
    ses_view_set_pose(d.ses, pose);
    pose = ses_view_framed(d.ses, NULL, ses_view_pose(d.ses), look_free_pixels(d.look), false);
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    CHECK(see(&d, NULL).inside > 0);
    switch_to(&d, LOOK_BENCH);
    const sight now = see(&d, NULL);
    CHECK(now.inside < 0.95f * now.area);
    const ses_pose is = ses_view_pose(d.ses);
    for (int zoom = 0; zoom < 2; zoom++) {
      const ses_pose other = ses_view_framed(d.ses, NULL, is, look_free_pixels(d.look), zoom);
      const sight there = see_at(&d, NULL, &other);
      if (now.inside / now.area < there.inside / there.area - 0.02f)
        test_fail(__FILE__, __LINE__, "%d: %.2f of it is in view, and %.2f could be", widths[i],
                  (double)(now.inside / now.area), (double)(there.inside / there.area));
    }
    desk_close(&d);
  }
}
