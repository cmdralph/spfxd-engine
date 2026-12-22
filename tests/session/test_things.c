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

#define SKY "\n[entity." OAK "]\nname = \"Sky\"\nsprite.size = [100.0, 100.0]\nsprite.layer = -5\n"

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

TEST(a_light_that_is_seen_by_what_is_in_it_has_no_mark_in_front) {
  rig r;
  rig_start_with(&r, "mark-lantern",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n"
                 "\n[entity." SUN "]\nname = \"Lantern\"\nparent = \"" FOX "\"\nlight.kind = \"point\"\n"
                 "transform.position = [0.25, 0.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Flame\"\nparent = \"" SUN "\"\nsprite.size = [0.1, 0.1]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  ses_marker m = {0};
  CHECK_INT(ses_view_markers(r.ses, &m, 1), 1);
  CHECK(m.seen_inside);
  CHECK_STR(under_pointer(&r, 408, 300), "Flame");
  CHECK_STR(under_pointer(&r, 402, 300), "Fox"); // Within the reach of the mark that isn't drawn.
  // Without its flame nobody would see where the light is.
  spfx_set_active(r.ses->edit, ses_entity(r.ses, item_of(ELM)), false);
  CHECK_INT(ses_view_markers(r.ses, &m, 1), 1);
  CHECK(!m.seen_inside);
  CHECK_STR(under_pointer(&r, 402, 300), "Lantern");
  rig_end(&r);
}

TEST(what_shows_nothing_in_a_light_does_not_hide_its_mark) {
  static const char *const in_it[] = {
      "sprite.size = [0.1, 0.1]\nsprite.hidden = true\n",
      "mesh.color = \"#ffffff\"\n", // No model chosen.
      "mesh.mesh = \"@" KNIGHT ":mesh/Body models/knight.glb\"\nmesh.hidden = true\n",
      "mesh.mesh = \"@3pm5q1nxw1rn:mesh/flame models/flame.glb\"\n", // Its file is gone.
  };
  for (size_t i = 0; i < sizeof(in_it) / sizeof(in_it[0]); i++) {
    char scene[1024];
    snprintf(scene, sizeof(scene),
             SKY "\n[entity." SUN "]\nname = \"Lantern\"\nlight.kind = \"point\"\n"
                 "\n[entity." ELM "]\nname = \"Flame\"\nparent = \"" SUN
                 "\"\ntransform.position = [3.0, 0.0, 0.0]\n%s",
             in_it[i]);
    rig r;
    rig_start_with(&r, "mark-hidden", scene);
    rig_ready(&r);
    r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
    ses_marker m = {0};
    CHECK(ses_view_markers(r.ses, &m, 1) >= 1);
    CHECK(m.item.id.value == id_of(SUN).value && !m.seen_inside);
    CHECK_STR(under_pointer(&r, 400, 300), "Lantern");
    rig_end(&r);
  }
}

TEST(a_rectangle_takes_a_lantern_by_what_is_seen_of_it) {
  rig r;
  rig_start_with(&r, "mark-box",
                 "\n[entity." SUN "]\nname = \"Lantern\"\nlight.kind = \"point\"\n"
                 "\n[entity." ELM "]\nname = \"Flame\"\nparent = \"" SUN "\"\nsprite.size = [0.1, 0.1]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  drag(&r, 450, 340, 408, 306); // Beside the flame, where the icon would be.
  CHECK_STR(only_selected(&r), "(none)");
  drag(&r, 450, 340, 390, 290);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2); // Both, or the flame would be dragged out of its lantern.
  rig_end(&r);
}

TEST(a_model_whose_file_is_gone_has_a_mark_where_it_stands) {
  rig r;
  rig_start_with(&r, "mark-lost",
                 SKY "\n[entity." FOX "]\nname = \"Well\"\ntransform.position = [2.0, 0.0, 0.0]\n"
                     "mesh.mesh = \"@3pm5q1nxw1rn:mesh/well models/well.glb\"\n"
                     "\n[entity." ELM "]\nname = \"Knight\"\ntransform.position = [-4.0, 0.0, 0.0]\n"
                     "mesh.mesh = \"@" KNIGHT ":mesh/Body models/knight.glb\"\n");
  rig_ready(&r);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  ses_marker m[4] = {0};
  CHECK_INT(ses_view_markers(r.ses, m, 4), 1);
  CHECK(m[0].missing);
  CHECK_INT(m[0].kind, SES_KIND_MESH);
  CHECK_NEAR(m[0].pixel.x, 464, 0.01);
  CHECK_STR(under_pointer(&r, 464, 300), "Well");
  drag(&r, 464, 300, 496, 300);
  CHECK_VEC3(local_of(&r, FOX), 3, 0, 0, 1e-3);
  // One that is hidden on purpose isn't missed.
  spfx_property p;
  CHECK(property_of(&r, "mesh.hidden", &p));
  CHECK(ses_property_set(r.ses, &p, &(bool){true}, SES_EDIT_DONE));
  CHECK_INT(ses_view_markers(r.ses, m, 4), 0);
  rig_end(&r);
}

TEST(surroundings_are_everywhere_so_nothing_marks_them) {
  rig r;
  rig_start_with(&r, "mark-night",
                 "\n[entity." SUN "]\nname = \"Night\"\nenvironment.ambient_2d = \"#808080\"\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 0);
  CHECK_STR(under_pointer(&r, 400, 300), "Fox");
  drag(&r, 300, 200, 500, 400); // A rectangle around both.
  CHECK_STR(only_selected(&r), "Fox");
  spfx_vec2 origin, ends[3];
  ses_view_show_axes(r.ses, true);
  CHECK(ses_view_axes(r.ses, &origin, ends));
  ses_select_item(r.ses, item_of(SUN), SES_SELECT_ONLY); // From the list.
  move(&r, 10, 10);
  CHECK_INT(ses_view_shapes(r.ses, NULL, 0), 0);
  CHECK(!ses_view_axes(r.ses, &origin, ends));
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

// Takes a mark beside its middle and pulls it in small steps. It keeps that place under the pointer.
static void pull_a_mark(rig *r, spfx_vec2 off) {
  spfx_vec2 middle = seen(r, world_of(r, SUN));
  spfx_vec2 at = spfx_vec2_add(middle, off);
  press(r, at.x, at.y);
  CHECK_STR(only_selected(r), "Sun");
  for (int i = 1; i <= 30; i++) {
    move(r, at.x + (float)i * 2, at.y + (float)i);
    spfx_vec2 now = seen(r, world_of(r, SUN));
    // Nothing moves before the press counts as a drag, and nothing jumps when it does.
    float x = i < 2 ? 0 : (float)i * 2, y = i < 2 ? 0 : (float)i;
    CHECK_NEAR(now.x, middle.x + x, 0.3);
    CHECK_NEAR(now.y, middle.y + y, 0.3);
  }
  release(r, at.x + 60, at.y + 30);
  CHECK(ses_undo(r->ses));
}

TEST(a_mark_taken_beside_its_middle_does_not_jump) {
  rig r;
  rig_start(&r, "mark-drag");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  r.ses->view.pose.center = SPFX_VEC2(0, 4); // So that the sun is well inside.
  pull_a_mark(&r, SPFX_VEC2(10, 10));
  // On the grid, a move of less than half a step moves nothing, however far off the middle it was taken.
  ses_view_set_snap(r.ses, 1);
  spfx_vec2 middle = seen(&r, world_of(&r, SUN));
  drag(&r, middle.x + 11, middle.y, middle.x + 17, middle.y);
  CHECK_VEC3(world_of(&r, SUN), 0, 6, 0, 0);
  ses_view_set_snap(r.ses, 0);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 6, 12), 0, 0); // On the plane of the screen.
  pull_a_mark(&r, SPFX_VEC2(-9, 8));
  look_from(&r, SPFX_VEC3(0, 16, 12), -40, 10); // Along the ground.
  pull_a_mark(&r, SPFX_VEC2(10, -10));
  CHECK_NEAR(world_of(&r, SUN).y, 6, 1e-6);
  rig_end(&r);
}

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

// Looking down, but at a thing as high as the eye: its ground is seen edge on, where a pixel is miles.
TEST(a_thing_as_high_as_the_eye_does_not_leap_along_the_ground) {
  rig r;
  rig_start_with(&r, "eye-level",
                 "\n[entity." SUN "]\nname = \"Sun\"\nlight.kind = \"sun\"\n"
                 "transform.position = [0.0, 3.7, -10.0]\n"
                 "\n[entity." FOX "]\nname = \"Tower\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
                 "transform.position = [3.0, 0.0, -2.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -22};
  float eye = ses_lens_edit(r.ses).position.y;
  spfx_vec2 at = seen(&r, world_of(&r, SUN));
  press(&r, at.x, at.y);
  for (int i = 5; i <= 20; i++) {
    move(&r, at.x, at.y + (float)i);
    spfx_vec3 now = world_of(&r, SUN);
    CHECK_NEAR(seen(&r, now).y, at.y + (float)i, 0.3);
    CHECK_NEAR(now.z, -10, 2);
  }
  CHECK(ses_view_cancel(r.ses));
  // A tall thing is taken near its top, at the height of the eye. Its foot is well below, so it stays on the
  // ground.
  ses_body body;
  ses_lens lens = ses_lens_edit(r.ses);
  CHECK(ses_body_of(r.ses, r.ses->edit, ses_entity(r.ses, item_of(FOX)), &lens, &body));
  float top = body.centre.y + body.half[1].y;
  select_only(&r, FOX);
  spfx_property p;
  CHECK(property_of(&r, "transform.scale", &p));
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(1, (eye + 0.03f) / top, 1), SES_EDIT_DONE));
  at = seen(&r, SPFX_VEC3(3, eye - 0.05f, -2 + body.half[2].z));
  CHECK_STR(under_pointer(&r, at.x, at.y), "Tower");
  spfx_vec2 foot = seen(&r, SPFX_VEC3(3, 0, -2));
  press(&r, at.x, at.y);
  for (int i = 3; i <= 40; i++) {
    move(&r, at.x + (float)i, at.y + (float)i);
    spfx_vec3 now = world_of(&r, FOX);
    CHECK_NEAR(now.y, 0, 1e-6);
    spfx_vec2 pixel = seen(&r, now); // The foot goes as far on the screen as the pointer does.
    CHECK_NEAR(pixel.x, foot.x + (float)i, 0.3);
    CHECK_NEAR(pixel.y, foot.y + (float)i, 0.3);
  }
  release(&r, at.x + 40, at.y + 40);
  rig_end(&r);
}

