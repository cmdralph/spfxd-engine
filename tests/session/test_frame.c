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

TEST(what_is_in_the_middle_stays_there_when_the_view_gets_depth_and_loses_it) {
  for (int model = 0; model < 2; model++) {
    rig r;
    rig_start_with(&r, "middle",
                   model ? "\n[entity." FOX "]\nname = \"Knight\"\nmesh.mesh = \"@" KNIGHT
                           " models/knight.glb\"\ntransform.position = [7.0, 3.0, 0.0]\n"
                         : "\n[entity." FOX "]\nname = \"Stone\"\nsprite.image = \"@" STONE
                           " art/stone.png\"\ntransform.position = [7.0, 3.0, 0.0]\n");
    ses_view_set_mode(r.ses, SES_VIEW_2D);
    select_only(&r, FOX);
    const spfx_rect view = r.ses->view.rect;
    ses_view_frame(r.ses, view, true, 0);
    ses_view_set_zoom(r.ses, ses_view_zoom(r.ses) / 4);
    for (int i = 0; i < 4; i++) {
      ses_outline_shape shape = {0};
      CHECK_INT(outline(&r, &shape), 1);
      const spfx_rect b = shape.bounds;
      CHECK(b.w < view.w / 2 && b.h < view.h / 2);
      CHECK(b.x < view.x + view.w / 2 && b.x + b.w > view.x + view.w / 2);
      CHECK(b.y < view.y + view.h / 2 && b.y + b.h > view.y + view.h / 2);
      ses_view_set_mode(r.ses, i % 2 ? SES_VIEW_2D : SES_VIEW_3D);
    }
    rig_end(&r);
  }
}

