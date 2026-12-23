// What is shown before something is added, the compass, the file behind a component and the right button.
#include "support.h"

#include <spfx/input.h>
#include <spfx/light.h>
#include <spfx/reflect.h>
#include <spfx/world.h>
#include <stdlib.h>

static void same_shape(const ses_outline_shape *before, const ses_outline_shape *after, const char *name) {
  if (before->point_count != after->point_count)
    test_fail(__FILE__, __LINE__, "%s: %d points before, %d after", name, (int)before->point_count,
              (int)after->point_count);
  for (int i = 0; i < 4; i++) {
    CHECK_NEAR(before->corner[i].x, after->corner[i].x, 0.01);
    CHECK_NEAR(before->corner[i].y, after->corner[i].y, 0.01);
  }
  for (int i = 0; i < (int)before->point_count && i < (int)after->point_count; i++) {
    CHECK_NEAR(before->point[i].at.x, after->point[i].at.x, 0.01);
    CHECK_NEAR(before->point[i].at.y, after->point[i].at.y, 0.01);
  }
  CHECK_NEAR(before->bounds.x, after->bounds.x, 0.01);
  CHECK_NEAR(before->bounds.y, after->bounds.y, 0.01);
  CHECK_NEAR(before->bounds.w, after->bounds.w, 0.01);
  CHECK_NEAR(before->bounds.h, after->bounds.h, 0.01);
}

// Shows it, adds it, and compares; gives the step back.
static void shown_as_added(rig *r, const char *name, const char *parent, spfx_vec2 pixel) {
  ses_item under = parent ? item_of(parent) : (ses_item){0};
  ses_outline_shape shown, added;
  char *before = scene_text(r);
  uint64_t version = ses_version(r->ses), rows = ses_outline_version(r->ses);
  size_t problems = ses_problems(r->ses, NULL, 0);
  const char *label = ses_undo_label(r->ses);
  CHECK(ses_new_shape(r->ses, name, under, &pixel, &shown));
  CHECK(shown.point_count > 0);
  char *still = scene_text(r);
  CHECK_STR(still, before); // Looking changes nothing.
  CHECK(ses_version(r->ses) == version && ses_outline_version(r->ses) == rows);
  CHECK_INT(ses_problems(r->ses, NULL, 0), problems);
  CHECK(ses_undo_label(r->ses) == label);
  CHECK(ses_create(r->ses, name, under, &pixel));
  CHECK_INT(outline(r, &added), 1);
  if (!strcmp(name, "empty") || !strcmp(name, "light") || !strcmp(name, "camera")) {
    // Without a size everything is at its place.
    spfx_vec2 at = {0};
    ses_item item = {0};
    CHECK_INT(ses_selection(r->ses, &item, 1), 1);
    CHECK(ses_view_to_pixel(r->ses, spfx_world_position(r->ses->edit, ses_entity(r->ses, item)), &at));
    for (int i = 0; i < 4; i++) {
      CHECK_NEAR(shown.corner[i].x, at.x, 0.01);
      CHECK_NEAR(shown.corner[i].y, at.y, 0.01);
    }
    CHECK_NEAR(shown.bounds.w, 0, 1e-6);
  } else {
    same_shape(&shown, &added, name);
  }
  CHECK(ses_undo(r->ses));
  free(still);
  free(before);
}

static const char *const NAMES[] = {"sprite", "@" STONE, "@" KNIGHT, "empty", "light", "camera"};

static void every_kind(rig *r, const char *parent) {
  for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++)
    shown_as_added(r, NAMES[i], parent, SPFX_VEC2(317.3f, 201.9f));
}

// Nothing in the first scene shows the knight, so asking for its shape is what starts reading it.
static void read_the_model(rig *r) {
  ses_outline_shape shape;
  CHECK(ses_new_shape(r->ses, "@" KNIGHT, (ses_item){0}, &MIDDLE, &shape));
  CHECK_INT(shape.point_count, 4);
  CHECK_NEAR(shape.bounds.w, 0, 0); // Not read yet, so it has no size.
  rig_ready(r);
  CHECK(ses_new_shape(r->ses, "@" KNIGHT, (ses_item){0}, &MIDDLE, &shape));
  CHECK(shape.bounds.w > 0);
}

TEST(the_shape_shown_before_is_that_of_what_is_added_in_2d) {
  rig r;
  rig_start(&r, "new-shape");
  ses_view_set_snap(r.ses, 0);
  read_the_model(&r);
  every_kind(&r, NULL);
  every_kind(&r, TREES); // Moved, turned and scaled.
  ses_view_set_snap(r.ses, 0.5f);
  every_kind(&r, NULL);
  every_kind(&r, TREES);
  ses_outline_shape shape;
  CHECK(ses_new_shape(r.ses, "sprite", (ses_item){0}, &MIDDLE, &shape));
  CHECK_NEAR(shape.bounds.w, UNIT, 0.01);
  CHECK(ses_new_shape(r.ses, "@" STONE, (ses_item){0}, NULL, &shape)); // In the middle of the view.
  CHECK_NEAR(shape.bounds.x + shape.bounds.w / 2, 400, 0.01);
  rig_end(&r);
}

