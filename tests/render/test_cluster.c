#include "test.h"

#include "render/render.h"

#include <stdlib.h>

#define WIDTH   1280u
#define HEIGHT  720u
#define CELLS   (RND_CLUSTERS_X * RND_CLUSTERS_Y * RND_CLUSTERS_Z)
#define INDICES (CELLS * RND_MAX_LIGHTS_PER_CLUSTER)
#define CANARY  (-7.0f)

typedef struct result {
  float cells[CELLS + 1][4];
  float indices[INDICES + 1];
  uint32_t written, dropped;
} result;

static float random_between(uint32_t *state, float lo, float hi) {
  *state = *state * 1664525u + 1013904223u;
  return lo + (hi - lo) * (float)(*state >> 8) / (float)(1u << 24);
}

static rnd_gpu_light light_at(spfx_vec3 position, float range) {
  return (rnd_gpu_light){.position = {position.x, position.y, position.z}, .range = range, .kind = 2};
}

// Builds into a freshly poisoned result and checks what must hold for any input: cells follow each other
// inside the capacity, numbers name real lights, and nothing is written past the end.
static result *build(const rnd_cluster_grid *grid, const rnd_gpu_light *lights, uint32_t count,
                     uint32_t capacity, uint32_t first_index) {
  result *r = malloc(sizeof *r);
  for (uint32_t i = 0; i <= CELLS; i++)
    for (int c = 0; c < 4; c++) r->cells[i][c] = CANARY;
  for (uint32_t i = 0; i <= INDICES; i++) r->indices[i] = CANARY;
  r->written =
      rnd_cluster_build(grid, lights, count, r->cells, r->indices, capacity, first_index, &r->dropped);

  uint32_t slices = grid->flat || grid->slices < 1 ? 1 : BAS_MIN(grid->slices, RND_CLUSTERS_Z);
  uint32_t cells = RND_CLUSTERS_X * RND_CLUSTERS_Y * slices, at = 0;
  int wrong = r->written > capacity;
  for (uint32_t i = 0; i < cells; i++) {
    wrong += r->cells[i][0] != (float)(first_index + at);
    wrong += r->cells[i][1] < 0 || r->cells[i][1] > RND_MAX_LIGHTS_PER_CLUSTER;
    wrong += r->cells[i][2] != 0 || r->cells[i][3] != 0;
    at += (uint32_t)r->cells[i][1];
  }
  wrong += at != r->written;
  for (uint32_t i = 0; i < r->written && i < capacity; i++)
    wrong += !(r->indices[i] >= 0 && r->indices[i] < (float)count);
  wrong += r->indices[capacity] != CANARY;
  wrong += r->cells[cells][0] != CANARY;
  CHECK_INT(wrong, 0);
  return r;
}

static bool lists(const result *r, uint32_t first_index, uint32_t cell, uint32_t light) {
  uint32_t first = (uint32_t)r->cells[cell][0] - first_index, count = (uint32_t)r->cells[cell][1];
  for (uint32_t i = first; i < first + count; i++)
    if (r->indices[i] == (float)light) return true;
  return false;
}

// The cell spfx.slang looks in for a world point, computed the way the shader does it.
static uint32_t shader_cell(const rnd_cluster_grid *grid, const rnd_matrices *m, bool flat, spfx_vec3 p,
                            spfx_vec2 pixel) {
  float x_at = spfx_clamp(pixel.x / (float)WIDTH, 0, 1), y_at = spfx_clamp(pixel.y / (float)HEIGHT, 0, 1);
  uint32_t x = BAS_MIN((uint32_t)(x_at * 16.0f), 15u), y = BAS_MIN((uint32_t)(y_at * 9.0f), 8u);
  if (flat) return x + 16 * y;
  float scale, bias;
  rnd_cluster_slices(grid, &scale, &bias);
  float depth = -(m->view.m[2] * p.x + m->view.m[6] * p.y + m->view.m[10] * p.z + m->view.m[14]);
  depth = spfx_max(depth, 1e-4f);
  float slice = spfx_clamp(logf(depth) * scale + bias, 0, (float)grid->slices - 1.0f);
  return x + 16 * (y + 9 * (uint32_t)slice);
}

