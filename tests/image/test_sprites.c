// 2D layers: exact colours, order, image rectangles, sharp sampling and flat lighting.
#include "rig.h"

static const rnd_environment black = {.clear = {0, 0, 0, 1}};

// 256 pixels in which every channel takes every value once, each in another order.
static void every_value(uint8_t pixels[256 * 4]) {
  for (int i = 0; i < 256; i++) {
    pixels[i * 4 + 0] = (uint8_t)i;
    pixels[i * 4 + 1] = (uint8_t)(255 - i);
    pixels[i * 4 + 2] = (uint8_t)(i * 7 + 13); // 7 is odd, so this hits every value too.
    pixels[i * 4 + 3] = 255;
  }
}

static void check_bytes(rig *t, const uint8_t *expected, int count) {
  int wrong = 0;
  for (int i = 0; i < count; i++) {
    const uint8_t *p = rig_pixel(t, i % (int)t->width, i / (int)t->width);
    if (memcmp(p, expected + i * 4, 4) != 0 && !wrong++)
      test_fail(__FILE__, __LINE__, "%s: value %d reads back as (%d, %d, %d, %d)", t->backend, i, p[0], p[1],
                p[2], p[3]);
  }
  CHECK_INT(wrong, 0);
}

IMAGE_TEST(every_value_survives_a_layer) {
  uint8_t pixels[256 * 4];
  every_value(pixels);
  gfx_texture image = rig_image(t, 16, 16, pixels);
  t->exact = true;
  // Smooth and sharp, unlit and lit by the default white ambient light.
  const uint16_t flags[4] = {RND_SPRITE_UNLIT, RND_SPRITE_UNLIT | RND_SPRITE_SHARP, 0, RND_SPRITE_SHARP};
  for (int i = 0; i < 4; i++) {
    rig_reset(t, 16, 16, &black);
    rig_sprite(t, image, 0, 0, 16, 16)->gpu.flags = flags[i];
    rig_draw(t);
    check_bytes(t, pixels, 256);
  }
}

IMAGE_TEST(alpha_blends_display_values) {
  uint8_t pixels[256 * 4];
  for (int i = 0; i < 256; i++) memcpy(pixels + i * 4, (uint8_t[4]){200, 90, 255, (uint8_t)i}, 4);
  rnd_environment environment = {.clear = SPFX_RGB(0x2864c8)};
  rig_reset(t, 16, 16, &environment);
  rig_sprite(t, rig_image(t, 16, 16, pixels), 0, 0, 16, 16);
  rig_draw(t);
  // Half a step of rounding, and a twentieth for the hardware's own arithmetic. Mesa's software drivers blend
  // in steps of the 8-bit target, which the graphics standards allow: each of the two products is rounded as
  // well.
  float tolerance = gfx_get_caps(t->gfx)->software ? 1.5f : 0.55f;
  for (int i = 0; i < 256; i++) {
    float a = (float)i / 255.0f;
    CHECK_PIXEL(i % 16, i / 16, 200 * a + 40 * (1 - a), 90 * a + 100 * (1 - a), 255 * a + 200 * (1 - a),
                tolerance);
  }
}

IMAGE_TEST(a_tint_multiplies_colour_and_alpha) {
  rig_reset(t, 8, 8, &black);
  rnd_sprite *s = rig_sprite(t, rig_solid(t, 0xffffff), 0, 0, 8, 8);
  memcpy(s->gpu.color, (uint8_t[4]){255, 128, 0, 128}, 4);
  rig_draw(t);
  float a = 128.0f / 255.0f;
  CHECK_PIXEL(4, 4, 255 * a, 128 * a, 0, 1);
}