TEST(the_shape_shown_before_is_that_of_what_is_added_in_3d) {
  rig r;
  rig_start(&r, "new-shape-3d");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 10, 10), -45, 0);
  read_the_model(&r);
  every_kind(&r, NULL);
  every_kind(&r, TREES);
  rig_end(&r);
}

TEST(there_is_no_shape_for_what_cannot_be_added) {
  rig r;
  rig_start(&r, "new-shape-none");
  ses_outline_shape shape;
  CHECK(!ses_new_shape(r.ses, "nothing", (ses_item){0}, &MIDDLE, &shape));
  CHECK(!ses_new_shape(r.ses, "@" SCENE, (ses_item){0}, &MIDDLE, &shape));
  CHECK(!ses_new_shape(r.ses, "empty", item_of(STONE), &MIDDLE, &shape));
  CHECK(!ses_new_shape(r.ses, NULL, (ses_item){0}, &MIDDLE, &shape));
  CHECK_INT(shape.point_count, 0);
  CHECK(!ses_new_shape(r.ses, "empty", (ses_item){0}, &MIDDLE, NULL));
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_new_shape(r.ses, "empty", (ses_item){0}, &MIDDLE, &shape));
  ses_play_stop(r.ses);
  rig_end(&r);
}

TEST(the_compass_says_where_the_axes_point) {
  rig r;
  rig_start(&r, "compass");
  spfx_vec3 axes[3];
  CHECK(!ses_view_compass(r.ses, axes)); // 2D.
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 0, 10), 0, 0);
  CHECK(ses_view_compass(r.ses, axes));
  CHECK_VEC3(axes[0], 1, 0, 0, 1e-5);
  CHECK_VEC3(axes[1], 0, 1, 0, 1e-5);
  CHECK_VEC3(axes[2], 0, 0, 1, 1e-5);
  look_from(&r, SPFX_VEC3(0, 5, 10), -30, 0);
  CHECK(ses_view_compass(r.ses, axes));
  CHECK_VEC3(axes[0], 1, 0, 0, 1e-5);
  CHECK_VEC3(axes[1], 0, 0.866, 0.5, 1e-3); // Up leans towards the eye.
  CHECK_VEC3(axes[2], 0, -0.5, 0.866, 1e-3);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_view_compass(r.ses, axes));
  ses_play_stop(r.ses);
  rig_end(&r);
}

TEST(a_scripts_component_names_its_file) {
  rig r;
  rig_start_with(&r, "component-file",
                 "\n[entity." FOX "]\nname = \"Fox\"\nscript.walker.source = \"@" WALKER
                 " scripts/walker.luau\"\n");
  spfx_type walker = spfx_registry_find(spfx_world_registry(r.ses->edit), "script:" WALKER);
  CHECK(walker);
  CHECK_INT(ses_component_file(r.ses, walker).value, id_of(WALKER).value);
  CHECK_INT(ses_component_file(r.ses, SPFX_TYPE_LIGHT).value, 0);
  CHECK_INT(ses_component_file(r.ses, 0).value, 0);
  CHECK_INT(ses_component_file(r.ses, 40000).value, 0);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  walker = spfx_registry_find(spfx_world_registry(spfx_app_world(r.app)), "script:" WALKER);
  CHECK_INT(ses_component_file(r.ses, walker).value, id_of(WALKER).value);
  ses_play_stop(r.ses);
  rig_end(&r);
}

TEST(a_right_click_leaves_everything_as_it_was) {
  rig r;
  rig_start(&r, "right-click");
  for (int round = 0; round < 2; round++) {
    if (round) {
      ses_view_set_mode(r.ses, SES_VIEW_3D);
      look_from(&r, SPFX_VEC3(0, 6, 10), -30, 0);
    }
    select_only(&r, FOX);
    ses_pose pose = r.ses->view.pose;
    bool shown = r.ses->view.shown;
    char *before = scene_text(&r);
    const char *label = ses_undo_label(r.ses);
    for (int on = 0; on < 2; on++) { // On a thing and beside it.
      ses_pointer p = at_pixel(on ? 400 : 100, on ? 300 : 80);
      p.button = SPFX_BUTTON_RIGHT;
      ses_view_press(r.ses, &p);
      ses_view_move(r.ses, &p); // The pointer is reported where it already was.
      ses_view_release(r.ses, &p);
      rig_frames(&r, 3);
    }
    CHECK(!memcmp(&pose, &r.ses->view.pose, sizeof(pose)));
    CHECK(r.ses->view.shown == shown);
    CHECK_STR(only_selected(&r), "Fox");
    CHECK(ses_undo_label(r.ses) == label);
    char *after = scene_text(&r);
    CHECK_STR(after, before);
    // Once it moves, it does what it did.
    ses_pointer p = at_pixel(100, 80);
    p.button = SPFX_BUTTON_RIGHT;
    ses_view_press(r.ses, &p);
    p.position = SPFX_VEC2(160, 120);
    ses_view_move(r.ses, &p);
    ses_view_release(r.ses, &p);
    CHECK(memcmp(&pose, &r.ses->view.pose, sizeof(pose)) != 0);
    free(after);
    free(before);
  }
  rig_end(&r);
}
