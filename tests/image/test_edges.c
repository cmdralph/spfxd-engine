// Smooth edges in the 3D world: several samples per pixel, averaged before the scene is laid over the canvas.
#include "rig.h"

#include <stdlib.h>

static const spfx_quat no_turn = {0, 0, 0, 1};
static const float quarters[3] = {0.25f, 0.5f, 0.75f};

// A square mesh from `x` to `x + width` in the rows from `y`, counted from the bottom.
static rnd_mesh *wall(rig *t, const rig_model *quad, float x, float y, float width, float height, float z) {
  spfx_mat4 m =
      rig_trs(SPFX_VEC3(x + width / 2, y + height / 2, z), no_turn, SPFX_VEC3(width / 2, height / 2, 1));
  return rig_mesh(t, quad, &m);
}

static bool has_samples(const rig *t) {
  return gfx_get_caps(t->gfx)->samples > 1;
}

static float mix(float a, float b, float share) {
  return a + (b - a) * share;
}

// The canvas blends sRGB values, so the edges step evenly there. The background must not get a rim, whether
// what lies in front is lighter or darker.
IMAGE_TEST(edges_blend_evenly_with_what_lies_behind) {
  if (!has_samples(t)) return;
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = SPFX_RGB(0x204060), .ambient = {1, 1, 1, 1}};
  const uint8_t colors[2][4] = {{255, 255, 255, 255}, {64, 32, 16, 255}};
  rig_reset(t, 32, 48, &environment);
  rig_sprite(t, rig_solid(t, 0xff0000), 16, 0, 16, 48)->layer = -1;
  for (int c = 0; c < 2; c++)
    for (int i = 0; i < 3; i++)
      for (int side = 0; side < 2; side++) // Over the background, and over a layer.
        memcpy(wall(t, &quad, (float)side * 16, (float)(c * 24 + i * 8), 8 + quarters[i], 8, 0)->gpu.color,
               colors[c], 4);
  rig_draw(t);
  for (int c = 0; c < 2; c++)
    for (int i = 0; i < 3; i++) {
      int y = 47 - (c * 24 + i * 8 + 4);
      const uint8_t *k = colors[c];
      float share = quarters[i];
      CHECK_PIXEL(7, y, k[0], k[1], k[2], 0);
      CHECK_PIXEL(8, y, mix(0x20, k[0], share), mix(0x40, k[1], share), mix(0x60, k[2], share), 1.5f);
      CHECK_PIXEL(9, y, 0x20, 0x40, 0x60, 0);
      CHECK_PIXEL(24, y, mix(255, k[0], share), mix(0, k[1], share), mix(0, k[2], share), 1.5f);
      CHECK_PIXEL(25, y, 255, 0, 0, 0);
    }
}

// Light far brighter than white would outweigh the other samples, and the edge would be stepped again.
IMAGE_TEST(dazzling_surfaces_keep_smooth_edges) {
  if (!has_samples(t)) return;
  rig_model quad = rig_quad(t);
  const rnd_environment environment = {.clear = {0, 0, 0, 1}};
  rig_reset(t, 32, 24, &environment);
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = {200, 200, 200}, .direction = {0, 0, -1}});
  rig_sprite(t, rig_solid(t, 0x404040), 16, 0, 16, 24)->mode = RND_WORLD; // Unlit, behind the wall.
  for (int i = 0; i < 3; i++)
    for (int side = 0; side < 2; side++)
      wall(t, &quad, (float)side * 16, (float)i * 8, 8 + quarters[i], 8, 1);
  rig_draw(t);
  for (int i = 0; i < 3; i++) {
    int y = 23 - (i * 8 + 4);
    CHECK_PIXEL(7, y, 255, 255, 255, 0);
    CHECK_PIXEL(8, y, 255 * quarters[i], 255 * quarters[i], 255 * quarters[i], 1.5f);
    CHECK_PIXEL(9, y, 0, 0, 0, 0);
    float light = mix(rig_to_linear(64.0f / 255), 1, quarters[i]); // Within the scene, light is averaged.
    CHECK_LINEAR(24, y, SPFX_VEC3(light, light, light), 1.5f);
    CHECK_PIXEL(25, y, 64, 64, 64, 0);
  }
}

