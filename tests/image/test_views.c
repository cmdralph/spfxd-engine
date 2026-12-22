// Several views, lists and target sizes, steady frames, and a sample picture for a person to look at.
#include "rig.h"

#include <stdlib.h>

static const spfx_quat no_turn = {0, 0, 0, 1};

IMAGE_TEST(two_views_of_two_lists_share_a_target) {
  rnd_environment left = {.clear = SPFX_RGB(0x400000), .ambient_2d = {0.2f, 0.2f, 0.2f, 1}};
  rnd_environment right = {.clear = SPFX_RGB(0x000040), .ambient_2d = {0.2f, 0.2f, 0.2f, 1}};
  rnd_list *second = rnd_list_create((spfx_allocator){0});
  rnd_camera camera = rig_camera(32, 32);
  rnd_light lamp = {.kind = RND_LIGHT_POINT, .position = {16, 16, 0}, .range = 12};

  rig_reset(t, 32, 32, &left);
  rig_sprite(t, (gfx_texture){0}, 4, 4, 24, 24)->gpu.flags = 0;
  lamp.color = SPFX_VEC3(0.5f, 0, 0);
  rig_light(t, lamp);
  rnd_list_reset(second, &camera, &right);
  *rnd_list_sprites(second, 1) = t->list->sprites.items[0];
  lamp.color = SPFX_VEC3(0, 0.5f, 0); // Each view has its own lights, though they share a texture.
  *rnd_list_lights(second, 1) = lamp;

  rig_begin(t, 80, 40);
  rig_view(t, t->list, 0, 0, 32, 32, true);
  rig_view(t, second, 40, 8, 32, 32, false);
  rig_end(t);
  CHECK_PIXEL(1, 1, 64, 0, 0, 0);
  CHECK_PIXEL(41, 9, 0, 0, 64, 0);
  CHECK_PIXEL(78, 2, 64, 0, 0, 0); // Outside both: what the first one cleared.
  float dark = rig_to_linear(0.2f), power = rig_falloff(sqrtf(0.5f), 12) * 0.5f;
  CHECK_LINEAR(16, 16, SPFX_VEC3(dark + power, dark, dark), 1);
  CHECK_LINEAR(56, 24, SPFX_VEC3(dark, dark + power, dark), 1);
  CHECK_LINEAR(5, 5, SPFX_VEC3(dark, dark, dark), 1);
  CHECK_LINEAR(45, 13, SPFX_VEC3(dark, dark, dark), 1);
  rnd_list_destroy(second);
}

// Something in every part of the renderer: layers, a lit mesh, world sprites and lights.
static void busy_scene(rig *t, const rig_model *quad, gfx_texture image, uint32_t width, uint32_t height) {
  rnd_environment environment = {.clear = SPFX_RGB(0x203040),
                                 .ambient_2d = {0.5f, 0.5f, 0.5f, 1},
                                 .ambient = {0.3f, 0.3f, 0.3f, 1},
                                 .grid = {1, 1, 1, 0.5f}};
  float w = (float)width, h = (float)height;
  rig_reset(t, width, height, &environment);
  rig_sprite(t, image, 0, 0, w / 2, h / 2)->layer = -1;
  spfx_mat4 m = rig_trs(SPFX_VEC3(w / 2, h / 2, 0), spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 30),
                        SPFX_VEC3(w / 3, h / 3, 10));
  rig_mesh(t, quad, &m);
  rnd_sprite *s = rig_sprite(t, image, w / 3, h / 3, w / 2, h / 2);
  s->mode = RND_WORLD;
  s->gpu.flags = RND_SPRITE_SHARP;
  s = rig_sprite(t, image, w / 2, h / 2, w / 2, h / 2);
  s->layer = 2;
  s->gpu.flags = 0;
  rig_light(t, (rnd_light){.kind = RND_LIGHT_POINT,
                           .position = {w * 0.6f, h * 0.4f, 15},
                           .range = h,
                           .color = {0.9f, 0.7f, 0.4f}});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = {0.4f, 0.4f, 0.5f}, .direction = {1, -1, -1}});
}