IMAGE_TEST(layers_draw_by_layer_order_and_sequence) {
  gfx_texture red = rig_solid(t, 0xff0000), green = rig_solid(t, 0x00ff00), blue = rig_solid(t, 0x0000ff);
  rig_reset(t, 32, 8, &black);
  // Each pair overlaps completely. The first of each is meant to win and is listed first.
  rnd_sprite *s = rig_sprite(t, red, 0, 0, 8, 8);
  s->layer = 1;
  s->order = -50;
  rig_sprite(t, green, 0, 0, 8, 8)->order = 50;

  rig_sprite(t, green, 8, 0, 8, 8)->order = 3;
  rig_sprite(t, blue, 8, 0, 8, 8)->order = -3;

  rig_sprite(t, blue, 16, 0, 8, 8)->sequence = 100;
  rig_sprite(t, red, 16, 0, 8, 8)->sequence = 99;

  rig_sprite(t, red, 24, 0, 8, 8)->layer = -1;
  rig_sprite(t, green, 24, 0, 8, 8)->layer = -2;
  rig_draw(t);
  CHECK_PIXEL(4, 4, 255, 0, 0, 0);
  CHECK_PIXEL(12, 4, 0, 255, 0, 0);
  CHECK_PIXEL(20, 4, 0, 0, 255, 0);
  CHECK_PIXEL(28, 4, 255, 0, 0, 0);
}

IMAGE_TEST(batches_follow_the_order_not_the_image) {
  gfx_texture red = rig_solid(t, 0xff0000), green = rig_solid(t, 0x00ff00);
  rig_reset(t, 8, 8, &black);
  rig_sprite(t, red, 0, 0, 8, 8);
  rig_sprite(t, red, 0, 0, 4, 8);
  rig_sprite(t, green, 0, 0, 6, 8);
  rig_sprite(t, red, 0, 0, 2, 8);
  rig_draw(t);
  CHECK_PIXEL(1, 4, 255, 0, 0, 0);
  CHECK_PIXEL(3, 4, 0, 255, 0, 0);
  CHECK_PIXEL(7, 4, 255, 0, 0, 0);
  spfx_render_stats stats = rnd_stats(t->renderer);
  CHECK_INT(stats.draws, 3);
  CHECK_INT(stats.sprites, 4);
}

IMAGE_TEST(pages_of_one_image_share_a_draw) {
  gfx_texture_desc desc = {.width = 1, .height = 1, .layers = 3, .format = GFX_RGBA8_SRGB, .name = "pages"};
  gfx_texture image = gfx_texture_create(t->gfx, &desc);
  const uint8_t colors[3][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}};
  for (uint32_t i = 0; i < 3; i++)
    CHECK(gfx_texture_write(t->gfx, image, &(gfx_region){.layer = i}, colors[i], 4));
  rig_reset(t, 12, 4, &black);
  for (int i = 0; i < 3; i++) rig_sprite(t, image, (float)i * 4, 0, 4, 4)->gpu.page = (uint16_t)i;
  rig_draw(t);
  CHECK_PIXEL(2, 2, 255, 0, 0, 0);
  CHECK_PIXEL(6, 2, 0, 255, 0, 0);
  CHECK_PIXEL(10, 2, 0, 0, 255, 0);
  CHECK_INT(rnd_stats(t->renderer).draws, 1);
  gfx_texture_destroy(t->gfx, image);
}

// A 2 x 2 image at (1, 1) of a 4 x 4 page whose other texels are magenta: red green / blue white.
static gfx_texture atlas(rig *t) {
  uint8_t pixels[4 * 4 * 4];
  for (int i = 0; i < 16; i++) memcpy(pixels + i * 4, (uint8_t[4]){255, 0, 255, 255}, 4);
  memcpy(pixels + 5 * 4, (uint8_t[4]){255, 0, 0, 255}, 4);
  memcpy(pixels + 6 * 4, (uint8_t[4]){0, 255, 0, 255}, 4);
  memcpy(pixels + 9 * 4, (uint8_t[4]){0, 0, 255, 255}, 4);
  memcpy(pixels + 10 * 4, (uint8_t[4]){255, 255, 255, 255}, 4);
  return rig_image(t, 4, 4, pixels);
}

