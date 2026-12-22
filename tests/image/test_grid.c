// The editor's grid: where its lines lie, how strong they are, what hides them, and pictures to look at.
#include "render/rnd_internal.h"
#include "rig.h"

static const spfx_quat no_turn = {0, 0, 0, 1};
static const spfx_color white = {1, 1, 1, 1};

static float smooth(float from, float to, float value) {
  float x = spfx_clamp((value - from) / (to - from), 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}

// Shows `pixels` per unit, with the world's origin in the centre of the pixel (x, y) from the lower left.
static rnd_camera flat_camera(const rig *t, float pixels, float x, float y) {
  float w = (float)t->width, h = (float)t->height;
  return (rnd_camera){.world_from_camera = rig_trs(
                          SPFX_VEC3((w * 0.5f - x - 0.5f) / pixels, (h * 0.5f - y - 0.5f) / pixels, 50),
                          no_turn, SPFX_VEC3(1, 1, 1)),
                      .ortho_height = h / pixels,
                      .orthographic = true};
}

static void use_camera(rig *t, const rnd_camera *camera) {
  rnd_environment environment = t->list->environment;
  rnd_list_reset(t->list, camera, &environment);
}

static rnd_environment black_with(spfx_color grid) {
  return (rnd_environment){.clear = {0, 0, 0, 1}, .ambient = {1, 1, 1, 1}, .grid = grid};
}

IMAGE_TEST(flat_grid_draws_every_unit_and_stronger_tens) {
  rnd_environment environment = black_with(white);
  rig_reset(t, 400, 64, &environment);
  rnd_camera camera = flat_camera(t, 32, 8, 5);
  use_camera(t, &camera);
  rig_draw(t);
  int row = 64 - 1 - 5 - 16; // Between two lines.
  CHECK_PIXEL(8, row, 255, 255, 255, 0);
  for (int i = 1; i < 10; i++) CHECK_PIXEL(8 + i * 32, row, 102, 102, 102, 1); // Four tenths.
  CHECK_PIXEL(8 + 320, row, 255, 255, 255, 1);
  CHECK_PIXEL(8 + 31, row, 0, 0, 0, 1); // One pixel wide.
  CHECK_PIXEL(8 + 33, row, 0, 0, 0, 1);
  CHECK_PIXEL(8 + 16, 64 - 1 - 5, 255, 255, 255, 1);
  CHECK_PIXEL(8 + 16, 64 - 1 - 5 - 32, 102, 102, 102, 1);
}

IMAGE_TEST(grid_lines_are_one_point_wide) {
  rnd_environment environment = black_with(white);
  rig_reset(t, 200, 64, &environment);
  rnd_camera camera = flat_camera(t, 64, 8, 5);
  use_camera(t, &camera);
  rig_begin(t, 200, 64);
  rnd_draw(t->renderer, t->list, &(rnd_target){.texture = t->target, .clear = true, .scale = 3});
  rig_end(t);
  int row = 64 - 1 - 5 - 32;
  float ordinary = 0.4f * smooth(8, 24, 64.0f / 3) * 255;
  for (int x = -1; x <= 1; x++) CHECK_PIXEL(8 + 64 + x, row, ordinary, ordinary, ordinary, 1);
  CHECK_PIXEL(8 + 62, row, 0, 0, 0, 1);
  CHECK_PIXEL(8 + 66, row, 0, 0, 0, 1);
}

IMAGE_TEST(narrow_lines_give_way_to_every_tenth) {
  rnd_environment environment = black_with(white);
  rig_reset(t, 200, 80, &environment);
  rnd_camera camera = flat_camera(t, 4, 8, 5);
  use_camera(t, &camera);
  rig_draw(t);
  int row = 80 - 1 - 5 - 22;
  CHECK_PIXEL(8 + 4, row, 0, 0, 0, 1);
  CHECK_PIXEL(8 + 40, row, 102, 102, 102, 1); // Ten units are ordinary now, a hundred strong.
  CHECK_PIXEL(8, row, 255, 255, 255, 1);
}

IMAGE_TEST(zooming_never_makes_a_line_pop) {
  // A hundred small views, each 5 % further out, follow the line x = 10 until every tenth one replaces it.
  rnd_environment environment = black_with(white);
  rig_begin(t, 330, 330);
  float pixels = 100;
  for (int i = 0; i < 100; i++, pixels *= 0.95f) {
    rnd_camera camera = {.world_from_camera = rig_trs(SPFX_VEC3(10, 5.5f, 9), no_turn, SPFX_VEC3(1, 1, 1)),
                         .ortho_height = 33 / pixels,
                         .orthographic = true};
    rnd_list_reset(t->list, &camera, &environment);
    rig_view(t, t->list, i % 10 * 33, i / 10 * 33, 33, 33, i == 0);
  }
  rig_end(t);
  int last = 255;
  for (int i = 0; i < 100; i++) {
    int now = rig_pixel(t, i % 10 * 33 + 16, i / 10 * 33 + 16)[0];
    CHECK(now <= last + 1 && last - now <= 16);
    last = now;
  }
  CHECK_PIXEL(16, 16, 255, 255, 255, 0);
  CHECK_INT(last, 0);
}

IMAGE_TEST(flat_grid_lies_behind_every_layer) {
  rnd_environment environment = black_with((spfx_color){1, 0, 0, 0.5f});
  rig_reset(t, 64, 64, &environment);
  rnd_camera camera = flat_camera(t, 32, 8, 8);
  use_camera(t, &camera);
  rnd_sprite *s = rig_sprite(t, rig_solid(t, 0x00ff00), 0, 0, 1, 1);
  s->gpu.position[0] = s->gpu.position[1] = 0.5f; // One unit, from line to line.
  s->gpu.axis_x[0] = s->gpu.axis_y[1] = 0.25f;
  s->gpu.position[0] = 0;
  s->layer = -100;
  rig_draw(t);
  CHECK_PIXEL(8, 64 - 1 - 24, 0, 255, 0, 0);
  CHECK_PIXEL(8, 64 - 1 - 36, 128, 0, 0, 1); // The colour's own opacity, blended as sRGB values.
}

// Above the world's origin, looking down by `degrees`.
static rnd_camera ground_camera(float height, float degrees) {
  return (rnd_camera){.world_from_camera =
                          rig_trs(SPFX_VEC3(0, height, 0), spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -degrees),
                                  SPFX_VEC3(1, 1, 1)),
                      .fov_y_degrees = 90};
}