static gfx_texture checkers(rig *t) {
  uint8_t pixels[8 * 8 * 4];
  for (int i = 0; i < 64; i++) {
    bool odd = (i % 8 + i / 8) % 2;
    memcpy(pixels + i * 4, odd ? (uint8_t[4]){230, 180, 60, 255} : (uint8_t[4]){40, 120, 200, 255}, 4);
  }
  return rig_image(t, 8, 8, pixels);
}

IMAGE_TEST(a_view_may_hang_off_its_target) {
  gfx_texture image = checkers(t);
  rig_model quad = rig_quad(t);
  busy_scene(t, &quad, image, 64, 64);
  rig_draw(t);
  rig_begin(t, 40, 40);
  rig_view(t, t->list, -20, -10, 64, 64, true); // Shows the pixels from (20, 10).
  rig_end(t);
  const rig_picture *whole = &t->pictures[0], *part = &t->pictures[1];
  int wrong = 0;
  for (int y = 0; y < 40; y++)
    for (int x = 0; x < 40; x++) {
      const uint8_t *p = whole->pixels + ((y + 10) * 64 + x + 20) * 4, *q = part->pixels + (y * 40 + x) * 4;
      for (int c = 0; c < 3; c++) wrong += abs(p[c] - q[c]) > 2;
    }
  CHECK_INT(wrong, 0);
  // A view that misses the target draws nothing, but the target is still cleared.
  rig_begin(t, 40, 40);
  rig_view(t, t->list, 40, 0, 64, 64, true);
  rig_end(t);
  CHECK_PIXEL(0, 0, 32, 48, 64, 0);
  CHECK_PIXEL(39, 39, 32, 48, 64, 0);
}

IMAGE_TEST(targets_change_size) {
  gfx_texture image = checkers(t);
  rig_model quad = rig_quad(t);
  const uint32_t sizes[5][2] = {{64, 64}, {97, 33}, {16, 80}, {1, 1}, {64, 64}};
  for (int i = 0; i < 5; i++) {
    busy_scene(t, &quad, image, sizes[i][0], sizes[i][1]);
    rig_draw(t);
  }
  CHECK(memcmp(t->pictures[0].pixels, t->pictures[4].pixels, 64 * 64 * 4) == 0);
}

IMAGE_TEST(a_steady_frame_creates_and_allocates_nothing) {
  gfx_texture image = checkers(t);
  rig_model quad = rig_quad(t);
  long long before = 0;
  for (int frame = 0; frame < 8; frame++) {
    if (frame == 5) before = rig_allocations(t);
    busy_scene(t, &quad, image, 64, 64);
    CHECK(gfx_frame_begin(t->gfx));
    rnd_frame_begin(t->renderer);
    if (!frame) {
      gfx_texture_desc desc = {
          .width = 64, .height = 64, .format = GFX_RGBA8, .target = true, .name = "steady"};
      t->target = gfx_texture_create(t->gfx, &desc);
    }
    rig_view(t, t->list, 0, 0, 32, 64, true);
    rig_view(t, t->list, 32, 0, 32, 64, false);
    CHECK(gfx_frame_end(t->gfx));
    if (frame < 5) continue;
    spfx_render_stats stats = rnd_stats(t->renderer);
    CHECK_INT(stats.pipelines_created, 0);
    CHECK_INT(stats.sprites, 6);
    CHECK_INT(stats.meshes, 2);
    CHECK_INT(stats.lights, 4);
    CHECK_INT(stats.draws,
              13); // Six a view: three runs of sprites, a mesh, the composite, the grid; one background.
    CHECK(stats.uploaded_bytes > 0);
    CHECK(stats.cpu_ms > 0);
  }
  CHECK_INT(rig_allocations(t) - before, 0);
}

IMAGE_TEST(other_formats_are_refused_once) {
  gfx_texture_desc desc = {.width = 8, .height = 8, .format = GFX_RGBA16F, .target = true, .name = "float"};
  gfx_texture target = gfx_texture_create(t->gfx, &desc);
  rig_reset(t, 8, 8, NULL);
  t->expected = 1;
  CHECK(gfx_frame_begin(t->gfx));
  rnd_frame_begin(t->renderer);
  for (int i = 0; i < 2; i++) rnd_draw(t->renderer, t->list, &(rnd_target){.texture = target, .clear = true});
  CHECK(gfx_frame_end(t->gfx));
  CHECK_STR(t->code, "render.target-format");
  CHECK_INT(rnd_stats(t->renderer).draws, 0);
  gfx_texture_destroy(t->gfx, target);
}

