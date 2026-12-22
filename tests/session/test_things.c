// Where everything in the view is, for panels that must not cover it, and what a hand can take hold of there.
#include "support.h"

#include <SDL3/SDL.h>

#define CHECK_BOUNDS(b, px, py, width, height)                                                               \
  do {                                                                                                       \
    CHECK_NEAR((b).x, px, 0.1);                                                                              \
    CHECK_NEAR((b).y, py, 0.1);                                                                              \
    CHECK_NEAR((b).w, width, 0.1);                                                                           \
    CHECK_NEAR((b).h, height, 0.1);                                                                          \
  } while (0)

TEST(everything_that_shows_has_its_place_in_the_view) {
  rig r;
  rig_start(&r, "things");
  ses_thing_shape t[8] = {0};
  select_only(&r, FOX);                       // What is chosen makes no difference.
  CHECK_INT(ses_view_things(r.ses, t, 8), 3); // Not the group, the light or the camera.
  CHECK_INT(t[0].item.id.value, id_of(FOX).value);
  CHECK_BOUNDS(t[0].bounds, 384, 284, 32, 32);
  CHECK_INT(t[1].item.id.value, id_of(OAK).value);
  CHECK_BOUNDS(t[1].bounds, 528, 204, 64, 64);
  CHECK_INT(t[2].item.id.value, id_of(ELM).value);
  CHECK_BOUNDS(t[2].bounds, 528, 268, 64, 64);
  // As many as fit are written, and all are counted.
  t[1].item.id.value = 7;
  CHECK_INT(ses_view_things(r.ses, t, 1), 3);
  CHECK_INT(t[1].item.id.value, 7);
  CHECK_INT(ses_view_things(r.ses, NULL, 0), 3);
  // Partly outside, all of its bounds are given. Quite outside, it isn't there.
  r.ses->view.pose.center = SPFX_VEC2(12.5f, 0);
  CHECK_INT(ses_view_things(r.ses, t, 8), 3);
  CHECK_BOUNDS(t[0].bounds, -16, 284, 32, 32);
  r.ses->view.pose.center = SPFX_VEC2(13.5f, 0);
  CHECK_INT(ses_view_things(r.ses, t, 8), 2);
  CHECK_INT(t[0].item.id.value, id_of(OAK).value);
  rig_end(&r);
}

TEST(backdrops_count_and_hidden_things_do_not) {
  rig r;
  rig_start_with(&r, "things-backdrop",
                 "\n[entity." FOX "]\nname = \"Sky\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
                 "sprite.size = [100.0, 50.0]\n"
                 "\n[entity." OAK "]\nname = \"Hidden\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
                 "sprite.hidden = true\n");
  ses_thing_shape t[4] = {0};
  CHECK_INT(ses_view_things(r.ses, t, 4), 1);
  CHECK_INT(t[0].item.id.value, id_of(FOX).value);
  CHECK_BOUNDS(t[0].bounds, 400 - 1600, 300 - 800, 3200, 1600);
  spfx_set_active(r.ses->edit, t[0].item.entity, false);
  CHECK_INT(ses_view_things(r.ses, t, 4), 0);
  rig_end(&r);
}

