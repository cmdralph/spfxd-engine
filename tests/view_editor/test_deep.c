// Several things that come into view with depth, where none of them was.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

typedef struct deep_case {
  look_way from, to;
  int w, h;
  float focus[3], yaw, pitch, distance;
  const char *both[2]; // In the order in which they are chosen.
} deep_case;

// The least distance, from the old one on, from which both are whole in the middle of the view, wherever the
// camera comes from. 0: none.
static float least_distance(desk *d, const ses_pose *old, float most) {
  const spfx_rect free = look_free_pixels(d->look);
  const ses_pose from[] = {*old, ses_view_framed(d->ses, NULL, *old, free, true), ses_view_pose(d->ses)};
  float least = 0;
  for (size_t i = 0; i < LOOK_COUNT(from); i++) {
    ses_pose pose = from[i];
    for (pose.distance = old->distance; pose.distance <= most; pose.distance *= 1.01f) {
      const ses_pose to = ses_view_framed(d->ses, NULL, pose, free, false);
      if (!whole(see_at(d, NULL, &to))) continue;
      if (least <= 0 || to.distance < least) least = to.distance;
      break;
    }
  }
  return least;
}

// Left with both out of view, and then in another arrangement. True if that says something.
static bool arrive_at(const deep_case *c, desk *d, ses_pose *old) {
  if (!desk_open_sized(d, "deep", c->from, c->w, c->h)) return false;
  press(d, LOOK_DO_MODE);
  *old = ses_view_pose(d->ses);
  old->focus = (spfx_vec3){c->focus[0], c->focus[1], c->focus[2]};
  old->yaw = c->yaw, old->pitch = c->pitch, old->distance = c->distance;
  ses_view_set_pose(d->ses, *old);
  desk_frames(d, 3);
  *old = ses_view_pose(d->ses);
  choose_both(d, c->both, 2);
  const bool out = !(see(d, NULL).inside > 0);
  switch_to(d, c->to);
  return out;
}

TEST(two_things_with_depth_come_from_the_least_step_back) {
  static const deep_case cases[] = {
      {LOOK_PAGES, LOOK_BENCH, 1000, 700, {-33, 19, 4}, 30, -25, 26, {"Well", "Gate"}},
      {LOOK_BENCH, LOOK_PAGES, 1440, 900, {28.76f, 5.24f, -19.63f}, -23.2f, -49.5f, 10.43f, {"Fox", "Well"}},
      {LOOK_PAGES, LOOK_CANVAS, 1440, 900, {21, -17, -9}, 30, -25, 9, {"Path coin", "Arch"}},
      {LOOK_PAGES, LOOK_BENCH, 1000, 700, {8, -12, -1}, 30, -25, 15, {"Path coin", "Arch"}},
      {LOOK_CANVAS, LOOK_BENCH, 1440, 900, {28.12f, -12.75f, -2.5f}, 56.2f, -43.7f, 37.58f, {"Fox", "Well"}},
      {LOOK_PAGES, LOOK_BENCH, 1000, 700, {-27.9f, -18.47f, -11.37f}, 42.1f, -11.5f, 17.79f, {"Well", "Fox"}},
      {LOOK_BENCH, LOOK_PAGES, 800, 700, {19.56f, -9.03f, -15.96f}, -29.5f, -46.5f, 42.84f, {"Fox", "Well"}},
      {LOOK_PAGES, LOOK_CANVAS, 1200, 640, {11.99f, 1.44f, 0.03f}, 3.3f, -48.1f, 4.891f, {"Fox", "Well"}},
      {LOOK_CANVAS, LOOK_BENCH, 1200, 900, {7.42f, -3.05f, 0}, 18.6f, -60.7f, 5.161f, {"Fox", "Well"}},
  };
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    ses_pose old;
    CHECK(arrive_at(&cases[i], &d, &old));
    // With some room around them it is a little further than the least there is.
    const float least = least_distance(&d, &old, 200), is = ses_view_pose(d.ses).distance;
    CHECK(whole(see(&d, NULL)));
    CHECK(least > 0);
    CHECK(is >= old.distance * 0.99f);
    CHECK(is <= least * 1.3f);
    desk_close(&d);
  }
}