// Drags from a place on a thing in small steps and checks that the place stays under the pointer, and so that
// each step moves the thing by as much as the pointer went.
static void follows(rig *r, const char *object, spfx_vec3 grabbed, spfx_vec2 from, spfx_vec2 by) {
  spfx_vec3 start = world_of(r, object);
  press(r, from.x, from.y);
  for (int i = 1; i <= 40; i++) {
    spfx_vec2 to = spfx_vec2_add(from, spfx_vec2_scale(by, (float)i));
    move(r, to.x, to.y);
    spfx_vec3 moved = spfx_vec3_sub(world_of(r, object), start);
    spfx_vec2 now = seen(r, spfx_vec3_add(grabbed, moved));
    if (i * spfx_vec2_length(by) <= 4) now = to; // Not yet a drag.
    CHECK_NEAR(now.x, to.x, 0.3);
    CHECK_NEAR(now.y, to.y, 0.3);
  }
  CHECK_FRESH(r, "a drag in progress");
  CHECK(ses_view_cancel(r->ses));
}

TEST(a_child_of_a_crooked_parent_follows_in_every_view) {
  rig r;
  rig_start_with(&r, "crooked",
                 "\n[entity." TREES "]\nname = \"Trees\"\ntransform.position = [1.0, 0.5, -0.5]\n"
                 "transform.rotation = [10.0, 35.0, 25.0]\ntransform.scale = [2.5, 0.5, 1.5]\n"
                 "\n[entity." OAK "]\nname = \"Oak\"\nparent = \"" TREES "\"\n"
                 "transform.position = [0.5, 0.0, 0.0]\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n");
  ses_view_show_axes(r.ses, true);
  for (int view = 0; view < 3; view++) { // Flat, along the ground, and on the plane of the screen.
    ses_view_set_mode(r.ses, view ? SES_VIEW_3D : SES_VIEW_2D);
    if (view)
      r.ses->view.pose =
          (ses_pose){.zoom = 1, .distance = 10, .pitch = view == 1 ? -40.0f : -8.0f, .yaw = 20};
    else
      r.ses->view.pose = (ses_pose){.zoom = 3, .distance = 10};
    ses_select_none(r.ses);
    ses_body body;
    ses_lens lens = ses_lens_edit(r.ses);
    CHECK(ses_body_of(r.ses, r.ses->edit, ses_entity(r.ses, item_of(OAK)), &lens, &body));
    spfx_vec2 at = seen(&r, body.centre);
    spfx_vec3 grabbed;
    CHECK(ses_pick(r.ses, at, &grabbed).id != 0);
    follows(&r, OAK, grabbed, at, SPFX_VEC2(2, 1));
    // And by each handle that points anywhere.
    select_only(&r, OAK);
    spfx_vec2 origin, ends[3];
    CHECK(ses_view_axes(r.ses, &origin, ends));
    for (int k = 0; k < (view ? 3 : 2); k++) {
      spfx_vec2 along = spfx_vec2_sub(ends[k], origin);
      float length = spfx_vec2_length(along);
      if (length < 30) continue;
      spfx_vec2 grab = spfx_vec2_add(origin, spfx_vec2_scale(along, 0.8f));
      CHECK_INT(move(&r, grab.x, grab.y), SES_GRAB_AXIS_X + k);
      spfx_vec3 axis = SPFX_VEC3(k == 0, k == 1, k == 2), place = world_of(&r, OAK);
      // The place on the handle's line that is seen under the pointer.
      float lo = 0, hi = 4;
      for (int n = 0; n < 40; n++) {
        float mid = (lo + hi) / 2;
        spfx_vec2 there = seen(&r, spfx_vec3_add(place, spfx_vec3_scale(axis, mid)));
        if (spfx_vec2_length(spfx_vec2_sub(there, origin)) < spfx_vec2_length(spfx_vec2_sub(grab, origin)))
          lo = mid;
        else
          hi = mid;
      }
      follows(&r, OAK, spfx_vec3_add(place, spfx_vec3_scale(axis, lo)), grab,
              spfx_vec2_scale(along, 1 / length));
    }
  }
  rig_end(&r);
}

