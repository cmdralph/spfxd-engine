// What was chosen in a list comes into view without a change of the zoom, but it does come into view.
#include "support.h"

#include <stdio.h>
#include <string.h>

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

// Something long or flat may reach behind the camera, which isn't in it for that.
TEST(what_only_reaches_behind_the_camera_is_shown_from_where_it_is) {
  rig r;
  rig_start(&r, "behind");
  const spfx_rect room = {200, 100, 300, 200};
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_ready(&r);
  select_only(&r, FOX);
  ses_lens lens = ses_lens_edit(r.ses);
  ses_box box = {0};
  ses_bounds(r.ses, ses_entity(r.ses, item_of(FOX)), &lens, &box);
  CHECK(box.any);
  spfx_vec3 size = spfx_vec3_sub(box.max, box.min);
  // A ground of 90 by 74 m, seen from 10 m away, and a wall of 67 m that begins behind the camera.
  const spfx_vec3 wanted[2] = {{90, 0.5f, 74}, {67, 3, 1}};
  for (int i = 0; i < 2; i++) {
    char scale[96];
    snprintf(scale, sizeof(scale), "[%.4f, %.4f, %.4f]", (double)(wanted[i].x / size.x),
             (double)(wanted[i].y / size.y), (double)(wanted[i].z / size.z));
    CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(FOX)), "transform.scale", scale));
    rig_frames(&r, 2);
    ses_pose pose = ses_view_pose(r.ses);
    pose.yaw = 30;
    pose.pitch = -20;
    pose.distance = 10;
    pose.focus = SPFX_VEC3(0, 0, -200); // It is behind the camera.
    ses_view_set_pose(r.ses, pose);
    ses_view_frame(r.ses, room, false, 0);
    CHECK_NEAR(r.ses->view.pose.distance, 10, 1e-4);
    ses_outline_shape shape = {0};
    CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  }
  rig_end(&r);
}

TEST(a_thing_is_measured_from_any_place_with_what_lies_outside_the_view) {
  rig r;
  rig_start(&r, "measure");
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_ready(&r);
  const spfx_rect view = r.ses->view.rect;
  spfx_rect all = {0}, part = {0};
  ses_pose pose = ses_view_pose(r.ses);
  ses_select_none(r.ses);
  CHECK(!ses_view_measure(r.ses, &pose, view, &all));
  select_only(&r, FOX);
  ses_view_frame(r.ses, view, true, 0);
  pose = ses_view_pose(r.ses);
  ses_outline_shape shape = {0};
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  CHECK(ses_view_measure(r.ses, &pose, view, &all));
  CHECK_NEAR(all.x, shape.bounds.x, 0.01);
  CHECK_NEAR(all.w, shape.bounds.w, 0.01);

  // Moved until its middle is at the edge: half of the outline is left, and it is as wide as before. The
  // camera itself stands where it stood.
  float by = view.x + view.w - all.x - all.w / 2;
  ses_pose aside = ses_view_shifted(r.ses, pose, SPFX_VEC2(by, 0));
  CHECK(ses_view_measure(r.ses, &aside, view, &part));
  CHECK(part.w > all.w * 0.8f);
  ses_pose now = ses_view_pose(r.ses);
  CHECK(memcmp(&now, &pose, sizeof(now)) == 0);
  ses_lens lens = ses_lens_edit(r.ses);
  ses_box box = {0};
  spfx_vec2 was, is;
  ses_bounds(r.ses, ses_entity(r.ses, item_of(FOX)), &lens, &box);
  const spfx_vec3 middle = spfx_vec3_lerp(box.min, box.max, 0.5f);
  CHECK(ses_lens_to_pixel(&lens, middle, &was));
  ses_view_set_pose(r.ses, aside);
  lens = ses_lens_edit(r.ses);
  CHECK(ses_lens_to_pixel(&lens, middle, &is));
  CHECK_NEAR(is.x - was.x, by, 0.1);
  CHECK_NEAR(is.y, was.y, 0.1);
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  CHECK(shape.bounds.w < part.w * 0.8f);

  // In a view of another place it is somewhere else, and behind the camera it is nowhere.
  CHECK(ses_view_measure(r.ses, &pose, (spfx_rect){view.x + 100, view.y, view.w, view.h}, &part));
  CHECK_NEAR(part.x, all.x + 100, 0.01);
  pose.yaw += 180;
  pose.focus.z += 500;
  aside = pose;
  aside.focus.z -= 1000;
  CHECK(ses_view_measure(r.ses, &pose, view, &part) != ses_view_measure(r.ses, &aside, view, &part));
  rig_end(&r);
}