// Takes points all over the view and checks every light that reaches one is in its cell.
static void check_against_brute_force(const rnd_camera *camera, const rnd_gpu_light *lights, uint32_t count,
                                      uint32_t seed) {
  rnd_matrices m;
  rnd_cluster_grid grid;
  rnd_camera_build(camera, WIDTH, HEIGHT, &m);
  rnd_cluster_grid_make(camera, WIDTH, HEIGHT, false, &grid);
  result *r = build(&grid, lights, count, INDICES, 0);
  int missing = 0, reached = 0;
  for (int i = 0; i < 40000; i++) {
    spfx_vec2 pixel = {random_between(&seed, 0, WIDTH), random_between(&seed, 0, HEIGHT)};
    spfx_vec3 origin, direction;
    rnd_camera_ray(&m, WIDTH, HEIGHT, pixel, &origin, &direction);
    // Depth along the view axis, crowded towards the camera where slices are thin.
    float t = random_between(&seed, 0, 1);
    float depth = grid.near_plane * powf(grid.far_plane / grid.near_plane, t);
    float ahead = -spfx_mat4_transform_vector(&m.view, direction).z;
    spfx_vec3 p = spfx_vec3_add(origin, spfx_vec3_scale(direction, (depth - grid.near_plane) / ahead));
    uint32_t cell = shader_cell(&grid, &m, false, p, pixel);
    if ((uint32_t)r->cells[cell][1] == RND_MAX_LIGHTS_PER_CLUSTER) continue;
    for (uint32_t l = 0; l < count; l++) {
      spfx_vec3 at = {lights[l].position[0], lights[l].position[1], lights[l].position[2]};
      if (spfx_vec3_distance(p, at) >= lights[l].range) continue;
      reached++;
      missing += !lists(r, 0, cell, l);
    }
  }
  CHECK(reached > 100); // The sampling found something to check.
  CHECK_INT(missing, 0);
  free(r);
}

// Lights in front, behind, around and touching the camera.
static uint32_t scatter(const rnd_camera *camera, rnd_gpu_light *lights, uint32_t count, float spread,
                        float range, uint32_t seed) {
  const spfx_mat4 *w = &camera->world_from_camera;
  for (uint32_t i = 0; i < count; i++) {
    spfx_vec3 p = {random_between(&seed, -spread, spread), random_between(&seed, -spread, spread),
                   random_between(&seed, -2 * spread, spread / 2)};
    lights[i] = light_at(spfx_mat4_transform_point(w, p), random_between(&seed, range / 4, range));
  }
  // Around the camera, just behind it reaching forward, and far behind.
  lights[0] = light_at(spfx_mat4_transform_point(w, SPFX_VEC3(0, 0, 0)), 3);
  lights[1] = light_at(spfx_mat4_transform_point(w, SPFX_VEC3(0.2f, 0, 1)), 2.5f);
  lights[2] = light_at(spfx_mat4_transform_point(w, SPFX_VEC3(0, 0, 40)), 5);
  return count;
}

static rnd_camera test_camera(bool orthographic) {
  return (rnd_camera){
      .world_from_camera = spfx_mat4_from_trs(
          SPFX_VEC3(12, -3, 8), spfx_quat_from_euler(SPFX_VEC3(-20, 35, 10)), SPFX_VEC3(1, 1, 1)),
      .near_plane = 0.3f,
      .far_plane = 60,
      .ortho_height = 14,
      .orthographic = orthographic,
  };
}

TEST(cluster_matches_brute_force_in_perspective) {
  rnd_camera camera = test_camera(false);
  rnd_gpu_light lights[32];
  for (uint32_t seed = 1; seed <= 4; seed++) {
    scatter(&camera, lights, 32, 15, 12, seed);
    check_against_brute_force(&camera, lights, 32, seed * 31);
  }
}

TEST(cluster_matches_brute_force_orthographic) {
  rnd_camera camera = test_camera(true);
  rnd_gpu_light lights[32];
  for (uint32_t seed = 1; seed <= 4; seed++) {
    scatter(&camera, lights, 32, 15, 12, seed);
    check_against_brute_force(&camera, lights, 32, seed * 37);
  }
}