// Flat pictures in layers and models lie apart on the screen as soon as the view is turned, by the same way
// at any distance.
TEST(pictures_in_layers_and_models_are_shown_together) {
  rig r;
  rig_start_with(&r, "mixed",
                 "\n[entity." TREES "]\nname = \"Group\"\n"
                 "\n[entity." OAK "]\nname = \"Flat\"\nparent = \"" TREES "\"\n"
                 "sprite.image = \"@" STONE " art/stone.png\"\ntransform.position = [-4.0, 1.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Model\"\nparent = \"" TREES "\"\n"
                 "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [5.0, 0.0, 0.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  const spfx_rect room = {60, 40, 700, 520};
  const float yaws[] = {0, 30, -30, 15};
  for (int i = 0; i < 4; i++) {
    look_from(&r, SPFX_VEC3(3.0f * (float)i, 4, 12), -25, yaws[i]);
    select_only(&r, TREES);
    ses_view_frame(r.ses, room, true, 0);
    ses_outline_shape shape = {0};
    CHECK_INT(outline(&r, &shape), 1);
    const spfx_rect b = shape.bounds;
    CHECK(b.x >= room.x && b.y >= room.y && b.x + b.w <= room.x + room.w && b.y + b.h <= room.y + room.h);
    CHECK_NEAR(b.x + b.w / 2, room.x + room.w / 2, 2);
    CHECK_NEAR(b.y + b.h / 2, room.y + room.h / 2, 2);
    CHECK(b.w > room.w * 0.6f || b.h > room.h * 0.6f); // As large as it gets.
    // Without zoom, what is inside already doesn't move, and what isn't comes in.
    const ses_pose pose = r.ses->view.pose;
    ses_view_frame(r.ses, room, false, 0);
    CHECK(memcmp(&pose, &r.ses->view.pose, sizeof(pose)) == 0);
    ses_view_set_pose(r.ses, ses_view_shifted(r.ses, NULL, pose, SPFX_VEC2(500, 100)));
    ses_view_frame(r.ses, room, false, 0);
    CHECK_INT(outline(&r, &shape), 1);
    CHECK(shape.bounds.x >= room.x - 1 && shape.bounds.x + shape.bounds.w <= room.x + room.w + 1);
    CHECK_NEAR(r.ses->view.pose.distance, pose.distance, 1e-3f);
  }
  // Seen from the side they lie further apart than the window is wide. Better one of them than two dots.
  // From behind they move against each other.
  for (int behind = 0; behind < 2; behind++) {
    look_from(&r, SPFX_VEC3(0, 4, behind ? -12 : 12), -5, behind ? 180 : 88);
    ses_view_frame(r.ses, (spfx_rect){0, 0, 300, 200}, true, 0);
    const ses_item flat = item_of(OAK), model = item_of(ELM);
    const spfx_rect view = r.ses->view.rect;
    const ses_pose pose = r.ses->view.pose;
    ses_measure a = {0}, b = {0};
    CHECK(ses_view_measure(r.ses, &flat, &pose, view, (spfx_rect){0, 0, 300, 200}, &a));
    CHECK(ses_view_measure(r.ses, &model, &pose, view, (spfx_rect){0, 0, 300, 200}, &b));
    CHECK(a.inside > 0.99f * a.area || b.inside > 0.99f * b.area);
    CHECK(a.bounds.h > 30 || b.bounds.h > 30);
  }
  rig_end(&r);
}

// How far the middle of the one thing is from the middle of the view, in pixels, and the pixels of a metre
// where it stands.
static float off_the_middle(rig *r, float *metre) {
  ses_lens lens = ses_lens_edit(r->ses);
  ses_box box = {0};
  ses_bounds(r->ses, ses_entity(r->ses, item_of(FOX)), &lens, &box);
  if (box.layers) lens = ses_lens_of_layers(&lens);
  const spfx_vec3 at = spfx_vec3_lerp(box.min, box.max, 0.5f);
  spfx_vec2 p = {0};
  CHECK(ses_lens_to_pixel(&lens, at, &p));
  *metre = ses_lens_scale(&lens, at);
  const spfx_rect view = r->ses->view.rect;
  return spfx_vec2_length(SPFX_VEC2(p.x - view.x - view.w / 2, p.y - view.y - view.h / 2));
}

// Brings the middle of the thing to the middle of the view, as panning does.
static void pan_to_it(rig *r) {
  const spfx_rect view = r->ses->view.rect;
  const ses_item item = item_of(FOX);
  ses_measure m = {0};
  for (int i = 0; i < 4; i++) { // With depth one step doesn't get all the way.
    const ses_pose pose = ses_view_pose(r->ses);
    CHECK(ses_view_measure(r->ses, &item, &pose, view, view, &m));
    const spfx_vec2 by = {view.x + view.w / 2 - m.bounds.x - m.bounds.w / 2,
                          view.y + view.h / 2 - m.bounds.y - m.bounds.h / 2};
    ses_view_set_pose(r->ses, ses_view_shifted(r->ses, &item, pose, by));
  }
}

// A picture in a layer and a model, each at three depths. What is in the middle stays there at the same size,
// within 3 %, on the way to depth and back. None of these distances is near the limits of the feel values.
TEST(what_is_in_the_middle_keeps_its_place_and_size_at_any_depth_between_2d_and_3d) {
  for (int model = 0; model < 2; model++)
    for (int z = -8; z <= 8; z += 8) {
      rig r;
      char text[256];
      snprintf(text, sizeof(text),
               "\n[entity." FOX "]\nname = \"Thing\"\n%s\ntransform.position = [7.0, 3.0, %d.0]\n",
               model ? "mesh.mesh = \"@" KNIGHT " models/knight.glb\""
                     : "sprite.image = \"@" STONE " art/stone.png\"",
               z);
      rig_start_with(&r, "depths", text);
      select_only(&r, FOX);
      for (int i = 0; i < 6; i++) {
        const bool to_depth = i < 3;
        ses_view_set_mode(r.ses, to_depth ? SES_VIEW_2D : SES_VIEW_3D);
        ses_pose pose = ses_view_pose(r.ses);
        pose.zoom = 0.25f * (float)(1 << i % 3);
        pose.yaw = 30;
        pose.pitch = -25;
        pose.distance = 20.0f * (float)(1 << i % 3);
        ses_view_set_pose(r.ses, pose);
        pan_to_it(&r);
        float was, is;
        CHECK(off_the_middle(&r, &was) < 2);
        const spfx_rect view = r.ses->view.rect;
        const spfx_vec2 middle = {view.x + view.w / 2, view.y + view.h / 2};
        CHECK(ses_pick(r.ses, middle, NULL).id == ses_entity(r.ses, item_of(FOX)).id);
        ses_view_set_mode(r.ses, to_depth ? SES_VIEW_3D : SES_VIEW_2D);
        // The point of a model under the middle may lie half a metre before or behind the model's middle.
        const float off = off_the_middle(&r, &is), room = model ? 0.5f * was + 2 : 2;
        if (off > room || fabsf(is - was) > 0.03f * was)
          test_fail(__FILE__, __LINE__, "%s at z %d, %s: %.0f pixels off, a metre was %.1f and is %.1f",
                    model ? "model" : "picture", z, to_depth ? "to 3D" : "to 2D", (double)off, (double)was,
                    (double)is);
      }
      rig_end(&r);
    }
}

// A file in another order than the editor writes counts as changed from the start, but nobody has begun to
// work in it.
TEST(a_scene_that_lists_children_first_opens_with_all_of_it_in_view) {
  const char *group = "\n[entity." TREES "]\nname = \"Group\"\ntransform.position = [20.0, 0.0, 0.0]\n";
  const char *model = "\n[entity." OAK "]\nname = \"Model\"\nparent = \"" TREES "\"\n"
                      "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [5.0, 0.0, 0.0]\n";
  ses_pose poses[2];
  for (int first = 0; first < 2; first++) {
    char text[1000];
    snprintf(text, sizeof(text), "%s%s", first ? model : group, first ? group : model);
    rig r;
    rig_start_with(&r, "children-first", text);
    rig_close(&r);
    rig_open(&r);
    CHECK(r.ses->waiting); // The model is still being read.
    CHECK(ses_unsaved(r.ses) == (first != 0));
    rig_ready(&r);
    poses[first] = ses_view_pose(r.ses);
    rig_end(&r);
  }
  CHECK_VEC3(poses[1].focus, poses[0].focus.x, poses[0].focus.y, poses[0].focus.z, 1e-3);
  CHECK_NEAR(poses[1].distance, poses[0].distance, 1e-3);
}

static void put(rig *r, const char *object, const char *place) {
  CHECK(spfx_doc_set(r->ses->store, ses_at(r->ses, id_of(object)), "transform.position", place));
}

static bool is_at(rig *r, const ses_item *item, const ses_place *place) {
  const ses_place now = ses_place_of(r->ses, item);
  return ses_same_place(&now, place);
}

TEST(whether_something_was_moved_is_asked_of_the_scene_and_not_of_the_view) {
  rig r;
  rig_start(&r, "moved");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  const ses_item fox = item_of(FOX), nobody = {0};
  ses_select_none(r.ses);
  CHECK(!ses_place_of(r.ses, NULL).parts);
  CHECK(!ses_place_of(r.ses, &nobody).parts);
  select_only(&r, FOX);
  const ses_place at_first = ses_place_of(r.ses, NULL);
  CHECK(at_first.parts == 1 && is_at(&r, &fox, &at_first));
  // From wherever it is seen, and also out of view.
  look_from(&r, SPFX_VEC3(300, 4, 12), -25, 120);
  CHECK(is_at(&r, NULL, &at_first));
  // A picture in a layer looks the same further back.
  put(&r, FOX, "[0.0, 0.0, -0.001]");
  CHECK(!is_at(&r, NULL, &at_first));
  put(&r, FOX, "[0.0, 0.0, 0.0]");
  CHECK(is_at(&r, NULL, &at_first));

  // Of a group any part counts, and in whatever order several were chosen.
  select_only(&r, TREES);
  const ses_place trees = ses_place_of(r.ses, NULL);
  put(&r, ELM, "[0.0, 0.25, 0.0]");
  CHECK(!is_at(&r, NULL, &trees));
  CHECK(is_at(&r, &fox, &at_first));
  select_only(&r, FOX);
  select_also(&r, TREES);
  const ses_place both = ses_place_of(r.ses, NULL);
  select_only(&r, TREES);
  select_also(&r, FOX);
  CHECK(is_at(&r, NULL, &both));
  rig_end(&r);
}

// A light has no size, and a picture that is turned around fills the same place.
TEST(a_light_that_was_moved_and_a_picture_turned_around_count_as_moved) {
  rig r;
  rig_start(&r, "light-moved");
  const ses_item sun = item_of(SUN), fox = item_of(FOX);
  const ses_place light = ses_place_of(r.ses, &sun), picture = ses_place_of(r.ses, &fox);
  put(&r, SUN, "[50.0, 0.0, 0.0]");
  CHECK(!is_at(&r, &sun, &light));
  CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(FOX)), "transform.rotation", "[0.0, 0.0, 180.0]"));
  CHECK(!is_at(&r, &fox, &picture));
  rig_end(&r);
}

