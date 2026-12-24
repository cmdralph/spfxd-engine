// Several things are chosen that lie too far apart for any view, and somebody goes to another arrangement.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <stdio.h>

// The Fox and the Well far apart, and a view of the empty scene from `x` that shows so many points of a
// metre.
static bool open_apart(desk *d, float x, float zoom) {
  if (!desk_open_sized(d, "apart", LOOK_CANVAS, 1000, 700)) return false;
  put_thing(d, "Fox", -60, 0, 0);
  put_thing(d, "Well", 60, 0, 0);
  ses_pose pose = ses_view_pose(d->ses);
  pose.center = (spfx_vec2){x, 0};
  pose.zoom = zoom;
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 4);
  return true;
}

// The last of the names that has a place is there, and the same stretch of the scene is across the view.
static void check_last(desk *d, const char *last, float from, const char *when) {
  const float across = stretch(d), wanted = clamped(d, from);
  if (free_share(d, last) < 0.99f)
    test_fail(__FILE__, __LINE__, "%s: %s was chosen last, and %.2f of it is in view", when, last,
              (double)free_share(d, last));
  if (across < wanted * 0.99f || across > wanted * 1.01f)
    test_fail(__FILE__, __LINE__, "%s: %.0f of the scene is across the view instead of %.0f", when,
              (double)across, (double)wanted);
}

// Also from where the other one, which makes up more than half of both, would come in sooner.
TEST(of_two_things_too_far_apart_for_any_view_the_one_chosen_last_is_shown) {
  static const float starts[] = {0, 100.5f, 130, -100.5f};
  for (int i = 0; i < 8; i++) {
    const char *first = i & 1 ? "Fox" : "Well", *last = i & 1 ? "Well" : "Fox";
    desk d;
    if (!open_apart(&d, starts[i / 2], 0.1f)) return;
    choose_both(&d, (const char *const[]){first, last}, 2);
    CHECK(!see(&d, NULL).inside);
    const float from = stretch(&d);
    switch_to(&d, i & 2 ? LOOK_PAGES : LOOK_BENCH);
    char when[32];
    snprintf(when, sizeof(when), "from %.1f", (double)starts[i / 2]);
    check_last(&d, last, from, when);
    desk_close(&d);
  }
}

TEST(surroundings_chosen_last_leave_the_thing_before_them_in_view) {
  desk d;
  if (!open_apart(&d, 0, 0.1f)) return;
  choose_both(&d, (const char *const[]){"Well", "Fox", "Night"}, 3);
  const float from = stretch(&d);
  switch_to(&d, LOOK_BENCH);
  check_last(&d, "Fox", from, "with the night");
  desk_close(&d);
}

// Somebody looks at a few of them, and nothing was chosen since. That one of them is far away is no reason to
// go there.
TEST(what_is_in_view_of_things_far_apart_stays_there) {
  static const char *const names[] = {"Ledge coin", "High coin", "Path coin", "Fox"};
  desk d;
  if (!open_apart(&d, 0, 1)) return;
  put_thing(&d, "Fox", 250, 0, 0);
  put_thing(&d, "Ledge coin", 0, 0, 0);
  put_thing(&d, "High coin", 0, 2, 0);
  put_thing(&d, "Path coin", 0, -2, 0);
  choose_both(&d, names, 4);
  ses_pose pose = ses_view_pose(d.ses);
  pose.center = (spfx_vec2){0, 0};
  pose.zoom = 1;
  ses_view_set_pose(d.ses, pose);
  desk_frames(&d, 4);
  const float middle = middle_of(&d);
  CHECK(free_share(&d, "Ledge coin") > 0.99f);
  switch_to(&d, LOOK_BENCH);
  CHECK(free_share(&d, "Ledge coin") > 0.99f);
  CHECK_NEAR(middle_of(&d), middle, 0.01f);
  desk_close(&d);
}

// Both were in view in a wide scene. A narrow one can't show them even from as far away as it goes, and in
// the middle between them there is nothing.
TEST(of_two_things_that_have_no_room_any_more_one_stays_in_view) {
  for (int i = 0; i < 2; i++) {
    const char *first = i ? "Fox" : "Well", *last = i ? "Well" : "Fox";
    desk d;
    if (!desk_open_sized(&d, "no-room", LOOK_PAGES, 800, 700)) return;
    put_thing(&d, "Fox", 37, 0, 0);
    put_thing(&d, "Well", -37, 0, 0);
    ses_pose pose = ses_view_pose(d.ses);
    pose.center = (spfx_vec2){0, 0};
    pose.zoom = 0.078f;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_both(&d, (const char *const[]){first, last}, 2);
    check_whole(&d, first, "before");
    check_whole(&d, last, "before");
    switch_to(&d, LOOK_BENCH);
    CHECK(d.look->scene.w < 400);
    check_whole(&d, last, "chosen last");
    desk_close(&d);
  }
}