// ---- The sample picture ----

// A little figure with a transparent surround, as pixel art.
static gfx_texture figure(rig *t) {
  static const char rows[16][17] = {
      "................", "......kkkk......", ".....kyyyyk.....", ".....kyyyyk.....",
      ".....kswswk.....", ".....kssssk.....", "......kssk......", "....kkrrrrkk....",
      "...krrrrrrrrk...", "...ksrrrrrrsk...", "...kskrrrrksk...", "....kkbbbbkk....",
      ".....kbkkbk.....", ".....kbk.kbk....", "....kkkk.kkkk...", "................"};
  uint8_t pixels[256 * 4] = {0};
  for (int i = 0; i < 256; i++) {
    uint32_t rgb = 0;
    switch (rows[i / 16][i % 16]) {
    case '.': continue;
    case 'y': rgb = 0xf2c14e; break;
    case 's': rgb = 0xf0b890; break;
    case 'w': rgb = 0x30304a; break;
    case 'r': rgb = 0xd1495b; break;
    case 'b': rgb = 0x3d5a98; break;
    default: rgb = 0x1c1c28; break;
    }
    memcpy(pixels + i * 4, (uint8_t[4]){(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255}, 4);
  }
  return rig_image(t, 16, 16, pixels);
}

static rig_model ball(rig *t) {
  enum { ACROSS = 48, DOWN = 24 };
  static spfx_mesh_vertex vertices[(ACROSS + 1) * (DOWN + 1)];
  static uint16_t indices[ACROSS * DOWN * 6];
  int n = 0;
  for (int y = 0; y <= DOWN; y++)
    for (int x = 0; x <= ACROSS; x++) {
      float a = (float)x / ACROSS * 360 * SPFX_DEG_TO_RAD, b = (float)y / DOWN * 180 * SPFX_DEG_TO_RAD;
      float p[3] = {sinf(b) * sinf(a), cosf(b), sinf(b) * cosf(a)};
      spfx_mesh_vertex *v = &vertices[y * (ACROSS + 1) + x];
      for (int c = 0; c < 3; c++) {
        v->position[c] = p[c];
        v->normal[c] = (int8_t)lroundf(p[c] * 127);
      }
      v->uv[0] = (float)x / ACROSS * 4;
      v->uv[1] = (float)y / DOWN * 2;
    }
  for (int y = 0; y < DOWN; y++)
    for (int x = 0; x < ACROSS; x++) {
      uint16_t a = (uint16_t)(y * (ACROSS + 1) + x), b = (uint16_t)(a + ACROSS + 1);
      const uint16_t quad[6] = {a, b, (uint16_t)(b + 1), a, (uint16_t)(b + 1), (uint16_t)(a + 1)};
      memcpy(indices + n, quad, sizeof(quad));
      n += 6;
    }
  return rig_model_make(t, vertices, BAS_COUNT(vertices), indices, n);
}

static void sample_scene(rig *t, const rnd_camera *camera, const rig_model *sphere, const rig_model *quad,
                         const rnd_material *materials, gfx_texture hero) {
  rnd_environment environment = {.clear = SPFX_RGB(0x18202e),
                                 .ambient_2d = {0.45f, 0.45f, 0.55f, 1},
                                 .ambient = {0.25f, 0.27f, 0.33f, 1}};
  rnd_list_reset(t->list, camera, &environment);
  spfx_mat4 m = rig_trs(SPFX_VEC3(0, 0, 0), spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -90), SPFX_VEC3(6, 6, 1));
  rig_mesh(t, quad, &m)->material = materials[0];
  m = rig_trs(SPFX_VEC3(-1.4f, 1, 0), spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 20), SPFX_VEC3(1, 1, 1));
  rig_mesh(t, sphere, &m)->material = materials[1];
  m = rig_trs(SPFX_VEC3(1.9f, 0.6f, 0.8f), no_turn, SPFX_VEC3(-0.9f, 0.6f, 0.6f)); // Mirrored and uneven.
  rig_mesh(t, sphere, &m)->material = materials[2];
  for (int i = 0; i < 3; i++) { // Figures between, behind and in front of the balls.
    rnd_sprite *s = rnd_list_sprites(t->list, 1);
    *s = (rnd_sprite){.gpu = {.position = {(float)i * 1.3f - 0.9f, 0.9f, 1.4f - (float)i * 1.5f},
                              .axis_x = {0.9f, 0, 0},
                              .axis_y = {0, 0.9f, 0},
                              .rect = {0, 0, 16, 16},
                              .color = {255, 255, 255, 255},
                              .flags = RND_SPRITE_SHARP},
                      .texture = hero,
                      .sequence = (uint32_t)i,
                      .mode = RND_WORLD};
  }
  for (int i = 0; i < 4; i++) { // A row of figures on a 2D layer, lit by the same lamps.
    rnd_sprite *s = rnd_list_sprites(t->list, 1);
    *s = (rnd_sprite){.gpu = {.position = {(float)i * 1.2f - 4.2f, 5.2f, 0},
                              .axis_x = {0.5f, 0, 0},
                              .axis_y = {0, 0.5f, 0},
                              .rect = {0, 0, 16, 16},
                              .color = {255, 255, 255, 255},
                              .flags = RND_SPRITE_SHARP},
                      .texture = hero,
                      .layer = 1,
                      .sequence = (uint32_t)i,
                      .mode = RND_LAYER};
  }
  rig_light(t,
            (rnd_light){.kind = RND_LIGHT_SUN, .color = {0.75f, 0.7f, 0.6f}, .direction = {0.5f, -1, -0.6f}});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_POINT,
                           .position = {0.3f, 1.6f, 1.8f},
                           .range = 5,
                           .color = {1.0f, 0.55f, 0.2f}});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SPOT,
                           .position = {-3, 5, 2.5f},
                           .range = 12,
                           .color = {0.3f, 0.6f, 1.4f},
                           .direction = {0.35f, -1, -0.5f},
                           .cos_inner = cosf(14 * SPFX_DEG_TO_RAD),
                           .cos_outer = cosf(22 * SPFX_DEG_TO_RAD)});
}

