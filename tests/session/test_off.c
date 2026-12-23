// Switching things off, and finding, outlining and moving what is off.
#include "support.h"

#include <SDL3/SDL.h>
#include <spfx/transform.h>
#include <stdlib.h>

static bool set_one(rig *r, const char *object, bool active) {
  const ses_item item = item_of(object);
  return ses_set_active(r->ses, &item, 1, active);
}

static ses_row row_of(rig *r, const char *parent, const char *object) {
  ses_row rows[32];
  size_t count = ses_children(r->ses, parent ? item_of(parent) : (ses_item){0}, rows, 32);
  for (size_t i = 0; i < count && i < 32; i++)
    if (rows[i].item.id.value == id_of(object).value) return rows[i];
  test_fail(__FILE__, __LINE__, "there is no row for %s", object);
  return (ses_row){0};
}

static bool mark_of_thing(rig *r, const char *object, ses_marker *out) {
  ses_marker marks[32];
  size_t count = ses_view_markers(r->ses, marks, 32);
  for (size_t i = 0; i < count && i < 32; i++)
    if (marks[i].item.id.value == id_of(object).value) {
      *out = marks[i];
      return true;
    }
  return false;
}

static ses_outline_shape shape_of(rig *r, const char *object) {
  select_only(r, object);
  ses_outline_shape shape = {0};
  CHECK_INT(outline(r, &shape), 1);
  return shape;
}

#define CHECK_BOUNDS(shape, x_, y_, w_, h_)                                                                  \
  do {                                                                                                       \
    spfx_rect b_ = (shape).bounds;                                                                           \
    if (fabsf(b_.x - (x_)) > 0.5f || fabsf(b_.y - (y_)) > 0.5f || fabsf(b_.w - (w_)) > 0.5f ||               \
        fabsf(b_.h - (h_)) > 0.5f)                                                                           \
      test_fail(__FILE__, __LINE__, "the outline is %g %g %g %g", (double)b_.x, (double)b_.y, (double)b_.w,  \
                (double)b_.h);                                                                               \
  } while (0)

TEST(switching_off_is_one_step_and_leaves_what_is_off) {
  rig r;
  rig_start(&r, "off-step");
  char *before = scene_text(&r);
  CHECK(!set_one(&r, FOX, true)); // On already.
  CHECK(ses_undo_label(r.ses) == NULL);
  uint64_t rows = ses_outline_version(r.ses);
  CHECK(set_one(&r, FOX, false));
  CHECK(ses_outline_version(r.ses) != rows);
  CHECK(row_of(&r, NULL, FOX).off && !row_of(&r, NULL, FOX).active);
  CHECK_FRESH(&r, "switching off");
  char *off = scene_text(&r);
  CHECK(strstr(off, "name = \"Fox\"\nactive = false\n") != NULL);
  CHECK_UNDO(&r, before, "Switch off Fox");
  CHECK(!set_one(&r, FOX, false));
  CHECK(set_one(&r, FOX, true));
  char *on = scene_text(&r);
  CHECK_STR(on, before); // No line is left behind.
  const ses_item three[4] = {item_of(FOX), item_of(SUN), item_of(CAMERA), item_of(ELM)};
  CHECK(ses_set_active(r.ses, three, 3, false));
  CHECK_STR(ses_undo_label(r.ses), "Switch off 3 things");
  CHECK(ses_set_active(r.ses, three, 4, true)); // Elm is on as it is.
  CHECK_STR(ses_undo_label(r.ses), "Switch on 3 things");
  CHECK(!ses_set_active(r.ses, three, 4, true));
  CHECK(!ses_set_active(r.ses, three, 0, false));
  const ses_item gone[2] = {item_of(FOX), item_of(STONE)};
  CHECK(!ses_set_active(r.ses, gone, 2, false)); // All or none.
  CHECK(!row_of(&r, NULL, FOX).off);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!set_one(&r, FOX, false));
  ses_play_stop(r.ses);
  free(on);
  free(off);
  free(before);
  rig_end(&r);
}