// A part of them is in view, but in the next arrangement no view from the old distance shows as much.
TEST(two_things_partly_in_view_step_back_no_further_than_they_have_to) {
  static const deep_case cases[] = {
      {LOOK_PAGES, LOOK_CANVAS, 800, 700, {-8.8f, 3.2f, -3.7f}, -41, -47, 64.8f, {"Arch", "Path coin"}},
      {LOOK_PAGES, LOOK_CANVAS, 800, 900, {-8.8f, 3.2f, -3.7f}, -41, -47, 64.8f, {"Arch", "Path coin"}},
      {LOOK_BENCH, LOOK_PAGES, 1440, 900, {-7.38f, -1.07f, 0}, 3.3f, -41.2f, 10.723f, {"Well", "Gate"}},
      {LOOK_CANVAS, LOOK_BENCH, 800, 700, {2.81f, -2.98f, 1.19f}, 30, -25, 21.153f, {"Well", "Gate"}},
      {LOOK_BENCH, LOOK_PAGES, 1000, 700, {-8.1f, -5.5f, 6.8f}, 45, -33, 9.6f, {"Signpost", "Gate"}},
  };
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    ses_pose old;
    CHECK(!arrive_at(&cases[i], &d, &old));
    const float least = least_distance(&d, &old, 200), is = ses_view_pose(d.ses).distance;
    CHECK(measured(see(&d, NULL)) >= 1);
    for (int k = 0; k < 2; k++) CHECK(free_share(&d, cases[i].both[k]) > 0.5f);
    CHECK(is >= old.distance * 0.99f);
    CHECK(is <= least * 1.3f);
    desk_close(&d);
  }
}

// Its middle could stay where it was, but only from more than twice as far away.
TEST(what_has_no_room_steps_back_no_further_only_to_keep_its_place) {
  desk d;
  if (!desk_open_sized(&d, "its-place", LOOK_CANVAS, 1200, 900)) return;
  press(&d, LOOK_DO_MODE);
  ses_pose old = ses_view_pose(d.ses);
  old.focus = (spfx_vec3){-32.81f, -29.62f, 13.62f};
  old.yaw = 30, old.pitch = -25, old.distance = 114.269f;
  ses_view_set_pose(d.ses, old);
  desk_frames(&d, 3);
  desk_select(&d, "Level");
  desk_frames(&d, 3);
  CHECK(whole(see(&d, NULL)));
  switch_to(&d, LOOK_BENCH);
  CHECK(whole(see(&d, NULL)));
  CHECK(ses_view_pose(d.ses).distance <= least_distance(&d, &old, 400) * 1.3f);
  desk_close(&d);
}

// The Well is chosen last, but there is nothing of it to see, so it says nothing about how small the Fox may
// get.
TEST(something_scaled_to_nothing_makes_no_speck_of_the_others) {
  static const float places[][3] = {{0, 0, 0}, {5, 1, 0}};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "no-speck", true, "Fox")) return;
    CHECK(spfx_doc_set(d.ses->store, ses_at(d.ses, desk_item(&d, "Well").id), "transform.scale",
                       "[0.0, 0.0, 0.0]"));
    put_thing(&d, "Well", places[i][0], places[i][1], places[i][2]);
    go_far_away(&d);
    choose_both(&d, (const char *const[]){"Fox", "Well"}, 2);
    switch_to(&d, LOOK_BENCH);
    CHECK(check_whole(&d, "Fox", "beside nothing"));
    CHECK(on_screen(&d, "Fox").h >= 40);
    desk_close(&d);
  }
}

// With the usual room around both of them, the one chosen last would be a speck.
TEST(two_things_that_just_fit_come_without_the_room_around_them) {
  desk d;
  if (!desk_open_sized(&d, "just-fits", LOOK_PAGES, 800, 700)) return;
  ses_pose pose = ses_view_pose(d.ses);
  pose.center = (spfx_vec2){-52.75f, -27.93f};
  pose.zoom = 0.488f;
  ses_view_set_pose(d.ses, pose);
  desk_frames(&d, 4);
  choose_both(&d, (const char *const[]){"Well", "Gate"}, 2);
  CHECK(!(see(&d, NULL).inside > 0));
  switch_to(&d, LOOK_BENCH);
  check_whole(&d, "Well", "chosen first");
  check_whole(&d, "Gate", "chosen last");
  desk_close(&d);
}