// The model stands behind the camera, so that nothing between the two is on the screen.
TEST(a_picture_and_a_model_behind_the_camera_are_moved_by_as_much_as_was_asked) {
  rig r;
  rig_start_with(&r, "behind",
                 "\n[entity." OAK "]\nname = \"Flat\"\n"
                 "sprite.image = \"@" STONE " art/stone.png\"\ntransform.position = [0.0, 0.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Model\"\n"
                 "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [0.0, 0.0, 40.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 0, 12), 0, 0);
  select_only(&r, OAK);
  select_also(&r, ELM);
  const spfx_rect view = r.ses->view.rect;
  const ses_pose pose = ses_view_pose(r.ses),
                 aside = ses_view_shifted(r.ses, NULL, pose, SPFX_VEC2(100, -50));
  ses_measure was = {0}, is = {0};
  CHECK(ses_view_measure(r.ses, NULL, &pose, view, view, &was));
  CHECK(ses_view_measure(r.ses, NULL, &aside, view, view, &is));
  CHECK_NEAR(is.bounds.x - was.bounds.x, 100, 1);
  CHECK_NEAR(is.bounds.y - was.bounds.y, -50, 1);
  CHECK_NEAR(is.bounds.w, was.bounds.w, 0.1);
  rig_end(&r);
}

static void change(rig *r, const char *object, const char *key, const char *value) {
  CHECK(spfx_doc_set(r->ses->store, ses_at(r->ses, id_of(object)), key, value));
}

TEST(turning_and_resizing_count_as_moved_and_a_picture_that_faces_the_camera_does_not) {
  rig r;
  rig_start(&r, "resized");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  const ses_item fox = item_of(FOX);
  const ses_place at_first = ses_place_of(r.ses, &fox);
  change(&r, FOX, "transform.scale", "[2.0, 2.0, 1.0]");
  const ses_place larger = ses_place_of(r.ses, &fox);
  CHECK(!ses_same_place(&larger, &at_first));
  change(&r, FOX, "transform.rotation", "[0.0, 0.0, 30.0]");
  const ses_place turned = ses_place_of(r.ses, &fox);
  CHECK(!ses_same_place(&turned, &larger));
  change(&r, FOX, "sprite.mode", "\"world\"");
  change(&r, FOX, "sprite.billboard", "\"facing\"");
  look_from(&r, SPFX_VEC3(0, 4, 12), -25, 0);
  const ses_place facing = ses_place_of(r.ses, &fox);
  look_from(&r, SPFX_VEC3(12, 4, 0), -25, 90);
  const ses_place aside = ses_place_of(r.ses, &fox);
  CHECK(ses_same_place(&aside, &facing));
  rig_end(&r);
}

TEST(a_picture_and_a_model_in_front_of_the_camera_are_moved_by_the_focus) {
  rig r;
  rig_start_with(&r, "in-front",
                 "\n[entity." OAK "]\nname = \"Flat\"\n"
                 "sprite.image = \"@" STONE " art/stone.png\"\ntransform.position = [0.0, 0.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Model\"\n"
                 "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [0.0, 0.0, 6.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 0, 12), 0, 0);
  select_only(&r, OAK);
  select_also(&r, ELM);
  const ses_item flat = item_of(OAK);
  const spfx_rect view = r.ses->view.rect;
  const ses_pose pose = ses_view_pose(r.ses), aside = ses_view_shifted(r.ses, NULL, pose, SPFX_VEC2(100, 0));
  ses_measure was = {0}, is = {0};
  CHECK(ses_view_measure(r.ses, &flat, &pose, view, view, &was));
  CHECK(ses_view_measure(r.ses, &flat, &aside, view, view, &is));
  CHECK_NEAR(is.bounds.x - was.bounds.x, 100, 1);
  rig_end(&r);
}