TEST(what_is_below_goes_off_and_keeps_its_own_setting) {
  rig r;
  rig_start(&r, "off-below");
  CHECK(set_one(&r, TREES, false));
  CHECK(row_of(&r, NULL, TREES).off);
  CHECK(!row_of(&r, TREES, OAK).off && !row_of(&r, TREES, OAK).active);
  uint64_t rows = ses_outline_version(r.ses);
  CHECK(set_one(&r, OAK, false)); // Nothing about its being on changes, but its row does.
  CHECK(ses_outline_version(r.ses) != rows);
  CHECK(set_one(&r, TREES, true));
  CHECK(row_of(&r, TREES, OAK).off && !row_of(&r, TREES, OAK).active);
  CHECK(!row_of(&r, TREES, ELM).off && row_of(&r, TREES, ELM).active);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  ses_row oak = {0}, rows_now[8];
  ses_row trees = row_of(&r, NULL, TREES);
  size_t count = ses_children(r.ses, trees.item, rows_now, 8);
  for (size_t i = 0; i < count && i < 8; i++)
    if (!strcmp(rows_now[i].name, "Oak")) oak = rows_now[i];
  CHECK(oak.off && !oak.active);
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 0);
  select_only(&r, OAK);
  ses_outline_shape shape;
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 0);
  ses_play_stop(r.ses);
  rig_end(&r);
}

TEST(what_is_switched_off_itself_has_a_mark) {
  rig r;
  rig_start(&r, "off-marks");
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 2); // Sun and camera.
  ses_marker mark = {0};
  CHECK(set_one(&r, FOX, false));
  CHECK(mark_of_thing(&r, FOX, &mark));
  CHECK(mark.off && !mark.active && mark.kind == SES_KIND_SPRITE);
  CHECK_NEAR(mark.pixel.x, 400, 0.01);
  CHECK_NEAR(mark.pixel.y, 300, 0.01);
  CHECK(mark_of_thing(&r, SUN, &mark) && !mark.off);
  CHECK(set_one(&r, SUN, false));
  CHECK(mark_of_thing(&r, SUN, &mark) && mark.off);
  CHECK(set_one(&r, TREES, false));
  CHECK(mark_of_thing(&r, TREES, &mark));
  CHECK(mark.off && mark.kind == SES_KIND_GROUP);
  CHECK_NEAR(mark.pixel.x, 560, 0.5); // The middle of what would be seen.
  CHECK_NEAR(mark.pixel.y, 268, 0.5);
  CHECK(!mark_of_thing(&r, OAK, &mark));
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 4);
  // Lights and empty things below something off have none.
  CHECK(set_one(&r, SUN, true));
  CHECK(ses_move_item(r.ses, item_of(SUN), item_of(TREES), (ses_item){0}));
  CHECK(!mark_of_thing(&r, SUN, &mark));
  CHECK(ses_create(r.ses, "empty", item_of(TREES), NULL));
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 3); // Fox, Trees and the camera.
  CHECK(set_one(&r, OAK, false));
  CHECK(mark_of_thing(&r, OAK, &mark) && mark.off); // Off itself, below something off.
  CHECK_NEAR(mark.pixel.y, 236, 0.5);
  rig_end(&r);
}

TEST(the_mark_stands_in_the_middle_of_the_outline) {
  rig r;
  rig_start_with(&r, "off-middle",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
                 "\n[entity." ELM "]\nname = \"Glow\"\nparent = \"" FOX "\"\n"
                 "transform.position = [3.0, 1.0, 0.0]\nsprite.image = \"@" STONE " art/stone.png\"\n");
  CHECK(set_one(&r, FOX, false));
  ses_marker mark = {0};
  CHECK(mark_of_thing(&r, FOX, &mark));
  ses_outline_shape shape = shape_of(&r, FOX);
  CHECK_BOUNDS(shape, 384, 284, 32, 32); // Its own picture; what hangs on it reaches to the right.
  CHECK_NEAR(mark.pixel.x, 400, 0.5);
  CHECK_NEAR(mark.pixel.y, 300, 0.5);
  ses_select_none(r.ses);
  click(&r, 400, 300);
  CHECK_STR(only_selected(&r), "Fox");
  // Seen at a slant, the middle of an outline is not where the middle of the thing falls.
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(4, -3, 5), -30, 35);
  CHECK(mark_of_thing(&r, FOX, &mark));
  shape = shape_of(&r, FOX);
  CHECK_NEAR(mark.pixel.x, shape.bounds.x + shape.bounds.w / 2, 0.5);
  CHECK_NEAR(mark.pixel.y, shape.bounds.y + shape.bounds.h / 2, 0.5);
  ses_select_none(r.ses);
  click(&r, mark.pixel.x, mark.pixel.y);
  CHECK_STR(only_selected(&r), "Fox");
  rig_end(&r);
}