TEST(a_ground_below_the_eye_is_in_the_view) {
  rig r;
  rig_start_with(&r, "things-ground",
                 "\n[entity." FOX "]\nname = \"Ground\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
                 "transform.scale = [200.0, 0.01, 200.0]\n"
                 "\n[entity." OAK "]\nname = \"Behind\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
                 "transform.position = [0.0, 0.0, 40.0]\n"
                 "\n[entity." ELM "]\nname = \"Ahead\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -30};
  ses_thing_shape t[4] = {0};
  CHECK_INT(ses_view_things(r.ses, t, 4), 2);
  CHECK_INT(t[0].item.id.value, id_of(FOX).value);
  CHECK_INT(t[1].item.id.value, id_of(ELM).value);
  // The ground reaches the lower edge and both sides of the view.
  spfx_rect ground = t[0].bounds;
  CHECK(isfinite(ground.w) && isfinite(ground.h));
  CHECK(ground.x <= 0 && ground.x + ground.w >= 800 && ground.y + ground.h >= 600);
  // Wholly in front of the eye, the bounds are those of the outline.
  select_only(&r, ELM);
  ses_outline_shape shape;
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  CHECK_BOUNDS(t[1].bounds, shape.bounds.x, shape.bounds.y, shape.bounds.w, shape.bounds.h);
  rig_end(&r);
}

TEST(a_running_game_lists_nothing) {
  rig r;
  rig_start(&r, "things-play");
  rig_play(&r);
  ses_thing_shape t[4];
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  CHECK_INT(ses_view_things(r.ses, t, 4), 0);
  ses_play_stop(r.ses);
  CHECK_INT(ses_view_things(r.ses, t, 4), 3);
  rig_end(&r);
}

// ---- What reaches behind the eye ----

#define GROUND                                                                                               \
  "\n[entity." FOX "]\nname = \"Ground\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"                   \
  "transform.scale = [30.0, 0.01, 30.0]\n"

TEST(a_ground_one_stands_on_is_outlined_and_caught) {
  rig r;
  rig_start_with(&r, "ground",
                 GROUND "\n[entity." OAK "]\nname = \"Behind\"\nmesh.mesh = \"@" KNIGHT
                        " models/knight.glb\"\n"
                        "transform.position = [0.0, 0.0, 40.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 2, 0), -10, 0);
  select_only(&r, FOX);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 1);
  // As wide as the view and down to its lower edge. It ends where its far edge is seen.
  ses_body body;
  ses_lens lens = ses_lens_edit(r.ses);
  CHECK(ses_body_of(r.ses, r.ses->edit, ses_entity(r.ses, item_of(FOX)), &lens, &body));
  spfx_vec2 far_edge = {0};
  float top = body.centre.y + body.half[1].y, back = body.centre.z - body.half[2].z;
  CHECK(ses_lens_to_pixel(&lens, SPFX_VEC3(0, top, back), &far_edge));
  CHECK(far_edge.y > 0 && far_edge.y < 500);
  CHECK_NEAR(shape.bounds.y, far_edge.y, 0.01);
  CHECK_NEAR(shape.bounds.x, 0, 0);
  CHECK_NEAR(shape.bounds.w, 800, 0);
  CHECK_NEAR(shape.bounds.y + shape.bounds.h, 600, 1e-3);
  CHECK_NEAR(shape.corner[0].x, 0, 0);
  CHECK_NEAR(shape.corner[0].y, shape.bounds.y, 0);
  CHECK_NEAR(shape.corner[2].x, 800, 0);
  CHECK_NEAR(shape.corner[2].y, 600, 1e-3);
  // A rectangle that stays in the sky doesn't touch it, and one that reaches down to it does.
  drag(&r, 10, 10, 300, shape.bounds.y - 5);
  CHECK_STR(only_selected(&r), "(none)");
  drag(&r, 10, 10, 300, shape.bounds.y + 5);
  CHECK_STR(only_selected(&r), "Ground");
  // What is wholly behind the eye has no outline, and no rectangle catches it.
  select_only(&r, OAK);
  CHECK_INT(outline(&r, &shape), 0);
  drag(&r, 1, 1, 799, 599);
  CHECK_STR(only_selected(&r), "Ground");
  // From a steep angle it fills the view like any backdrop, which only a rectangle around all of it catches.
  look_from(&r, SPFX_VEC3(0, 2, 0), -80, 0);
  select_only(&r, FOX);
  CHECK_INT(outline(&r, &shape), 1);
  CHECK_BOUNDS(shape.bounds, 0, 0, 800, 600);
  ses_select_none(r.ses); // A chosen one would be moved.
  drag(&r, 100, 100, 300, 300);
  CHECK_STR(only_selected(&r), "(none)");
  rig_end(&r);
}

TEST(turning_past_a_corner_does_not_make_the_outline_jump) {
  rig r;
  rig_start_with(&r, "turning", GROUND);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  select_only(&r, FOX);
  ses_body body;
  ses_lens lens = ses_lens_edit(r.ses);
  CHECK(ses_body_of(r.ses, r.ses->edit, ses_entity(r.ses, item_of(FOX)), &lens, &body));
  // On the ground near one of its corners and beside it, so that the corners pass the eye one after another.
  for (int beside = 0; beside < 2; beside++) {
    float x = beside ? 1.1f : 0.8f, z = beside ? 1.2f : 0.7f, most = 0;
    spfx_vec3 eye = {body.centre.x + body.half[0].x * x, 1, body.centre.z + body.half[2].z * z};
    int behind = -1, passed = 0;
    bool seen = false;
    spfx_rect last = {0};
    for (int step = 0; step <= 7200; step++) {
      look_from(&r, eye, -10, (float)step * 0.05f);
      lens = ses_lens_edit(r.ses);
      int now = 0;
      for (int i = 0; i < 4; i++) {
        spfx_vec3 corner = spfx_vec3_add(body.centre, spfx_vec3_scale(body.half[0], i & 1 ? 1.0f : -1.0f));
        corner = spfx_vec3_add(corner, spfx_vec3_scale(body.half[2], i & 2 ? 1.0f : -1.0f));
        now += spfx_vec3_dot(spfx_vec3_sub(corner, lens.position), lens.forward) < 0;
      }
      passed += behind >= 0 && now != behind;
      behind = now;
      ses_outline_shape shape;
      bool seen_before = seen;
      seen = outline(&r, &shape) == 1;
      if (!seen) continue;
      spfx_rect b = shape.bounds;
      CHECK(b.x >= 0 && b.y >= 0 && b.x + b.w <= 800.001f && b.y + b.h <= 600.001f);
      if (seen_before) {
        most = spfx_max(most, spfx_max(fabsf(b.x - last.x), fabsf(b.y - last.y)));
        most = spfx_max(most, fabsf(b.x + b.w - last.x - last.w));
        most = spfx_max(most, fabsf(b.y + b.h - last.y - last.h));
      }
      last = b;
    }
    CHECK(passed >= 4);
    // Pixels in a twentieth of a degree, which moves what is in the middle of the view by half a pixel.
    CHECK(most < 4);
  }
  rig_end(&r);
}

TEST(a_group_out_of_sight_has_no_outline) {
  rig r;
  rig_start_with(&r, "group-behind",
                 "\n[entity." TREES "]\nname = \"Group\"\n"
                 "\n[entity." OAK "]\nname = \"Behind\"\nparent = \"" TREES "\"\n"
                 "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\ntransform.position = [0.0, 0.0, 40.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 1, 10), 0, 0);
  select_only(&r, TREES);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 0); // Its own place is in the view, but it isn't what one sees of it.
  look_from(&r, SPFX_VEC3(0, 1, 50), 0, 0);
  CHECK_INT(outline(&r, &shape), 1);
  rig_end(&r);
}

TEST(a_sprite_lying_flat_is_cut_too) {
  rig r;
  rig_start_with(
      &r, "flat-sprite",
      "\n[entity." FOX "]\nname = \"Floor\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
      "sprite.mode = \"world\"\nsprite.size = [60.0, 60.0]\ntransform.rotation = [-90.0, 0.0, 0.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 2, 0), -10, 0);
  select_only(&r, FOX);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 1);
  CHECK_NEAR(shape.bounds.w, 800, 0);
  CHECK_NEAR(shape.bounds.y + shape.bounds.h, 600, 1e-3);
  look_from(&r, SPFX_VEC3(0, 2, 50), -10, 180);
  CHECK_INT(outline(&r, &shape), 0);
  rig_end(&r);
}

// ---- Held while the scene goes away ----

static void lose_the_scene(rig *r) {
  rig_remove(r, "scenes/one.scene.toml");
  for (int i = 0; i < 1000 && ses_scene(r->ses).value; i++) {
    ses_update(r->ses, 0.01f);
    SDL_Delay(5);
  }
  CHECK_INT(ses_scene(r->ses).value, 0);
}

static void press_with(rig *r, int button, float x, float y) {
  ses_pointer p = at_pixel(x, y);
  p.button = button;
  ses_view_press(r->ses, &p);
}

typedef enum held_as { A_RECTANGLE, A_PRESS, A_PAN } held_as;

typedef enum ending { BY_LETTING_GO, BY_GIVING_UP, BY_OPENING_ANOTHER } ending;

static void hold_and_lose(held_as how, ending then) {
  rig r;
  rig_start(&r, "held-gone");
  if (how == A_RECTANGLE) {
    press(&r, 610, 200);
    move(&r, 500, 340);
    CHECK_INT(r.ses->held.hold, SES_HOLD_BOX);
  } else if (how == A_PRESS) {
    press(&r, 560, 236);
  } else {
    press_with(&r, SPFX_BUTTON_MIDDLE, 100, 100);
  }
  lose_the_scene(&r);
  if (then == BY_OPENING_ANOTHER) { // Without the pointer having been heard of.
    CHECK(ses_open_scene(r.ses, id_of(SECOND)));
    CHECK_INT(r.ses->held.hold, SES_HOLD_NONE);
    CHECK(!spfx_doc_step_open(r.ses->store));
    rig_end(&r);
    return;
  }
  CHECK(!ses_view_box(r.ses, NULL));
  move(&r, 300, 100);
  move(&r, 320, 130);
  CHECK(!ses_view_box(r.ses, NULL));
  if (then == BY_GIVING_UP)
    ses_view_cancel(r.ses);
  else if (how == A_PAN) {
    ses_pointer p = at_pixel(320, 130);
    p.button = SPFX_BUTTON_MIDDLE;
    ses_view_release(r.ses, &p);
  } else {
    release(&r, 320, 130);
  }
  CHECK_INT(r.ses->held.hold, SES_HOLD_NONE);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 0);
  CHECK(!spfx_doc_step_open(r.ses->store));
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_end(&r);
}