IMAGE_TEST(rectangles_and_flips_pick_the_right_texels) {
  gfx_texture image = atlas(t);
  const uint16_t rects[4][4] = {{1, 1, 3, 3}, {3, 1, 1, 3}, {1, 3, 3, 1}, {3, 3, 1, 1}};
  const uint32_t corners[4][4] = {{0xff0000, 0x00ff00, 0x0000ff, 0xffffff},  // As it is.
                                  {0x00ff00, 0xff0000, 0xffffff, 0x0000ff},  // Left and right swapped.
                                  {0x0000ff, 0xffffff, 0xff0000, 0x00ff00},  // Top and bottom swapped.
                                  {0xffffff, 0x0000ff, 0x00ff00, 0xff0000}}; // Both.
  rig_reset(t, 32, 8, &black);
  for (int i = 0; i < 4; i++) {
    rnd_sprite *s = rig_sprite(t, image, (float)i * 8, 0, 8, 8);
    s->gpu.flags |= RND_SPRITE_SHARP;
    memcpy(s->gpu.rect, rects[i], sizeof(s->gpu.rect));
  }
  rig_draw(t);
  for (int i = 0; i < 4; i++)
    for (int c = 0; c < 4; c++) {
      uint32_t rgb = corners[i][c];
      CHECK_PIXEL(i * 8 + 2 + 4 * (c % 2), 2 + 4 * (c / 2), (float)(rgb >> 16), (float)(rgb >> 8 & 255),
                  (float)(rgb & 255), 0);
    }
}

IMAGE_TEST(neighbours_in_an_atlas_never_bleed) {
  gfx_texture image = atlas(t);
  for (int sharp = 0; sharp < 2; sharp++) {
    rig_reset(t, 32, 32, &black);
    rnd_sprite *s = rig_sprite(t, image, 2.3f, 1.7f, 27.1f, 25.9f);      // Edges anywhere between pixels.
    memcpy(s->gpu.rect, (uint16_t[4]){1, 1, 2, 2}, sizeof(s->gpu.rect)); // Only the red texel.
    if (sharp) s->gpu.flags |= RND_SPRITE_SHARP;
    rig_draw(t);
    int wrong = 0;
    for (int i = 0; i < 32 * 32; i++) {
      const uint8_t *p = rig_pixel(t, i % 32, i / 32);
      wrong += p[1] != 0 || p[2] != 0 || (p[0] != 0 && p[0] != 255);
    }
    CHECK_INT(wrong, 0);
  }
}

// 16 x 16 texels without a pattern a wrong lookup could hide in.
static void noise(uint8_t pixels[256 * 4]) {
  for (int i = 0; i < 256; i++) {
    uint64_t bits = bas_hash_u64((uint64_t)i + 1);
    memcpy(pixels + i * 4, &bits, 3);
    pixels[i * 4 + 3] = 255;
  }
}

IMAGE_TEST(sharp_sprites_are_exact_at_whole_multiples) {
  uint8_t pixels[256 * 4];
  noise(pixels);
  gfx_texture image = rig_image(t, 16, 16, pixels);
  t->exact = true;
  const int scales[4] = {1, 3, 4, 8};
  for (int i = 0; i < 4; i++) {
    int scale = scales[i], size = 16 * scale, wrong = 0;
    rig_reset(t, 128, 128, &black);
    rig_sprite(t, image, 0, 0, (float)size, (float)size)->gpu.flags |= RND_SPRITE_SHARP;
    rig_draw(t);
    for (int y = 0; y < size; y++)
      for (int x = 0; x < size; x++)
        wrong += memcmp(rig_pixel(t, x, y), pixels + (y / scale * 16 + x / scale) * 4, 4) != 0;
    if (wrong) test_fail(__FILE__, __LINE__, "%s: %d wrong pixels at %d:1", t->backend, wrong, scale);
  }
}

IMAGE_TEST(sharp_sprites_blend_only_across_texel_edges) {
  uint8_t pixels[256 * 4];
  noise(pixels);
  const float scale = 5.3f;
  rig_reset(t, 85, 85, &black);
  rig_sprite(t, rig_image(t, 16, 16, pixels), 0, 0, 16 * scale, 16 * scale)->gpu.flags |= RND_SPRITE_SHARP;
  rig_draw(t);
  int checked = 0, wrong = 0;
  for (int y = 0; y < 84; y++)
    for (int x = 0; x < 84; x++) {
      // Pixels more than half a pixel away from every texel edge show one texel.
      float u = ((float)x + 0.5f) / scale, v = ((float)y + 0.5f) / scale;
      float edge_u = fabsf(u - roundf(u)) * scale, edge_v = fabsf(v - roundf(v)) * scale;
      if (edge_u < 0.51f || edge_v < 0.51f) continue;
      checked++;
      wrong += memcmp(rig_pixel(t, x, y), pixels + ((int)v * 16 + (int)u) * 4, 4) != 0;
    }
  CHECK(checked > 3000);
  CHECK_INT(wrong, 0);
}