TEST(a_mark_is_the_only_way_to_hit_what_is_off) {
  rig r;
  rig_start_with(&r, "off-pick",
                 "\n[entity." ELM "]\nname = \"Behind\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n");
  CHECK(r.ses->view.feel.marker_size < 30);
  click(&r, 415, 300);
  CHECK_STR(only_selected(&r), "Fox");
  ses_select_none(r.ses);
  CHECK(set_one(&r, FOX, false));
  click(&r, 415, 300); // Beside the mark, where Fox would be.
  CHECK_STR(only_selected(&r), "Behind");
  click(&r, 400, 300);
  CHECK_STR(only_selected(&r), "Fox");
  rig_end(&r);
}

TEST(a_click_and_a_box_take_marks_and_nothing_else_that_is_off) {
  rig r;
  rig_start(&r, "off-box");
  CHECK(set_one(&r, TREES, false));
  click(&r, 560, 300); // Where Elm would be.
  CHECK_STR(only_selected(&r), "(none)");
  click(&r, 560, 268);
  CHECK_STR(only_selected(&r), "Trees");
  ses_select_none(r.ses);
  drag(&r, 500, 150, 640, 360); // All around where Oak and Elm would be, and the mark.
  CHECK_STR(only_selected(&r), "Trees");
  ses_select_none(r.ses);
  drag(&r, 500, 150, 640, 250); // Where Oak would be, without the mark.
  CHECK_STR(only_selected(&r), "(none)");
  rig_end(&r);
}

TEST(what_is_off_is_outlined_as_if_it_were_on) {
  rig r;
  rig_start(&r, "off-outline");
  CHECK(set_one(&r, FOX, false));
  ses_outline_shape shape = shape_of(&r, FOX);
  CHECK(shape.off);
  CHECK_BOUNDS(shape, 384, 284, 32, 32);
  CHECK(!shape_of(&r, SUN).off);
  CHECK(set_one(&r, TREES, false));
  shape = shape_of(&r, TREES);
  CHECK(shape.off);
  CHECK_BOUNDS(shape, 528, 204, 64, 128);
  shape = shape_of(&r, OAK); // Off through its parent.
  CHECK(shape.off);
  CHECK_BOUNDS(shape, 528, 204, 64, 64);
  CHECK(set_one(&r, ELM, false));
  CHECK_BOUNDS(shape_of(&r, TREES), 528, 204, 64, 64); // Elm would not be seen if Trees were on.
  CHECK(set_one(&r, TREES, true));
  CHECK(!shape_of(&r, TREES).off);
  CHECK_BOUNDS(shape_of(&r, ELM), 528, 268, 64, 64);
  rig_end(&r);
}

TEST(what_is_off_can_be_dragged_nudged_and_framed) {
  rig r;
  rig_start(&r, "off-move");
  CHECK(set_one(&r, FOX, false));
  drag(&r, 400, 300, 432, 300);
  CHECK_VEC3(local_of(&r, FOX), 1, 0, 0, 1e-4);
  CHECK(set_one(&r, TREES, false));
  drag(&r, 560, 268, 592, 268); // By its mark, which is not at its place.
  CHECK_VEC3(local_of(&r, TREES), 6, 0, 0, 1e-4);
  float snap = ses_view_snap(r.ses);
  ses_view_nudge(r.ses, 1, 0, false);
  CHECK(local_of(&r, TREES).x > 6 && local_of(&r, TREES).x <= 6 + snap + 0.1f);
  select_only(&r, OAK); // Off through its parent.
  float oak = local_of(&r, OAK).x;
  ses_view_nudge(r.ses, 0, 1, false);
  CHECK(local_of(&r, OAK).x != oak); // Its parent is turned, so up is along its x.
  CHECK(ses_undo(r.ses));
  select_only(&r, TREES);
  r.ses->view.pose.focus = SPFX_VEC3(100, 100, 0);
  ses_view_frame(r.ses, (spfx_rect){0, 0, 800, 600}, true, 0);
  spfx_vec2 middle = {0};
  CHECK(ses_view_to_pixel(r.ses, SPFX_VEC3(world_of(&r, TREES).x, 1, 0), &middle));
  CHECK_NEAR(middle.x, 400, 1);
  CHECK_NEAR(middle.y, 300, 1);
  rig_end(&r);
}