// Straight down with 50 pixels a unit on the ground, the origin in the centre of the pixel (200, 200).
static void look_down(rig *t) {
  rnd_camera camera = ground_camera(4, 90);
  camera.world_from_camera.m[12] = camera.world_from_camera.m[14] = -0.01f;
  use_camera(t, &camera);
}

IMAGE_TEST(perspective_grid_lies_on_the_ground) {
  rnd_environment environment = black_with(white);
  rig_reset(t, 400, 400, &environment);
  look_down(t);
  rig_draw(t);
  CHECK_PIXEL(200, 225, 255, 255, 255, 1);
  CHECK_PIXEL(250, 225, 102, 102, 102, 2);
  CHECK_PIXEL(225, 150, 102, 102, 102, 2);
  CHECK_PIXEL(225, 225, 0, 0, 0, 0);

  rnd_camera camera = ground_camera(4, 0); // Level: the upper half is sky.
  use_camera(t, &camera);
  rig_draw(t);
  int above = 0, below = 0, horizon = 0;
  for (int y = 0; y < 400; y++)
    for (int x = 0; x < 400; x++) {
      int value = rig_pixel(t, x, y)[0];
      if (y < 200) above += value > 0;
      if (y >= 200 && y < 202) horizon += value > 2;
      if (y > 260) below += value > 60;
    }
  CHECK_INT(above, 0);
  CHECK_INT(horizon, 0); // Faded out long before the lines crowd.
  CHECK(below > 1000);
}