IMAGE_TEST(sample_picture) {
  gfx_texture hero = figure(t), pattern = checkers(t);
  rig_model sphere = ball(t), quad = rig_quad(t);
  rnd_material materials[3] = {
      rnd_material_create(t->renderer,
                          &(rnd_material_desc){.base_color = {0.55f, 0.6f, 0.5f, 1}, .roughness = 0.9f}),
      rnd_material_create(
          t->renderer,
          &(rnd_material_desc){.albedo = pattern, .sampler = {.repeat = true}, .roughness = 0.35f}),
      rnd_material_create(
          t->renderer,
          &(rnd_material_desc){.base_color = {0.95f, 0.75f, 0.4f, 1}, .roughness = 0.3f, .metallic = 0.9f})};
  spfx_quat down = spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -14);
  spfx_quat steep = spfx_quat_mul(spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 50),
                                  spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -35));
  rnd_camera front = {.world_from_camera = rig_trs(SPFX_VEC3(0, 3, 8.5f), down, SPFX_VEC3(1, 1, 1)),
                      .fov_y_degrees = 45};
  rnd_camera side = {.world_from_camera = rig_trs(SPFX_VEC3(6.5f, 6.5f, 5.5f), steep, SPFX_VEC3(1, 1, 1)),
                     .fov_y_degrees = 45};
  rig_begin(t, 960, 400);
  sample_scene(t, &front, &sphere, &quad, materials, hero);
  rig_view(t, t->list, 0, 0, 560, 400, true);
  sample_scene(t, &side, &sphere, &quad, materials, hero);
  rig_view(t, t->list, 560, 0, 400, 400, false);
  rig_end(t);
  char name[64];
  snprintf(name, sizeof(name), "sample_%s", t->backend);
  rig_save(name, &t->pictures[0]);
  CHECK_INT(rnd_stats(t->renderer).meshes, 6);
  for (int i = 0; i < 3; i++) rnd_material_destroy(t->renderer, materials[i]);
}
