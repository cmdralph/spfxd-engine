// Several things are chosen that lie too far apart for any view, and somebody goes to another arrangement.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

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
