// D between 2D and 3D, where what is chosen has just no room any more: it steps back where it is.
#include "view_editor/rules.h"

#include <math.h>

// It may step back, but its middle stays where somebody looks at it, within 12 points. How much larger it is
// then.
static float turn_and_compare(desk *d, const char *when, float value) {
  const sight before = see(d, NULL);
  const spfx_vec2 was = centre_of(before);
  desk_do(d, LOOK_DO_MODE);
  desk_frames(d, 40);
  const sight after = see(d, NULL);
  const spfx_vec2 is = centre_of(after);
  if (!whole(after))
    test_fail(__FILE__, __LINE__, "%s %g: only %.0f %% is in view", when, (double)value,
              (double)(100 * after.inside / after.area));
  if (hypotf(is.x - was.x, is.y - was.y) > 12)
    test_fail(__FILE__, __LINE__, "%s %g: its middle went %.0f, %.0f", when, (double)value,
              (double)(is.x - was.x), (double)(is.y - was.y));
  return after.bounds.h / before.bounds.h;
}

TEST(from_close_by_a_thing_steps_back_where_it_is) {
  float first = 0, last = 0;
  desk d;
  if (!desk_open_sized(&d, "close-by", LOOK_CANVAS, 1440, 900)) return;
  desk_select(&d, "Well");
  desk_do(&d, LOOK_DO_MODE);
  desk_frames(&d, 40);
  ses_pose aside = ses_view_pose(d.ses);
  aside.yaw = 54; // Seen from a corner it looks larger than from the front.
  aside.pitch = -34;
  ses_view_set_pose(d.ses, aside);
  desk_do(&d, LOOK_DO_MODE);
  desk_frames(&d, 40);
  for (int i = 0; i < 6; i++) {
    const ses_item well = desk_item(&d, "Well");
    ses_pose pose = ses_view_pose(d.ses);
    pose.zoom = 2 + 0.1f * (float)i;
    ses_view_set_pose(d.ses, pose);
    const spfx_vec2 at = centre_of(see(&d, NULL));
    ses_view_set_pose(d.ses, ses_view_shifted(d.ses, &well, pose, (spfx_vec2){506 - at.x, 422 - at.y}));
    desk_frames(&d, 2);
    last = turn_and_compare(&d, "zoom", pose.zoom);
    if (!i) first = last;
    desk_do(&d, LOOK_DO_MODE);
    desk_frames(&d, 40);
  }
  CHECK(last < 0.9f * first); // It had room at first, and none in the end.
  desk_close(&d);
}

// Of small things far apart, the hair that is missing at each end is a lot of what is seen of them.
TEST(a_row_of_small_things_steps_back_where_it_is) {
  float first = 0, last = 0;
  desk d;
  if (!desk_open_sized(&d, "row", LOOK_BENCH, 1200, 900)) return;
  desk_select(&d, "Coins");
  desk_do(&d, LOOK_DO_MODE);
  desk_frames(&d, 40);
  for (int i = 0; i < 10; i++) {
    const ses_item coins = desk_item(&d, "Coins");
    ses_pose pose = ses_view_pose(d.ses);
    pose.distance = 20.4f + 0.2f * (float)i;
    ses_view_set_pose(d.ses, pose);
    for (int k = 0; k < 3; k++) {
      const spfx_vec2 at = centre_of(see(&d, NULL));
      ses_view_set_pose(
          d.ses, ses_view_shifted(d.ses, &coins, ses_view_pose(d.ses), (spfx_vec2){540 - at.x, 473 - at.y}));
    }
    desk_frames(&d, 2);
    last = turn_and_compare(&d, "distance", pose.distance);
    if (!i) first = last;
    desk_do(&d, LOOK_DO_MODE);
    desk_frames(&d, 40);
  }
  CHECK(first < 0.9f * last); // Here it was the other way round.
  desk_close(&d);
}