TEST(the_scene_can_go_away_under_a_held_button) {
  for (int how = A_RECTANGLE; how <= A_PAN; how++)
    for (int then = BY_LETTING_GO; then <= BY_OPENING_ANOTHER; then++)
      hold_and_lose((held_as)how, (ending)then);
}

// ---- Marks, which are drawn over the scene ----

static spfx_vec2 seen(rig *r, spfx_vec3 place) {
  spfx_vec2 out = {NAN, NAN};
  ses_view_to_pixel(r->ses, place, &out);
  return out;
}

static const char *under_pointer(rig *r, float x, float y) {
  move(r, x, y);
  ses_item item = ses_hovered(r->ses);
  return item.entity.id ? name_of(r, item) : "";
}

#define SKY                                                                                                  \
  "\n[entity." OAK "]\nname = \"Sky\"\nsprite.size = [100.0, 100.0]\nsprite.layer = -5\n"

TEST(a_mark_lies_in_front_of_what_is_drawn_under_it) {
  rig r;
  rig_start_with(&r, "mark-front",
                 SKY "\n[entity." SUN "]\nname = \"Sun\"\nlight.kind = \"sun\"\n"
                     "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n"
                     "transform.position = [0.25, 0.0, 0.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  CHECK_STR(under_pointer(&r, 400, 300), "Sun"); // Over the sky and over the fox.
  CHECK_STR(under_pointer(&r, 389, 311), "Sun");
  CHECK_STR(under_pointer(&r, 420, 300), "Fox"); // Beside the mark.
  CHECK_STR(under_pointer(&r, 300, 300), "Sky");
  click(&r, 400, 300);
  CHECK_STR(only_selected(&r), "Sun");
  click(&r, 400, 300); // Also when it is selected already.
  CHECK_STR(only_selected(&r), "Sun");
  drag(&r, 400, 300, 464, 300);
  CHECK_VEC3(local_of(&r, SUN), 2, 0, 0, 1e-3);
  CHECK_VEC3(local_of(&r, OAK), 0, 0, 0, 0);
  CHECK_VEC3(local_of(&r, FOX), 0.25, 0, 0, 0);
  // A mark whose middle is outside the view isn't drawn, so what is seen there is what is taken.
  r.ses->view.pose.center = SPFX_VEC2(2 + 12.5f + 0.2f, 0);
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 0);
  CHECK_STR(under_pointer(&r, 3, 300), "Sky");
  rig_end(&r);
}