TEST(cluster_matches_brute_force_with_every_light) {
  rnd_camera camera = test_camera(false);
  rnd_gpu_light *lights = malloc(sizeof *lights * RND_MAX_LIGHTS);
  scatter(&camera, lights, RND_MAX_LIGHTS, 25, 5, 99);
  check_against_brute_force(&camera, lights, RND_MAX_LIGHTS, 123);
  free(lights);
}

TEST(cluster_matches_brute_force_on_layers) {
  rnd_camera camera = test_camera(false);
  rnd_matrices m;
  rnd_cluster_grid grid;
  rnd_camera_build(&camera, WIDTH, HEIGHT, &m);
  rnd_cluster_grid_make(&camera, WIDTH, HEIGHT, true, &grid);
  rnd_gpu_light lights[32];
  uint32_t seed = 17;
  for (int i = 0; i < 32; i++)
    lights[i] = light_at(SPFX_VEC3(12 + random_between(&seed, -12, 12), -3 + random_between(&seed, -8, 8),
                                   random_between(&seed, -500, 500)),
                         random_between(&seed, 0.5f, 6));
  result *r = build(&grid, lights, 32, INDICES, 0);
  CHECK_INT(r->dropped, 0);
  int missing = 0, reached = 0;
  for (int i = 0; i < 40000; i++) {
    spfx_vec3 p = {12 + random_between(&seed, -12, 12), -3 + random_between(&seed, -8, 8),
                   random_between(&seed, -100, 100)};
    spfx_vec3 clip = spfx_mat4_transform_point(&m.view_proj_2d, p);
    if (fabsf(clip.x) > 1 || fabsf(clip.y) > 1) continue;
    spfx_vec2 pixel = {(clip.x * 0.5f + 0.5f) * WIDTH, (0.5f - clip.y * 0.5f) * HEIGHT};
    uint32_t cell = shader_cell(&grid, &m, true, p, pixel);
    for (uint32_t l = 0; l < 32; l++) {
      spfx_vec2 away = {p.x - lights[l].position[0], p.y - lights[l].position[1]};
      if (spfx_vec2_length(away) >= lights[l].range) continue;
      reached++;
      missing += !lists(r, 0, cell, l);
    }
  }
  CHECK(reached > 100);
  CHECK_INT(missing, 0);
  free(r);
}

static uint32_t cells_listing(const result *r, uint32_t cells, uint32_t light) {
  uint32_t n = 0;
  for (uint32_t i = 0; i < cells; i++) n += lists(r, 0, i, light);
  return n;
}

TEST(cluster_leaves_out_what_cannot_be_reached) {
  rnd_camera camera = {.near_plane = 0.5f, .far_plane = 50};
  rnd_cluster_grid grid;
  rnd_cluster_grid_make(&camera, WIDTH, HEIGHT, false, &grid);
  rnd_gpu_light lights[] = {light_at(SPFX_VEC3(0, 0, 5), 4),       // Wholly behind the camera.
                            light_at(SPFX_VEC3(0, 0, 1), 1.6f),    // Behind, reaching past the near plane.
                            light_at(SPFX_VEC3(0, 0, -10), 0.2f),  // Small, straight ahead.
                            light_at(SPFX_VEC3(0, 0, -200), 10),   // Beyond the far plane.
                            light_at(SPFX_VEC3(500, 0, -10), 1),   // Far to the side.
                            light_at(SPFX_VEC3(0, 0, -10), 1000)}; // Around everything.
  result *r = build(&grid, lights, BAS_COUNT(lights), INDICES, 0);
  CHECK_INT(cells_listing(r, CELLS, 0), 0);
  CHECK(cells_listing(r, CELLS, 1) > 0);
  CHECK(cells_listing(r, CELLS, 2) > 0 && cells_listing(r, CELLS, 2) < 64);
  CHECK_INT(cells_listing(r, CELLS, 3), 0);
  CHECK_INT(cells_listing(r, CELLS, 4), 0);
  CHECK_INT(cells_listing(r, CELLS, 5), CELLS);
  CHECK_INT(r->dropped, 0);
  free(r);
}

