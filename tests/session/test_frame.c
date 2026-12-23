// What was chosen in a list comes into view without a change of the zoom, but it does come into view.
#include "support.h"

// Seen from so near, the middle of its outline is far from where the middle of the knight is.
TEST(a_model_that_is_too_large_comes_into_view) {
  rig r;
  rig_start(&r, "too-large");
  const spfx_rect room = {200, 100, 300, 200};
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_ready(&r);
  select_only(&r, FOX);
  ses_view_frame(r.ses, room, true, 0);
  ses_pose whole = r.ses->view.pose;
  for (int i = 0; i < 24; i++) {
    ses_pose pose = whole;
    pose.yaw = 15 * (float)i;
    pose.distance = whole.distance * 0.2f;
    ses_view_set_pose(r.ses, pose);
    ses_lens lens = ses_lens_edit(r.ses);
    pose.focus = spfx_vec3_add(pose.focus, spfx_vec3_scale(lens.right, i % 2 ? 1.5f : -1.5f));
    ses_view_set_pose(r.ses, pose);
    ses_view_frame(r.ses, room, false, 0);
    ses_outline_shape shape = {0};
    size_t seen = ses_view_shapes(r.ses, &shape, 1);
    spfx_rect b = shape.bounds;
    float w = spfx_min(b.x + b.w, room.x + room.w) - spfx_max(b.x, room.x);
    float h = spfx_min(b.y + b.h, room.y + room.h) - spfx_max(b.y, room.y);
    if (!seen || w < room.w / 4 || h < room.h / 4)
      test_fail(__FILE__, __LINE__, "turned by %.0f: %.0f, %.0f, %.0f x %.0f", (double)pose.yaw, (double)b.x,
                (double)b.y, (double)b.w, (double)b.h);
  }
  rig_end(&r);
}

TEST(a_model_is_never_shown_from_inside) {
  rig r;
  rig_start(&r, "inside");
  const spfx_rect room = {200, 100, 300, 200};
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_ready(&r);
  select_only(&r, FOX); // The knight, which has the same ID there.
  ses_view_frame(r.ses, room, true, 0);
  ses_pose whole = r.ses->view.pose;

  // Far away and with much room in front of it, only the place changes.
  ses_pose pose = whole;
  pose.focus.x += 500;
  ses_view_set_pose(r.ses, pose);
  ses_view_frame(r.ses, room, false, 0);
  CHECK_NEAR(r.ses->view.pose.distance, whole.distance, 1e-4);
  ses_outline_shape shape = {0};
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);

  // So near that the camera would stand in the knight, it steps back as far as F does.
  pose.distance = 0.1f;
  pose.focus.z -= 500; // The knight is behind it.
  ses_view_set_pose(r.ses, pose);
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 0);
  ses_view_frame(r.ses, room, false, 0);
  CHECK_NEAR(r.ses->view.pose.distance, whole.distance, 1e-4);
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  CHECK(shape.bounds.x >= room.x && shape.bounds.x + shape.bounds.w <= room.x + room.w);
  CHECK(shape.bounds.y >= room.y && shape.bounds.y + shape.bounds.h <= room.y + room.h);
  rig_end(&r);
}
