#include "test.h"

#include "render/render.h"

#define WIDTH  1280u
#define HEIGHT 720u

static spfx_mat4 placed(spfx_vec3 position, spfx_vec3 euler) {
  return spfx_mat4_from_trs(position, spfx_quat_from_euler(euler), SPFX_VEC3(1, 1, 1));
}

static float random_between(uint32_t *state, float lo, float hi) {
  *state = *state * 1664525u + 1013904223u;
  return lo + (hi - lo) * (float)(*state >> 8) / (float)(1u << 24);
}

// Normalised device coordinates of a world point.
static spfx_vec3 ndc(const spfx_mat4 *m, spfx_vec3 p) {
  float w = m->m[3] * p.x + m->m[7] * p.y + m->m[11] * p.z + m->m[15];
  spfx_vec3 v = spfx_mat4_transform_point(m, p);
  return spfx_vec3_scale(v, 1.0f / w);
}

static int count_non_finite(const rnd_matrices *m) {
  int bad = 0;
  for (int i = 0; i < 16; i++)
    bad += !isfinite(m->view.m[i]) + !isfinite(m->view_proj.m[i]) + !isfinite(m->view_proj_2d.m[i]) +
           !isfinite(m->inverse_view_proj.m[i]);
  return bad;
}

static void round_trip(const rnd_camera *camera) {
  rnd_matrices m;
  rnd_camera_build(camera, WIDTH, HEIGHT, &m);
  uint32_t state = 5;
  for (int i = 0; i < 500; i++) {
    spfx_vec2 pixel = {random_between(&state, 0, WIDTH), random_between(&state, 0, HEIGHT)};
    spfx_vec3 origin, direction;
    rnd_camera_ray(&m, WIDTH, HEIGHT, pixel, &origin, &direction);
    CHECK_NEAR(spfx_vec3_length(direction), 1, 1e-5);
    // The start is on the near plane, under the pixel.
    CHECK_NEAR(ndc(&m.view_proj, origin).z, 1, 1e-4);
    spfx_vec2 back = {0};
    spfx_vec3 along = spfx_vec3_add(origin, spfx_vec3_scale(direction, random_between(&state, 0.5f, 50)));
    CHECK(rnd_camera_project(&m, WIDTH, HEIGHT, along, &back));
    CHECK_NEAR(back.x, pixel.x, 0.05);
    CHECK_NEAR(back.y, pixel.y, 0.05);
  }
}

TEST(camera_project_and_ray_round_trip) {
  rnd_camera camera = {.world_from_camera = placed(SPFX_VEC3(4, 7, -3), SPFX_VEC3(-25, 130, 15))};
  round_trip(&camera);
  camera.orthographic = true;
  camera.ortho_height = 12;
  round_trip(&camera);
}

static void depth_range(bool orthographic) {
  rnd_camera camera = {.near_plane = 0.5f, .far_plane = 200, .orthographic = orthographic};
  rnd_matrices m;
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  CHECK_NEAR(ndc(&m.view_proj, SPFX_VEC3(0, 0, -0.5f)).z, 1, 1e-5);
  CHECK_NEAR(ndc(&m.view_proj, SPFX_VEC3(0, 0, -200)).z, 0, 1e-5);
  float nearer = ndc(&m.view_proj, SPFX_VEC3(1, 1, -3)).z, farther = ndc(&m.view_proj, SPFX_VEC3(1, 1, -4)).z;
  CHECK(nearer > farther);
  CHECK(nearer < 1 && farther > 0);
}

TEST(camera_depth_is_one_at_near_and_zero_at_far) {
  depth_range(false);
  depth_range(true);
}

TEST(camera_pixels_have_their_origin_at_the_top_left) {
  rnd_matrices m;
  rnd_camera_build(&(rnd_camera){0}, WIDTH, HEIGHT, &m);
  spfx_vec2 centre = {0}, up_right = {0};
  CHECK(rnd_camera_project(&m, WIDTH, HEIGHT, SPFX_VEC3(0, 0, -5), &centre));
  CHECK_NEAR(centre.x, WIDTH / 2.0, 1e-3);
  CHECK_NEAR(centre.y, HEIGHT / 2.0, 1e-3);
  CHECK(rnd_camera_project(&m, WIDTH, HEIGHT, SPFX_VEC3(1, 1, -5), &up_right));
  CHECK(up_right.x > centre.x && up_right.y < centre.y);
  // 60 degrees by default: the top edge is tan(30) metres up at one metre.
  spfx_vec2 top = {0};
  CHECK(rnd_camera_project(&m, WIDTH, HEIGHT, SPFX_VEC3(0, 5 * tanf(30 * SPFX_DEG_TO_RAD), -5), &top));
  CHECK_NEAR(top.y, 0, 1e-2);
}