// The outline drawn by alpha is one pixel wide however large the texels are, on meshes and on sprites.
IMAGE_TEST(cut_out_shapes_have_smooth_outlines) {
  if (!has_samples(t)) return;
  const uint8_t pixels[2 * 4] = {255, 0, 0, 255, 255, 0, 0, 0};
  gfx_texture image = rig_image(t, 2, 1, pixels);
  rnd_material holes = rnd_material_create(
      t->renderer, &(rnd_material_desc){.albedo = image, .sampler = {.linear = true}, .cutout = true});
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = {0, 0, 1, 1}, .ambient = {1, 1, 1, 1}};
  rig_reset(t, 32, 32, &environment);
  // Alpha crosses a half in the middle: at 16.5, halfway through the pixel 16.
  wall(t, &quad, 0.5f, 16, 32, 16, 0)->material = holes;
  rnd_sprite *s = rig_sprite(t, image, 0.5f, 16, 32, 16);
  s->mode = RND_WORLD;
  rig_draw(t);
  for (int row = 0; row < 2; row++) {
    int partial = 0;
    float red = 0;
    for (int y = row * 16 + 4; y < row * 16 + 12; y++) {
      CHECK_PIXEL(8, y, 255, 0, 0, 0);
      CHECK_PIXEL(15, y, 255, 0, 0, 0);
      CHECK_PIXEL(17, y, 0, 0, 255, 0);
      CHECK_PIXEL(24, y, 0, 0, 255, 0);
      const uint8_t *p = rig_pixel(t, 16, y);
      CHECK(abs(p[0] + p[2] - 255) <= 1 && p[1] == 0); // No dark or bright rim.
      partial += p[0] > 0 && p[0] < 255;
      red += (float)p[0] / 8;
    }
    CHECK(partial > 0);
    CHECK_NEAR(red, 128, 20); // Cards spread the choice over neighbouring pixels in their own ways.
  }
  rnd_material_destroy(t->renderer, holes);
}

// A card without samples, or a game that asks for one, gets the same picture with hard edges.
IMAGE_TEST(one_sample_draws_the_same_scene_with_hard_edges) {
  const uint8_t pixels[2 * 4] = {255, 0, 0, 255, 255, 0, 0, 0};
  rnd_renderer *usual = t->renderer, *plain = rnd_create(&(rnd_desc){.gfx = t->gfx, .single_sample = true});
  CHECK(plain != NULL);
  if (!plain) return;
  t->renderer = plain;
  t->list = rnd_view_list(plain);
  rnd_material holes = rnd_material_create(plain, &(rnd_material_desc){.albedo = rig_image(t, 2, 1, pixels),
                                                                       .sampler = {.linear = true},
                                                                       .cutout = true});
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = {0, 0, 1, 1}, .ambient = {1, 1, 1, 1}};
  rig_reset(t, 32, 32, &environment);
  wall(t, &quad, 0, 16, 16.75f, 16, 0);
  wall(t, &quad, 0.25f, 0, 32, 16, 0)->material = holes;
  t->exact = true;
  rig_draw(t);
  int mixed = 0;
  for (int y = 0; y < 32; y++)
    for (int x = 0; x < 32; x++) {
      const uint8_t *p = rig_pixel(t, x, y);
      for (int c = 0; c < 3; c++) mixed += p[c] != 0 && p[c] != 255;
    }
  CHECK_INT(mixed, 0);
  CHECK_PIXEL(16, 8, 255, 255, 255, 0);
  CHECK_PIXEL(17, 8, 0, 0, 255, 0);
  CHECK_PIXEL(15, 24, 255, 0, 0, 0);
  CHECK_PIXEL(17, 24, 0, 0, 255, 0);
  rnd_destroy(plain);
  t->renderer = usual;
  t->list = rnd_view_list(usual);
}