IMAGE_TEST(things_hide_the_grid_and_a_floor_does_not) {
  rnd_environment environment = black_with(white);
  rig_reset(t, 400, 400, &environment);
  look_down(t);
  rig_model quad = rig_quad(t);
  spfx_quat lying = spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -90);
  rnd_material gray =
      rnd_material_create(t->renderer, &(rnd_material_desc){.base_color = SPFX_RGB(0x404040)});
  // Half a floor in the ground plane, a plate above the ground and one below it.
  spfx_mat4 floor = rig_trs(SPFX_VEC3(-10, 0, 0), lying, SPFX_VEC3(10, 10, 1));
  spfx_mat4 plate = rig_trs(SPFX_VEC3(1, 0.5f, 0), lying, SPFX_VEC3(0.5f, 0.5f, 1));
  spfx_mat4 cellar = rig_trs(SPFX_VEC3(3, -1, 0), lying, SPFX_VEC3(1.5f, 1.5f, 1));
  rig_mesh(t, &quad, &floor)->material = gray;
  rig_mesh(t, &quad, &plate)->material = gray;
  rig_mesh(t, &quad, &cellar)->material = gray;
  rig_draw(t);
  CHECK_PIXEL(175, 225, 64, 64, 64, 1);
  // Four tenths of the way from the floor to white in sRGB values, as it would be over a background.
  CHECK_PIXEL(150, 225, 140, 140, 140, 2);
  CHECK_PIXEL(250, 240, 102, 102, 102, 2); // Past the plate, over the background: the same strength.
  CHECK_PIXEL(250, 210, 64, 64, 64, 1);
  CHECK_PIXEL(350, 210, 140, 140, 140, 2);
  rnd_material_destroy(t->renderer, gray);
}

// ---- Pictures for a person ----

static void furnish(rig *t, const rig_model *quad, const rnd_material *gray) {
  spfx_quat lying = spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -90),
            turned = spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 30);
  spfx_mat4 m = rig_trs(SPFX_VEC3(-4, 0, -4), lying, SPFX_VEC3(2, 2, 1));
  rig_mesh(t, quad, &m)->material = *gray;
  m = rig_trs(SPFX_VEC3(2, 1, -3), turned, SPFX_VEC3(1.5f, 1, 1));
  rig_mesh(t, quad, &m)->material = *gray;
}

static void save(rig *t, const char *what) {
  char name[96];
  snprintf(name, sizeof(name), "grid_%s_%s", what, t->backend);
  rig_save(name, &t->pictures[t->picture_count - 1]);
}

IMAGE_TEST(grid_pictures) {
  rnd_environment environment = {
      .clear = SPFX_RGB(0x1b1d22), .ambient = {0.8f, 0.8f, 0.8f, 1}, .grid = {1, 1, 1, 0.22f}};
  rig_model quad = rig_quad(t);
  rnd_material gray = rnd_material_create(
      t->renderer, &(rnd_material_desc){.base_color = SPFX_RGB(0x4a6fa5), .double_sided = true});
  const float heights[6] = {5.3f, 11, 27, 60, 143, 700};
  rig_begin(t, 1200, 800);
  for (int i = 0; i < 6; i++) {
    rnd_camera camera = {.world_from_camera =
                             rig_trs(SPFX_VEC3(1.37f, 0.61f, 9), no_turn, SPFX_VEC3(1, 1, 1)),
                         .ortho_height = heights[i],
                         .orthographic = true};
    rnd_list_reset(t->list, &camera, &environment);
    rig_view(t, t->list, i % 3 * 400, i / 3 * 400, 398, 398, i == 0);
  }
  rig_end(t);
  save(t, "flat");
  const float eyes[4][2] = {{1.7f, 8}, {6, 25}, {40, 35}, {300, 50}};
  rig_begin(t, 1400, 1000);
  for (int i = 0; i < 4; i++) {
    rnd_camera camera = ground_camera(eyes[i][0], eyes[i][1]);
    camera.world_from_camera.m[12] = 0.7f;
    camera.world_from_camera.m[14] = eyes[i][0] * 1.5f;
    camera.fov_y_degrees = 60;
    camera.far_plane = 3000;
    rnd_list_reset(t->list, &camera, &environment);
    if (i < 3) furnish(t, &quad, &gray);
    rig_view(t, t->list, i % 2 * 700, i / 2 * 500, 698, 498, i == 0);
  }
  rig_end(t);
  save(t, "ground");
  rnd_material_destroy(t->renderer, gray);
}