TEST(a_model_that_was_off_from_the_start_has_its_size) {
  rig r;
  rig_start_with(&r, "off-model",
                 "\n[entity." FOX "]\nname = \"Knight\"\nactive = false\nmesh.mesh = \"@" KNIGHT
                 " models/knight.glb\"\n");
  shape_of(&r, FOX); // Asking is what starts reading it.
  rig_ready(&r);
  ses_outline_shape off = shape_of(&r, FOX);
  CHECK(off.off && off.bounds.w > 0);
  CHECK(set_one(&r, FOX, true));
  ses_outline_shape on = shape_of(&r, FOX);
  CHECK(!on.off);
  CHECK_BOUNDS(off, on.bounds.x, on.bounds.y, on.bounds.w, on.bounds.h);
  CHECK(on.bounds.w > 30); // More than a mark.
  rig_end(&r);
}

TEST(an_active_that_is_no_bool_is_one_problem_and_the_thing_is_on) {
  rig r;
  rig_start_with(&r, "off-wrong", "\n[entity." FOX "]\nname = \"Fox\"\nactive = \"no\"\n");
  wait_for(&r, "active", 1);
  CHECK(row_of(&r, NULL, FOX).active && !row_of(&r, NULL, FOX).off);
  ses_problem problem = {0};
  CHECK_INT(problems_with(&r, "active", &problem), 1); // Said once, though two notice it.
  CHECK_STR(problem.where, "one, Fox");
  CHECK(!set_one(&r, FOX, true));
  CHECK(set_one(&r, FOX, false));
  CHECK(row_of(&r, NULL, FOX).off);
  rig_end(&r);
}

TEST(copying_and_duplicating_keep_what_is_off) {
  rig r;
  rig_start(&r, "off-copy");
  CHECK(set_one(&r, OAK, false));
  select_only(&r, TREES);
  CHECK(ses_duplicate_selection(r.ses));
  ses_item copy = {0};
  ses_row rows[4];
  CHECK_INT(ses_selection(r.ses, &copy, 1), 1);
  CHECK_INT(ses_children(r.ses, copy, rows, 4), 2);
  CHECK(rows[0].off && !rows[1].off);
  CHECK(ses_copy(r.ses));
  CHECK(ses_save(r.ses));
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_paste(r.ses, NULL));
  CHECK_INT(ses_selection(r.ses, &copy, 1), 1);
  CHECK_INT(ses_children(r.ses, copy, rows, 4), 2);
  CHECK(rows[0].off && !rows[1].off);
  rig_end(&r);
}

TEST(the_scripts_of_something_off_do_not_run_in_the_game) {
  rig r;
  rig_start_with(&r, "off-play",
                 "\n[entity." FOX "]\nname = \"Fox\"\nactive = false\nscript.walker.source = \"@" WALKER
                 " scripts/walker.luau\"\n\n[entity." ELM
                 "]\nname = \"Elm\"\nscript.walker.source = \"@" WALKER
                 " scripts/walker.luau\"\n\n[entity." CAMERA "]\nname = \"Camera\"\n"
                 "transform.position = [0.0, 0.0, 10.0]\ncamera.projection = \"orthographic\"\n");
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  rig_frames(&r, 30);
  const spfx_world *world = spfx_app_world(r.app);
  spfx_entity fox = spfx_find(world, (spfx_entity){0}, "Fox"),
              elm = spfx_find(world, (spfx_entity){0}, "Elm");
  CHECK(!spfx_active(world, fox) && spfx_active(world, elm));
  CHECK_NEAR(spfx_transform_get(world, fox)->position.x, 0, 0);
  CHECK(spfx_transform_get(world, elm)->position.x > 0.5f);
  ses_play_stop(r.ses);
  rig_end(&r);
}
