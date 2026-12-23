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
  ses_measure all = {0}, part = {0};
  ses_pose pose = ses_view_pose(r.ses);
  ses_select_none(r.ses);
  CHECK(!ses_view_measure(r.ses, NULL, &pose, view, view, &all));
  select_only(&r, FOX);
  ses_view_frame(r.ses, view, true, 0);
  pose = ses_view_pose(r.ses);
  ses_outline_shape shape = {0};
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  CHECK(ses_view_measure(r.ses, NULL, &pose, view, view, &all));
  CHECK_NEAR(all.bounds.x, shape.bounds.x, 0.01);
  CHECK_NEAR(all.bounds.w, shape.bounds.w, 0.01);
  CHECK(all.area > 0 && all.area <= all.bounds.w * all.bounds.h * 1.001f);
  CHECK_NEAR(all.inside, all.area, all.area * 1e-3f);

  // Moved until its middle is at the edge: half of the outline is left, and it is as wide as before. The
  // camera itself stands where it stood.
  float by = view.x + view.w - all.bounds.x - all.bounds.w / 2;
  ses_pose aside = ses_view_shifted(r.ses, NULL, pose, SPFX_VEC2(by, 0));
  CHECK(ses_view_measure(r.ses, NULL, &aside, view, view, &part));
  CHECK(part.bounds.w > all.bounds.w * 0.8f);
  CHECK(part.inside > part.area * 0.3f && part.inside < part.area * 0.7f);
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
  CHECK(shape.bounds.w < part.bounds.w * 0.8f);

  // In a view of another place it is somewhere else, and behind the camera it is nowhere.
  CHECK(ses_view_measure(r.ses, NULL, &pose, (spfx_rect){view.x + 100, view.y, view.w, view.h}, view, &part));
  CHECK_NEAR(part.bounds.x, all.bounds.x + 100, 0.01);
  pose.yaw += 180;
  pose.focus.z += 500;
  aside = pose;
  aside.focus.z -= 1000;
  CHECK(ses_view_measure(r.ses, NULL, &pose, view, view, &part) !=
        ses_view_measure(r.ses, NULL, &aside, view, view, &part));
  rig_end(&r);
}

// What reaches behind the camera has bounds without end, and yet little of it may be in view.
TEST(of_what_reaches_behind_the_camera_only_what_is_in_view_counts) {
  ses_outline_shape shape = {.point = {{.at = {-90000, -90100}}, {.at = {100, 0}}, {.at = {0, 100}}},
                             .point_count = 3};
  const spfx_rect view = {0, 0, 800, 600};
  float area = ses_area(&shape, NULL), inside = ses_area(&shape, &view);
  CHECK(area > 5e6f);
  CHECK_NEAR(inside, 5000, 60); // The corner at the upper left, below the line from 100 to 100.
  const spfx_rect beside = {200, 200, 800, 600};
  CHECK_NEAR(ses_area(&shape, &beside), 0, 1e-3);
  shape.point_count = 0;
  CHECK_NEAR(ses_area(&shape, &view), 0, 1e-6);
}

TEST(between_the_parts_of_a_group_there_is_nothing_of_it) {
  rig r;
  rig_start_with(&r, "wide-group",
                 "\n[entity." TREES "]\nname = \"Group\"\n"
                 "\n[entity." OAK "]\nname = \"Left\"\nparent = \"" TREES "\"\n"
                 "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [-40.0, 0.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Right\"\nparent = \"" TREES "\"\n"
                 "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [40.0, 0.0, 0.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 1, 10), 0, 0);
  select_only(&r, TREES);
  const spfx_rect view = r.ses->view.rect;
  ses_pose pose = ses_view_pose(r.ses);
  ses_measure group = {0}, left = {0}, right = {0};
  CHECK(ses_view_measure(r.ses, NULL, &pose, view, view, &group));
  CHECK(group.bounds.x < view.x && group.bounds.x + group.bounds.w > view.x + view.w);
  CHECK_NEAR(group.inside, 0, 1e-3);
  const ses_item a = item_of(OAK), b = item_of(ELM);
  CHECK(ses_view_measure(r.ses, &a, &pose, view, view, &left));
  CHECK(ses_view_measure(r.ses, &b, &pose, view, view, &right));
  CHECK(left.area > 100 && right.area > 100);
  CHECK_NEAR(group.area, left.area + right.area, group.area * 1e-3f);
  rig_end(&r);
}