TEST(a_mark_is_no_backdrop_even_with_one_inside) {
  rig r;
  rig_start_with(&r, "mark-sky",
                 "\n[entity." CAMERA "]\nname = \"Camera\"\ncamera.projection = \"orthographic\"\n"
                 "transform.position = [0.0, 0.0, 10.0]\n"
                 "\n[entity." OAK "]\nname = \"Sky\"\nparent = \"" CAMERA "\"\n"
                 "transform.position = [0.0, 0.0, -10.0]\nsprite.size = [100.0, 100.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  drag(&r, 400, 300, 464, 300);
  CHECK_VEC3(world_of(&r, CAMERA), 2, 0, 10, 1e-3);
  CHECK_STR(only_selected(&r), "Camera");
  rig_end(&r);
}

TEST(a_mark_lies_in_front_of_the_ground) {
  rig r;
  rig_start_with(&r, "mark-ground",
                 "\n[entity." FOX "]\nname = \"Ground\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
                 "transform.scale = [30.0, 0.01, 30.0]\n"
                 "\n[entity." SUN "]\nname = \"Lamp\"\nlight.kind = \"point\"\n"
                 "transform.position = [0.0, -0.5, 0.0]\n"); // Below the ground, and still its icon is seen.
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 6, 8), -35, 0);
  spfx_vec2 lamp = seen(&r, SPFX_VEC3(0, -0.5f, 0));
  CHECK_STR(under_pointer(&r, lamp.x, lamp.y), "Lamp");
  CHECK_STR(under_pointer(&r, lamp.x + 40, lamp.y), "Ground");
  click(&r, lamp.x, lamp.y);
  CHECK_STR(only_selected(&r), "Lamp");
  rig_end(&r);
}