TEST(camera_project_refuses_points_behind) {
  rnd_matrices m;
  spfx_vec2 pixel = {-1, -1};
  rnd_camera camera = {0};
  for (int orthographic = 0; orthographic < 2; orthographic++) {
    camera.orthographic = orthographic;
    rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
    CHECK(!rnd_camera_project(&m, WIDTH, HEIGHT, SPFX_VEC3(0, 0, 5), &pixel));
    CHECK(!rnd_camera_project(&m, WIDTH, HEIGHT, SPFX_VEC3(NAN, 0, -5), &pixel));
    CHECK_NEAR(pixel.x, -1, 0);
  }
}

TEST(camera_inverse_undoes_the_view_projection) {
  for (int orthographic = 0; orthographic < 2; orthographic++) {
    rnd_camera camera = {.world_from_camera = placed(SPFX_VEC3(-2, 3, 9), SPFX_VEC3(20, -40, 5)),
                         .orthographic = orthographic,
                         .near_plane = 0.25f,
                         .far_plane = 100};
    rnd_matrices m;
    rnd_camera_build(&camera, 800, 600, &m);
    spfx_mat4 product = spfx_mat4_mul(&m.inverse_view_proj, &m.view_proj), one = spfx_mat4_identity();
    for (int i = 0; i < 16; i++) CHECK_NEAR(product.m[i], one.m[i], 2e-3);
  }
}

TEST(camera_2d_view_equals_the_orthographic_view_down_z) {
  rnd_camera camera = {.world_from_camera = placed(SPFX_VEC3(3, -2, 10), SPFX_VEC3(0, 0, 30)),
                       .orthographic = true,
                       .ortho_height = 8};
  rnd_matrices m;
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  uint32_t state = 11;
  for (int i = 0; i < 200; i++) {
    spfx_vec3 p = {random_between(&state, -5, 10), random_between(&state, -8, 4),
                   random_between(&state, -50, 5)};
    spfx_vec3 flat = ndc(&m.view_proj_2d, p), solid = ndc(&m.view_proj, p);
    CHECK_NEAR(flat.x, solid.x, 1e-5);
    CHECK_NEAR(flat.y, solid.y, 1e-5);
    CHECK_NEAR(flat.z, 0.5, 0);
  }
  // Layer z never clips, however far it is.
  CHECK_NEAR(ndc(&m.view_proj_2d, SPFX_VEC3(0, 0, 1e7f)).z, 0.5, 0);
  CHECK_NEAR(ndc(&m.view_proj_2d, SPFX_VEC3(0, 0, -1e7f)).z, 0.5, 0);
}

TEST(camera_2d_view_keeps_position_and_roll_only) {
  // Turned and tipped in perspective: layers still see x and y head on.
  rnd_camera camera = {.world_from_camera = placed(SPFX_VEC3(3, 4, 5), SPFX_VEC3(-30, 60, 0))};
  spfx_vec3 up = spfx_quat_rotate(spfx_quat_from_euler(SPFX_VEC3(-30, 60, 0)), SPFX_VEC3(0, 1, 0));
  spfx_vec2 roll = spfx_vec2_normalize(SPFX_VEC2(up.x, up.y));
  CHECK(fabsf(roll.x) > 0.1f);
  rnd_matrices m;
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  spfx_vec3 centre = ndc(&m.view_proj_2d, SPFX_VEC3(3, 4, 0));
  CHECK_NEAR(centre.x, 0, 1e-6);
  CHECK_NEAR(centre.y, 0, 1e-6);
  // 10 metres high by default, measured along the up vector as it lies in the plane.
  spfx_vec3 top = ndc(&m.view_proj_2d, SPFX_VEC3(3 + 5 * roll.x, 4 + 5 * roll.y, 0));
  CHECK_NEAR(top.x, 0, 1e-5);
  CHECK_NEAR(top.y, 1, 1e-5);

  // Looking straight down, the up vector leaves the plane: no roll.
  camera.world_from_camera = placed(SPFX_VEC3(0, 0, 0), SPFX_VEC3(-90, 0, 0));
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  spfx_vec3 above = ndc(&m.view_proj_2d, SPFX_VEC3(0, 5, 0));
  CHECK_NEAR(above.x, 0, 1e-5);
  CHECK_NEAR(above.y, 1, 1e-5);
}

