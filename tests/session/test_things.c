// Where everything in the view is, for panels that must not cover it.
#include "support.h"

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