TEST(a_game_draws_no_marks_so_they_stay_behind) {
  rig r;
  rig_start_with(&r, "mark-play",
                 "\n[entity." SUN "]\nname = \"Sun\"\nlight.kind = \"sun\"\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n"
                 "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [0.0, 0.0, 10.0]\n"
                 "camera.projection = \"orthographic\"\ncamera.height = 18.75\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  CHECK_STR(under_pointer(&r, 400, 300), "Camera"); // While editing, the later of two marks in one place.
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  CHECK_STR(under_pointer(&r, 400, 300), "Fox");
  rig_end(&r);
}

// ---- What is dragged stays under the pointer ----

// Pulls a thing in small steps from a pixel towards another. At every step the place that was taken is under
// the pointer, or the thing waits; it is never further away than one can see, and never goes back.
static void pull_far(rig *r, const char *object, spfx_vec2 from, spfx_vec2 by, int steps) {
  spfx_vec3 start = world_of(r, object);
  press(r, from.x, from.y);
  float furthest = 0;
  int moved = 0, waited = 0;
  spfx_vec3 last = start;
  for (int i = 1; i <= steps; i++) {
    move(r, from.x + by.x * (float)i, from.y + by.y * (float)i);
    spfx_vec3 now = world_of(r, object);
    ses_lens lens = ses_lens_edit(r->ses);
    float depth = spfx_vec3_dot(spfx_vec3_sub(now, lens.position), lens.forward);
    if (!(depth > 0 && depth <= 90))
      test_fail(__FILE__, __LINE__, "step %d: %g deep, at %g %g %g", i, (double)depth, (double)now.x,
                (double)now.y, (double)now.z);
    float far = spfx_vec3_distance(now, start);
    if (far < furthest - 1e-3f)
      test_fail(__FILE__, __LINE__, "step %d: back to %g from %g", i, (double)far, (double)furthest);
    furthest = spfx_max(furthest, far);
    moved += spfx_vec3_distance(now, last) > 0;
    waited += spfx_vec3_distance(now, last) == 0;
    last = now;
  }
  CHECK(moved > 10 && waited > 10);
  CHECK(furthest > 20); // It goes a long way first.
  release(r, from.x + by.x * (float)steps, from.y + by.y * (float)steps);
  CHECK(ses_undo(r->ses));
}

TEST(a_handle_pulled_past_where_its_line_vanishes_stays_ahead) {
  rig r;
  rig_start_with(&r, "handle-far", "\n[entity." FOX "]\nname = \"Spot\"\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -12, .yaw = 15};
  ses_view_show_axes(r.ses, true);
  select_only(&r, FOX);
  spfx_vec2 origin, ends[3];
  CHECK(ses_view_axes(r.ses, &origin, ends));
  spfx_vec2 along = spfx_vec2_sub(ends[2], origin);
  spfx_vec2 grab = spfx_vec2_add(origin, spfx_vec2_scale(along, 0.8f));
  spfx_vec2 away = spfx_vec2_scale(along, -1 / spfx_vec2_length(along));
  CHECK_INT(move(&r, grab.x, grab.y), SES_GRAB_AXIS_Z);
  pull_far(&r, FOX, grab, away, 400);
  rig_end(&r);
}

TEST(the_ground_does_not_throw_things_to_the_horizon) {
  rig r;
  rig_start_with(&r, "ground-far",
                 "\n[entity." FOX "]\nname = \"Knight\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -22};
  spfx_vec2 middle = seen(&r, SPFX_VEC3(0, 0.1f, 0));
  CHECK_STR(under_pointer(&r, middle.x, middle.y), "Knight");
  pull_far(&r, FOX, middle, SPFX_VEC2(0, -0.75f), 400); // Over the horizon.
  rig_end(&r);
}