// A long thing can be taken far ahead while its own place lies behind the eye. No ground drag starts there.
TEST(a_thing_whose_place_is_behind_the_eye_does_not_jump) {
  rig r;
  rig_start_with(&r, "place-behind",
                 "\n[entity." FOX "]\nname = \"Wall\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
                 "transform.position = [3.0, 0.0, 20.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -22};
  ses_body body;
  ses_lens lens = ses_lens_edit(r.ses);
  CHECK(ses_body_of(r.ses, r.ses->edit, ses_entity(r.ses, item_of(FOX)), &lens, &body));
  float eye = lens.position.y, top = body.centre.y + body.half[1].y;
  select_only(&r, FOX);
  spfx_property p;
  CHECK(property_of(&r, "transform.scale", &p));
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(1, (eye + 0.03f) / top, 80 / body.half[2].z), SES_EDIT_DONE));
  spfx_vec3 grabbed = {body.centre.x - body.half[0].x, eye - 0.05f, -10};
  spfx_vec2 at = seen(&r, grabbed);
  CHECK_STR(under_pointer(&r, at.x, at.y), "Wall");
  CHECK(ses_pick(r.ses, at, &grabbed).id != 0);
  follows(&r, FOX, grabbed, at, SPFX_VEC2(0, 1));
  rig_end(&r);
}