TEST(camera_ignores_scale_and_mirroring) {
  spfx_quat turn = spfx_quat_from_euler(SPFX_VEC3(10, 20, 30));
  rnd_camera plain = {.world_from_camera = spfx_mat4_from_trs(SPFX_VEC3(1, 2, 3), turn, SPFX_VEC3(1, 1, 1))};
  rnd_camera scaled = {.world_from_camera =
                           spfx_mat4_from_trs(SPFX_VEC3(1, 2, 3), turn, SPFX_VEC3(-4, 2, 7))};
  rnd_matrices a, b;
  rnd_camera_build(&plain, WIDTH, HEIGHT, &a);
  rnd_camera_build(&scaled, WIDTH, HEIGHT, &b);
  for (int i = 0; i < 16; i++) CHECK_NEAR(a.view.m[i], b.view.m[i], 1e-5);
}

TEST(camera_survives_senseless_values) {
  static const float bad[] = {NAN, INFINITY, -INFINITY, -1.0f, 0.0f, 1e38f, -1e38f, 1e-40f};
  static const uint32_t sizes[][2] = {{0, 0}, {0, 720}, {1280, 0}, {1, 100000}, {UINT32_MAX, 1}};
  for (int v = 0; v < BAS_COUNT(bad); v++) {
    rnd_camera camera = {
        .fov_y_degrees = bad[v], .ortho_height = bad[v], .near_plane = bad[v], .far_plane = bad[v]};
    for (int i = 0; i < 16; i++) camera.world_from_camera.m[i] = bad[v];
    for (int s = 0; s < BAS_COUNT(sizes); s++) {
      for (int orthographic = 0; orthographic < 2; orthographic++) {
        camera.orthographic = orthographic;
        rnd_matrices m;
        rnd_camera_build(&camera, sizes[s][0], sizes[s][1], &m);
        CHECK_INT(count_non_finite(&m), 0);
        spfx_vec3 origin, direction;
        rnd_camera_ray(&m, sizes[s][0], sizes[s][1], (spfx_vec2){bad[v], bad[v]}, &origin, &direction);
        CHECK(isfinite(origin.x) && isfinite(origin.y) && isfinite(origin.z));
        CHECK_NEAR(spfx_vec3_length(direction), 1, 1e-4);
      }
    }
  }
}

TEST(camera_near_beyond_far_still_has_depth) {
  rnd_camera camera = {.near_plane = 500, .far_plane = 2};
  rnd_matrices m;
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  CHECK_INT(count_non_finite(&m), 0);
  CHECK_NEAR(ndc(&m.view_proj, SPFX_VEC3(0, 0, -500)).z, 1, 1e-4);
  float deeper = ndc(&m.view_proj, SPFX_VEC3(0, 0, -600)).z;
  CHECK(deeper > 0 && deeper < 1);
}

TEST(camera_cluster_grid_matches_the_matrices) {
  rnd_camera camera = {.world_from_camera = placed(SPFX_VEC3(1, 2, 3), SPFX_VEC3(5, 50, 20)),
                       .far_plane = 80};
  rnd_matrices m;
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  rnd_cluster_grid solid, flat;
  rnd_cluster_grid_make(&camera, WIDTH, HEIGHT, false, &solid);
  rnd_cluster_grid_make(&camera, WIDTH, HEIGHT, true, &flat);
  for (int i = 0; i < 16; i++) CHECK_NEAR(solid.view.m[i], m.view.m[i], 0);
  CHECK_INT(solid.slices, RND_CLUSTERS_Z);
  CHECK(!solid.flat && !solid.orthographic);
  CHECK_NEAR(solid.near_plane, 0.1f, 0);
  CHECK_NEAR(solid.far_plane, 80, 0);
  CHECK_INT(flat.slices, 1);
  CHECK(flat.flat && flat.orthographic);
  spfx_vec3 p = {4, -1, -7};
  spfx_vec3 seen = spfx_mat4_transform_point(&flat.view, p), clip = ndc(&m.view_proj_2d, p);
  CHECK_NEAR(seen.x * flat.proj_x, clip.x, 1e-5);
  CHECK_NEAR(seen.y * flat.proj_y, clip.y, 1e-5);
  camera.orthographic = true;
  rnd_cluster_grid_make(&camera, WIDTH, HEIGHT, false, &solid);
  CHECK_INT(solid.slices, 1);
}
