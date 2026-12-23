// Pixels to places and back.
#include "support.h"

#include <spfx/camera.h>
#include <spfx/math.h>

// The first scene's camera sees 4 metres in height, in 320 by 200 pixels, from z = 10.
TEST(pixels_and_places_match) {
  play p;
  play_open(&p);
  spfx_vec3 at = {0};
  CHECK(spfx_view_to_world(p.app, NULL, SPFX_VEC2(160, 100), 0, &at));
  CHECK_NEAR(at.x, 0, 1e-5);
  CHECK_NEAR(at.y, 0, 1e-5);
  CHECK(spfx_view_to_world(p.app, NULL, SPFX_VEC2(320, 0), 2, &at));
  CHECK_NEAR(at.x, 3.2, 1e-5);
  CHECK_NEAR(at.y, 2, 1e-5);
  CHECK_NEAR(at.z, 2, 0);
  spfx_vec2 pixel = {0};
  CHECK(spfx_view_to_pixel(p.app, NULL, at, &pixel));
  CHECK_NEAR(pixel.x, 320, 1e-3);
  CHECK_NEAR(pixel.y, 0, 1e-3);
  // To a flat camera, depth makes no difference, even behind it.
  CHECK(spfx_view_to_world(p.app, NULL, SPFX_VEC2(160, 100), 50, &at));
  CHECK_NEAR(at.z, 50, 0);
  CHECK(spfx_view_to_pixel(p.app, NULL, at, &pixel));
  CHECK_NEAR(pixel.x, 160, 1e-3);
  play_close(&p);
}

TEST(a_view_in_a_corner_counts_from_there) {
  play p;
  play_open(&p);
  spfx_view_desc view = {.rect = {100, 50, 160, 100}};
  spfx_vec3 at = {0}, origin = {0}, direction = {0};
  CHECK(spfx_view_to_world(p.app, &view, SPFX_VEC2(180, 100), 0, &at));
  CHECK_NEAR(at.x, 0, 1e-5);
  CHECK_NEAR(at.y, 0, 1e-5);
  spfx_vec2 pixel = {0};
  CHECK(spfx_view_to_pixel(p.app, &view, SPFX_VEC3(0, 2, 0), &pixel));
  CHECK_NEAR(pixel.x, 180, 1e-3);
  CHECK_NEAR(pixel.y, 50, 1e-3);
  CHECK(spfx_view_ray(p.app, &view, SPFX_VEC2(180, 100), &origin, &direction));
  CHECK_NEAR(direction.z, -1, 1e-6);
  view.rect.w = -5;
  CHECK(!spfx_view_ray(p.app, &view, SPFX_VEC2(180, 100), &origin, &direction));
  play_close(&p);
}

TEST(a_deep_camera_misses_what_is_behind_it) {
  play p;
  play_open(&p);
  spfx_world *w = spfx_app_world(p.app);
  spfx_entity e = spfx_spawn(w, &(spfx_spawn_desc){.name = "Eye", .position = {0, 0, 5}});
  spfx_camera_add(
      w, e,
      &(spfx_camera){
          .projection = SPFX_PROJECTION_PERSPECTIVE, .fov = 90, .near_plane = 0.1f, .far_plane = 100});
  spfx_view_desc view = {.camera = e};
  spfx_vec3 at = {0};
  spfx_vec2 pixel = {0};
  CHECK(spfx_view_to_world(p.app, &view, SPFX_VEC2(160, 0), 0, &at));
  CHECK_NEAR(at.y, 5, 1e-3); // 45 degrees up, 5 metres away.
  CHECK(!spfx_view_to_world(p.app, &view, SPFX_VEC2(160, 0), 9, &at));
  CHECK(!spfx_view_to_pixel(p.app, &view, SPFX_VEC3(0, 0, 9), &pixel));
  CHECK(spfx_view_to_pixel(p.app, &view, SPFX_VEC3(0, 5, 0), &pixel));
  CHECK_NEAR(pixel.y, 0, 1e-2);
  play_close(&p);
}

TEST(without_a_camera_there_are_no_places) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.scene = "scenes/second.scene";
  play_start(&p, &desc);
  spfx_vec3 a = {0}, b = {0};
  spfx_vec2 pixel;
  CHECK(!spfx_view_ray(p.app, NULL, SPFX_VEC2(0, 0), &a, &b));
  CHECK(!spfx_view_to_world(p.app, NULL, SPFX_VEC2(0, 0), 0, &a));
  CHECK(!spfx_view_to_pixel(p.app, NULL, a, &pixel));
  play_close(&p);
}

TEST(a_headless_app_has_no_window_ui_or_pictures) {
  play p;
  play_open(&p);
  CHECK_INT(spfx_get_window(p.app).pixel_width, 0);
  spfx_set_title(p.app, "x");
  spfx_set_fullscreen(p.app, true);
  spfx_set_title_bar(p.app, (spfx_color){0}, true);
  CHECK(!spfx_app_ui(p.app));
  play_expect(&p, "app.no-ui");
  CHECK_INT(spfx_app_ui_screen(p.app, &(spfx_ui_surface_desc){0}).id, 0);
  play_expect(&p, "app.no-ui");
  spfx_render_view(p.app, &(spfx_view_desc){0});
  spfx_app_update(p.app, 0.02);
  CHECK_INT(spfx_render_get_stats(p.app).draws, 0);
  play_close(&p);
}