// Both have room together, but only from so far away that the Well is a speck.
TEST(something_huge_chosen_too_makes_no_speck_of_the_one_chosen_last) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!desk_open_sized(&d, "speck", LOOK_CANVAS, 1440, 900)) return;
    if (deep) press(&d, LOOK_DO_MODE);
    ses_pose pose = ses_view_pose(d.ses);
    pose.zoom *= 2;
    pose.center.y += 25;
    pose.focus.y += 25;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_both(&d, (const char *const[]){"Hills", "Well"}, 2);
    CHECK(free_share(&d, "Well") < 0.01f);
    const float from = stretch(&d);
    switch_to(&d, LOOK_BENCH);
    const spfx_rect well = on_screen(&d, "Well");
    CHECK(free_share(&d, "Well") > 0.99f);
    if (spfx_max(well.w, well.h) < 40)
      test_fail(__FILE__, __LINE__, "the Well is %.0f by %.0f, from %.1f to %.1f", (double)well.w,
                (double)well.h, (double)from, (double)stretch(&d));
    desk_close(&d);
  }
}

// With depth as well, and wherever the camera looks: also if the one chosen last is behind it.
TEST(with_depth_the_one_chosen_last_is_shown_of_things_too_far_apart) {
  static const float places[][3] = {{60, 0, 0},    {-60, 0, 0},    {0, 0, 60},    {4, 0, 90},
                                    {90, 0, 3},    {-200, 0, 4},   {30, 0, 3.5f}, {-8, 0, 5},
                                    {400, 0, -50}, {-400, 0, -90}, {2, 0, 3},     {1000, 0, 0}};
  for (int i = 0; i < 12; i++) {
    desk d;
    if (!open_with(&d, "apart-deep", true, "Fox")) return;
    look_straight(&d);
    put_thing(&d, "Well", places[i][0] * 5, places[i][1], places[i][2] * 5);
    put_thing(&d, "Fox", -places[i][0] * 5, places[i][1], -400);
    ses_pose pose = ses_view_pose(d.ses);
    pose.focus.y += 200;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_both(&d, (const char *const[]){"Fox", "Well"}, 2);
    CHECK(!see(&d, NULL).inside);
    switch_to(&d, LOOK_BENCH);
    if (free_share(&d, "Well") < 0.5f) // Which is what counts as in view.
      test_fail(__FILE__, __LINE__, "place %d: %.2f of the Well is in view", i,
                (double)free_share(&d, "Well"));
    const spfx_rect well = on_screen(&d, "Well");
    if (spfx_max(well.w, well.h) < 40)
      test_fail(__FILE__, __LINE__, "place %d: the Well is %.0f by %.0f", i, (double)well.w, (double)well.h);
    desk_close(&d);
  }
}

// From so far away that both are small anyway, there is no reason to show only one of them.
TEST(things_that_are_small_at_this_stretch_are_shown_together) {
  desk d;
  if (!open_apart(&d, 400, 0.1f)) return;
  put_thing(&d, "Fox", -15, 0, 0);
  put_thing(&d, "Well", 15, 0, 0);
  choose_both(&d, (const char *const[]){"Fox", "Well"}, 2);
  CHECK(!see(&d, NULL).inside);
  const float from = stretch(&d);
  switch_to(&d, LOOK_BENCH);
  CHECK(on_screen(&d, "Well").w < 40);
  check_last(&d, "Well", from, "small");
  CHECK(free_share(&d, "Fox") > 0.99f);
  desk_close(&d);
}

// The larger one makes up nearly all of both, so it alone would be more than half of them. And the smaller
// one may be a little smaller than before, whichever was chosen last.
TEST(all_of_several_things_come_into_view_beside_something_larger) {
  static const char *const orders[][2] = {{"Path coin", "Well"}, {"Well", "Path coin"}, {"Fox", "Well"}};
  for (int i = 0; i < 6; i++) {
    const char *const *both = orders[i / 2];
    desk d;
    if (!open_with(&d, "beside", i & 1, "Lantern")) return;
    const ses_pose start = ses_view_pose(d.ses);
    for (int far = 8; far <= 26; far += 6) {
      if (d.look->way != LOOK_CANVAS) switch_to(&d, LOOK_CANVAS);
      ses_select_none(d.ses);
      put_thing(&d, "Path coin", (float)far, 1, 0);
      put_thing(&d, "Fox", (float)far, 1, 0);
      put_thing(&d, "Well", 0, 0, 0);
      ses_view_set_pose(d.ses, start);
      go_far_away(&d);
      choose_both(&d, both, 2);
      CHECK(!see(&d, NULL).inside);
      switch_to(&d, LOOK_BENCH);
      char when[32];
      snprintf(when, sizeof(when), "%d m apart", far);
      check_whole(&d, both[0], when);
      check_whole(&d, both[1], when);
    }
    desk_close(&d);
  }
}

// It has a place, but nothing of it can be seen from anywhere.
TEST(something_scaled_to_nothing_leaves_the_others_in_view) {
  static const float places[][3] = {{0, 0, 0}, {5, 1, 0}, {-30, 0, 8}};
  for (int i = 0; i < 6; i++) {
    const bool deep = i & 1;
    const float *at = places[i / 2];
    desk d;
    if (!open_with(&d, "nothing-left", deep, "Fox")) return;
    CHECK(spfx_doc_set(d.ses->store, ses_at(d.ses, desk_item(&d, "Well").id), "transform.scale",
                       "[0.0, 0.0, 0.0]"));
    put_thing(&d, "Well", at[0], at[1], at[2]);
    go_far_away(&d);
    choose_both(&d, (const char *const[]){"Fox", "Well"}, 2);
    CHECK(free_share(&d, "Fox") < 0.01f);
    switch_to(&d, LOOK_BENCH);
    check_whole(&d, "Fox", "beside nothing");
    desk_close(&d);
  }
}