IMAGE_TEST(sharp_sprites_do_not_shimmer) {
  // One white column, moved by an eighth of a pixel at a time, must keep the same amount of light.
  uint8_t pixels[16 * 4] = {0};
  for (int i = 0; i < 16; i++) pixels[i * 4 + 3] = 255;
  memset(pixels + 7 * 4, 255, 4);
  gfx_texture image = rig_image(t, 16, 1, pixels);
  for (int step = 0; step < RIG_PICTURES; step++) {
    rig_reset(t, 64, 8, &black);
    rnd_sprite *s = rig_sprite(t, image, 5 + (float)step / 8.0f, 0, 16 * 2.6f, 8);
    s->gpu.flags |= RND_SPRITE_SHARP;
    rig_draw(t);
    float light = 0;
    for (int x = 0; x < 64; x++) light += rig_to_linear((float)rig_pixel(t, x, 4)[0] / 255.0f);
    CHECK_NEAR(light, 2.6, 0.05);
  }
}

IMAGE_TEST(rotated_sprites_turn_counter_clockwise) {
  gfx_texture image = atlas(t);
  rig_reset(t, 16, 16, &black);
  rnd_sprite *s = rig_sprite(t, image, 0, 0, 16, 16);
  s->gpu.flags |= RND_SPRITE_SHARP;
  memcpy(s->gpu.rect, (uint16_t[4]){1, 1, 3, 3}, sizeof(s->gpu.rect));
  memcpy(s->gpu.axis_x, (float[3]){0, 8, 0}, sizeof(s->gpu.axis_x)); // A quarter turn.
  memcpy(s->gpu.axis_y, (float[3]){-8, 0, 0}, sizeof(s->gpu.axis_y));
  rig_draw(t);
  CHECK_PIXEL(4, 4, 0, 255, 0, 0); // The top right corner is now top left.
  CHECK_PIXEL(12, 4, 255, 255, 255, 0);
  CHECK_PIXEL(4, 12, 255, 0, 0, 0);
  CHECK_PIXEL(12, 12, 0, 0, 255, 0);
}

// ---- Light on layers ----

static const spfx_vec3 lamp_color = {0.9f, 0.6f, 0.3f};
static const rnd_environment dusk = {.clear = {0, 0, 0, 1}, .ambient_2d = {0.4f, 0.4f, 0.5f, 1}};

// What a white, lit layer sprite shows with this much lamp light.
static spfx_vec3 flat_light(float power) {
  spfx_vec3 ambient = {rig_to_linear(0.4f), rig_to_linear(0.4f), rig_to_linear(0.5f)};
  return spfx_vec3_add(ambient, spfx_vec3_scale(lamp_color, power));
}

IMAGE_TEST(ambient_light_darkens_lit_sprites_only) {
  rig_reset(t, 16, 8, &dusk);
  rig_sprite(t, (gfx_texture){0}, 0, 0, 8, 8)->gpu.flags = 0;
  rig_sprite(t, (gfx_texture){0}, 8, 0, 8, 8);
  rig_draw(t);
  CHECK_LINEAR(4, 4, flat_light(0), 1);
  CHECK_PIXEL(12, 4, 255, 255, 255, 0);
}