// ---- Far from the origin, and on a fine grid ----

TEST(a_new_thing_lands_on_a_fine_grid) {
  rig r;
  rig_start(&r, "fine-grid");
  static const float steps[] = {0.0625f, 0.03125f};
  for (int i = 0; i < 2; i++) {
    ses_view_set_snap(r.ses, steps[i]);
    CHECK(ses_create(r.ses, "sprite", (ses_item){0}, &SPFX_VEC2(406, 290)));
    ses_item made;
    CHECK_INT(ses_selection(r.ses, &made, 1), 1);
    spfx_vec3 at = spfx_world_position(r.ses->edit, made.entity);
    CHECK(at.x == roundf(6 / UNIT / steps[i]) * steps[i]);
    CHECK(at.y == roundf(10 / UNIT / steps[i]) * steps[i]);
    // Below a turned and larger parent it is the same place of the world.
    CHECK(ses_create(r.ses, "sprite", item_of(TREES), &SPFX_VEC2(406, 290)));
    CHECK_INT(ses_selection(r.ses, &made, 1), 1);
    spfx_vec3 child = spfx_world_position(r.ses->edit, made.entity);
    CHECK_VEC3(child, at.x, at.y, 0, 1e-5);
  }
  rig_end(&r);
}

TEST(a_new_thing_lands_under_the_pointer_in_a_large_parent_and_far_away) {
  rig r;
  rig_start_with(&r, "drop-far",
                 "\n[entity." TREES "]\nname = \"Huge\"\ntransform.scale = [1000.0, 1000.0, 1000.0]\n");
  ses_item made;
  CHECK(ses_create(r.ses, "empty", item_of(TREES), &SPFX_VEC2(413, 283)));
  CHECK_INT(ses_selection(r.ses, &made, 1), 1);
  spfx_vec2 pixel = seen(&r, spfx_world_position(r.ses->edit, made.entity));
  CHECK_NEAR(pixel.x, 413, 0.2);
  CHECK_NEAR(pixel.y, 283, 0.2);
  // In 3D, how fine a pixel is goes by where the thing lands, not by where the origin happens to be.
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(3000, 5, 0.0123f), -30, 90);
  CHECK(ses_create(r.ses, "empty", (ses_item){0}, &SPFX_VEC2(413, 383)));
  CHECK_INT(ses_selection(r.ses, &made, 1), 1);
  pixel = seen(&r, spfx_world_position(r.ses->edit, made.entity));
  CHECK_NEAR(pixel.x, 413, 0.2);
  CHECK_NEAR(pixel.y, 383, 0.2);
  rig_end(&r);
}

TEST(a_thing_far_out_keeps_its_place_in_another_parent) {
  rig r;
  rig_start_with(&r, "move-far",
                 "\n[entity." FOX "]\nname = \"Fox\"\ntransform.position = [500.0, 0.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Elm\"\ntransform.position = [5000.0, -5000.0, 0.0]\n"
                 "\n[entity." TREES "]\nname = \"Near\"\ntransform.position = [0.045, 0.0, 0.0]\n"
                 "\n[entity." OAK "]\nname = \"Further\"\ntransform.position = [0.4, 0.4, 0.0]\n");
  CHECK(ses_move_item(r.ses, item_of(FOX), item_of(TREES), (ses_item){0}));
  CHECK_VEC3(world_of(&r, FOX), 500, 0, 0, 1e-3);
  CHECK(ses_move_item(r.ses, item_of(ELM), item_of(OAK), (ses_item){0}));
  CHECK_VEC3(world_of(&r, ELM), 5000, -5000, 0, 1e-3);
  CHECK(ses_move_item(r.ses, item_of(ELM), (ses_item){0}, (ses_item){0}));
  CHECK_VEC3(world_of(&r, ELM), 5000, -5000, 0, 2e-3);
  rig_end(&r);
}