TEST(cluster_counts_what_does_not_fit_in_a_cell) {
  rnd_cluster_grid grid;
  rnd_cluster_grid_make(&(rnd_camera){0}, WIDTH, HEIGHT, true, &grid);
  rnd_gpu_light *lights = malloc(sizeof *lights * 300);
  for (int i = 0; i < 300; i++) lights[i] = light_at(SPFX_VEC3(0, 0, 0), 1000);
  uint32_t cells = RND_CLUSTERS_X * RND_CLUSTERS_Y;

  result *r = build(&grid, lights, 40, INDICES, 500);
  CHECK_INT(r->written, cells * RND_MAX_LIGHTS_PER_CLUSTER);
  CHECK_INT(r->dropped, 8);
  CHECK(lists(r, 500, 0, 31) && !lists(r, 500, 0, 32)); // The first ones stay.
  free(r);

  // More than a view may hold: the rest are counted too.
  r = build(&grid, lights, 300, INDICES, 0);
  CHECK_INT(r->dropped, 300 - RND_MAX_LIGHTS_PER_CLUSTER);
  free(r);
  free(lights);
}

TEST(cluster_never_writes_past_the_capacity) {
  rnd_cluster_grid grid;
  rnd_cluster_grid_make(&(rnd_camera){0}, WIDTH, HEIGHT, false, &grid);
  rnd_gpu_light lights[3];
  for (int i = 0; i < 3; i++) lights[i] = light_at(SPFX_VEC3(0, 0, -5), 5000);
  static const uint32_t capacities[] = {0, 1, 2, 100, CELLS * 3 - 1};
  for (int c = 0; c < BAS_COUNT(capacities); c++) {
    result *r = build(&grid, lights, 3, capacities[c], 0);
    CHECK_INT(r->written, capacities[c]);
    CHECK(r->dropped >= 1 && r->dropped <= 3);
    free(r);
  }
}

TEST(cluster_survives_senseless_lights_and_grids) {
  rnd_cluster_grid good;
  rnd_cluster_grid_make(&(rnd_camera){0}, WIDTH, HEIGHT, false, &good);
  rnd_gpu_light lights[] = {light_at(SPFX_VEC3(NAN, 0, -5), 5),   light_at(SPFX_VEC3(0, INFINITY, -5), 5),
                            light_at(SPFX_VEC3(0, 0, -5), NAN),   light_at(SPFX_VEC3(0, 0, -5), INFINITY),
                            light_at(SPFX_VEC3(0, 0, -5), -3),    light_at(SPFX_VEC3(0, 0, -5), 0),
                            light_at(SPFX_VEC3(1e38f, 0, -5), 5), light_at(SPFX_VEC3(0, 0, -5), 1e38f)};
  result *r = build(&good, lights, BAS_COUNT(lights), INDICES, 0);
  for (uint32_t i = 0; i < 7; i++) CHECK_INT(cells_listing(r, CELLS, i), 0);
  free(r);

  rnd_gpu_light one = light_at(SPFX_VEC3(0, 0, -5), 3);
  rnd_cluster_grid broken[10];
  for (int i = 0; i < BAS_COUNT(broken); i++) broken[i] = good;
  broken[0].proj_x = 0;
  broken[1].proj_y = NAN;
  broken[2].proj_x = INFINITY;
  broken[3].near_plane = 10, broken[3].far_plane = 1; // Near beyond far.
  broken[4].near_plane = 0;
  broken[5].near_plane = NAN;
  broken[6].far_plane = INFINITY;
  for (int i = 0; i < 16; i++) broken[7].view.m[i] = NAN;
  for (int i = 0; i < 7; i++) {
    r = build(&broken[i], &one, 1, INDICES, 0);
    CHECK_INT(r->written, 0);
    float scale = 0, bias = 0;
    rnd_cluster_slices(&broken[i], &scale, &bias);
    CHECK(isfinite(scale) && isfinite(bias));
    free(r);
  }
  r = build(&broken[7], &one, 1, INDICES, 0);
  CHECK_INT(r->written, 0);
  free(r);
  broken[8].slices = 0;
  broken[9].slices = 1000;
  for (int i = 8; i < 10; i++) {
    r = build(&broken[i], &one, 1, INDICES, 0);
    CHECK(r->written > 0);
    free(r);
  }
  r = build(&good, NULL, 0, INDICES, 0);
  CHECK_INT(r->written, 0);
  CHECK_INT(r->dropped, 0);
  free(r);
}