IMAGE_TEST(point_lights_fall_off_on_layers) {
  rig_reset(t, 128, 128, &dusk);
  rig_sprite(t, (gfx_texture){0}, 0, 0, 128, 128)->gpu.flags = 0;
  rig_light(t, (rnd_light){.kind = RND_LIGHT_POINT,
                           .position = {40, 128 - 50, 900}, // The height doesn't matter to a layer.
                           .range = 45,
                           .color = lamp_color});
  rig_draw(t);
  const int probes[7][2] = {{40, 50}, {50, 50}, {40, 70}, {70, 66}, {16, 34}, {86, 50}, {120, 120}};
  for (int i = 0; i < 7; i++) {
    float dx = (float)probes[i][0] + 0.5f - 40, dy = (float)probes[i][1] + 0.5f - 50;
    CHECK_LINEAR(probes[i][0], probes[i][1], flat_light(rig_falloff(sqrtf(dx * dx + dy * dy), 45)), 1);
  }
  CHECK_INT(rnd_stats(t->renderer).lights, 1);
}

IMAGE_TEST(spots_aim_on_layers_and_suns_leave_them_alone) {
  rig_reset(t, 128, 128, &dusk);
  rig_sprite(t, (gfx_texture){0}, 0, 0, 128, 128)->gpu.flags = 0;
  float cos_inner = cosf(20 * SPFX_DEG_TO_RAD), cos_outer = cosf(40 * SPFX_DEG_TO_RAD);
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SPOT,
                           .position = {10, 64, 0},
                           .range = 200,
                           .color = lamp_color,
                           .direction = {1, 0, 0},
                           .cos_inner = cos_inner,
                           .cos_outer = cos_outer});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = {5, 5, 5}, .direction = {0, 0, -1}});
  rig_draw(t);
  const int probes[5][2] = {{60, 64}, {60, 36}, {60, 90}, {60, 10}, {4, 64}}; // In, edge, edge, out, behind.
  for (int i = 0; i < 5; i++) {
    float dx = (float)probes[i][0] + 0.5f - 10, dy = (float)probes[i][1] + 0.5f - 64;
    float distance = sqrtf(dx * dx + dy * dy);
    float cone = spfx_clamp((dx / distance - cos_outer) / (cos_inner - cos_outer), 0, 1);
    CHECK_LINEAR(probes[i][0], probes[i][1], flat_light(rig_falloff(distance, 200) * cone * cone), 1.5f);
  }
}

// ---- Damaged input ----

IMAGE_TEST(senseless_sprites_are_left_out) {
  rig_reset(t, 16, 8, &black);
  rig_sprite(t, (gfx_texture){0}, 0, 0, 8, 8);
  rig_sprite(t, rig_solid(t, 0xff0000), 0, 0, 16, 8)->gpu.position[1] = NAN;
  rig_sprite(t, rig_solid(t, 0xff0000), 0, 0, 16, 8)->gpu.axis_y[2] = INFINITY;
  rig_sprite(t, rig_solid(t, 0xff0000), 0, 0, 16, 8)->mode = RND_HIDDEN;
  rig_sprite(t, rig_solid(t, 0xff0000), 0, 0, 16, 8)->mode = 77;
  rnd_list_sprites(t->list, 3); // Reserved but never filled.
  rig_draw(t);
  CHECK_PIXEL(4, 4, 255, 255, 255, 0);
  CHECK_PIXEL(12, 4, 0, 0, 0, 0);
  CHECK_INT(rnd_stats(t->renderer).sprites, 1);
}

IMAGE_TEST(a_destroyed_image_draws_white) {
  const uint8_t red[4] = {255, 0, 0, 255};
  gfx_texture_desc desc = {.width = 1, .height = 1, .layers = 1, .format = GFX_RGBA8_SRGB, .name = "gone"};
  gfx_texture gone = gfx_texture_create(t->gfx, &desc);
  gfx_texture_write(t->gfx, gone, &(gfx_region){0}, red, sizeof(red));
  gfx_texture_destroy(t->gfx, gone);
  rig_reset(t, 16, 8, &black);
  rig_sprite(t, rig_solid(t, 0x00ff00), 0, 0, 8, 8);
  rig_sprite(t, (gfx_texture){0}, 8, 0, 8, 8)->texture = gone;
  t->expected = 1;
  rig_draw(t);
  CHECK_PIXEL(4, 4, 0, 255, 0, 0);
  CHECK_PIXEL(12, 4, 255, 255, 255, 0);
}