// ---- The plane under a pixel ----

TEST(grid_finds_the_point_under_every_pixel) {
  const rnd_camera cameras[4] = {
      {.world_from_camera = rig_trs(SPFX_VEC3(12, 7, -30), spfx_quat_from_axis(SPFX_VEC3(1, 0.2f, 0.1f), -40),
                                    SPFX_VEC3(1, 1, 1))},
      {.world_from_camera =
           rig_trs(SPFX_VEC3(5, -3, 2), spfx_quat_from_axis(SPFX_VEC3(1, 0, 0.3f), 50), SPFX_VEC3(1, 1, 1)),
       .fov_y_degrees = 35},
      {.world_from_camera = rig_trs(SPFX_VEC3(400, -210, 2), no_turn, SPFX_VEC3(1, 1, 1)),
       .ortho_height = 6,
       .orthographic = true},
      {.world_from_camera =
           rig_trs(SPFX_VEC3(-8, 3, 2), spfx_quat_from_axis(SPFX_VEC3(0, 0, 1), 25), SPFX_VEC3(1, 1, 1)),
       .ortho_height = 9,
       .orthographic = true}};
  for (int c = 0; c < 4; c++) {
    bool flat = cameras[c].orthographic;
    rnd_matrices m;
    rnd_camera_build(&cameras[c], 800, 600, &m);
    rnd_grid_view view = {.matrices = &m,
                          .width = 800,
                          .height = 600,
                          .skip_x = 100,
                          .skip_y = 50,
                          .visible_width = 500,
                          .visible_height = 400,
                          .scale = 1};
    rnd_gpu_grid g;
    CHECK(rnd_grid_make(&view, white, flat, &g));
    CHECK_INT((int)g.more[0], 0);
    int seen = 0;
    for (int y = 25; y < 400; y += 50)
      for (int x = 25; x < 500; x += 50) {
        float near = g.nearness[0] * (float)x + g.nearness[1] * (float)y + g.nearness[2];
        if (!(near > 0.001f)) continue;
        float u = (g.line_u[0] * (float)x + g.line_u[1] * (float)y + g.line_u[2]) / near + g.line_u[3];
        float v = (g.line_v[0] * (float)x + g.line_v[1] * (float)y + g.line_v[2]) / near + g.line_v[3];
        spfx_vec2 pixel;
        CHECK(rnd_camera_project(&m, 800, 600, flat ? SPFX_VEC3(u, v, 0) : SPFX_VEC3(u, 0, v), &pixel));
        CHECK_NEAR(pixel.x, (float)x + 100, 0.05f);
        CHECK_NEAR(pixel.y, (float)y + 50, 0.05f);
        seen++;
        if (flat) continue;
        // The quad's depth is the ground's, a thousandth nearer.
        const float *p = m.view_proj.m;
        float depth = (p[2] * u + p[10] * v + p[14]) / (p[3] * u + p[11] * v + p[15]);
        float ours = g.depth[0] * ((float)x / 250 - 1) + g.depth[1] * (1 - (float)y / 200) + g.depth[2];
        CHECK(ours > depth && ours < depth * 1.003f);
      }
    CHECK(seen > 20);
  }
}

TEST(grid_is_left_out_where_there_is_nothing_to_see) {
  rnd_camera camera = {.world_from_camera = spfx_mat4_identity()}; // At a height of 0 the ground is a line.
  rnd_matrices m;
  rnd_camera_build(&camera, 100, 100, &m);
  rnd_grid_view view = {
      .matrices = &m, .width = 100, .height = 100, .visible_width = 100, .visible_height = 100, .scale = 1};
  rnd_gpu_grid g;
  CHECK(!rnd_grid_make(&view, white, false, &g));
  CHECK(rnd_grid_make(&view, white, true, &g));
  CHECK(!rnd_grid_make(&view, (spfx_color){1, 1, 1, 0}, true, &g));
}
