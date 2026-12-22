// Several samples per pixel, on every backend. Where the samples lie is up to the graphics card, but every
// card spreads four of them evenly in x and in y, so an upright edge at a quarter, a half or three quarters
// of a pixel covers that many.
#include "gpu/scene.h"

#define RED   ((rgba){255, 0, 0, 255})
#define GREEN ((rgba){0, 255, 0, 255})
#define WHITE ((rgba){255, 255, 255, 255})

static gfx_texture samples_target(gpu_test *g, gfx_format format) {
  gfx_texture t = gfx_texture_create(
      g->gfx,
      &(gfx_texture_desc){
          .width = SIZE, .height = SIZE, .format = format, .target = true, .samples = 4, .name = "samples"});
  CHECK(t.id);
  return t;
}

static gfx_pipeline samples_pipeline(const scene *s, gfx_format format, gfx_format depth, bool coverage) {
  gfx_pipeline_desc desc = scene_pipeline_desc(s, format);
  desc.samples = 4;
  desc.alpha_to_coverage = coverage;
  desc.depth_format = depth;
  desc.depth = depth ? GFX_DEPTH_TEST_WRITE : GFX_DEPTH_OFF;
  gfx_pipeline p = gfx_pipeline_create(s->g->gfx, &desc);
  CHECK(p.id);
  return p;
}

static void near_at(int line, const gpu_test *g, const uint8_t *pixels, uint32_t x, uint32_t y,
                    rgba expected) {
  rgba p = scene_pixel(pixels, SIZE, x, y);
  if (abs(p.r - expected.r) <= 1 && abs(p.g - expected.g) <= 1 && abs(p.b - expected.b) <= 1 &&
      abs(p.a - expected.a) <= 1)
    return;
  test_fail(__FILE__, line, "%s: pixel (%u, %u) is (%d, %d, %d, %d), expected (%d, %d, %d, %d)", g->name, x,
            y, p.r, p.g, p.b, p.a, expected.r, expected.g, expected.b, expected.a);
}
#define CHECK_NEAR_PIXEL(x, y, ...) near_at(__LINE__, &g, pixels, x, y, (rgba)__VA_ARGS__)

static bool has_samples(const gpu_test *g) {
  uint32_t samples = gfx_get_caps(g->gfx)->samples;
  CHECK(samples == 4 || samples == 1);
  return samples == 4;
}

TEST(edges_cover_a_share_of_their_pixels) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    if (!has_samples(&g)) continue;
    scene s;
    scene_open(&s, &g);
    gfx_texture samples = samples_target(&g, GFX_RGBA8), target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline p = samples_pipeline(&s, GFX_RGBA8, GFX_FORMAT_NONE, false);
    int upright[3], level[3];
    for (int i = 0; i < 3; i++) {
      float top = (float)i * 8, edge = 8.25f + 0.25f * (float)i;
      upright[i] = scene_rect(&s, 0, top, edge, top + 8, 0.5f, WHITE);
      level[i] = scene_rect(&s, 32 + top, 32, 40 + top, 32 + edge, 0.5f, WHITE);
    }
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = samples, .resolve = target, .name = "samples"});
    gfx_set_pipeline(g.gfx, p);
    // The resolve covers the whole target, whatever the scissor was.
    gfx_scissor(g.gfx, 0, 0, SIZE, 32);
    for (int i = 0; i < 3; i++) scene_draw(&s, upright[i]);
    gfx_scissor(g.gfx, 32, 32, 32, 32);
    for (int i = 0; i < 3; i++) scene_draw(&s, level[i]);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    const uint8_t share[3] = {64, 128, 191};
    for (uint32_t i = 0; i < 3; i++) {
      const uint8_t c = share[i];
      CHECK_NEAR_PIXEL(7, i * 8 + 4, {255, 255, 255, 255});
      CHECK_NEAR_PIXEL(8, i * 8 + 4, {c, c, c, c});
      CHECK_NEAR_PIXEL(9, i * 8 + 4, {0, 0, 0, 0});
      CHECK_NEAR_PIXEL(i * 8 + 36, 39, {255, 255, 255, 255});
      CHECK_NEAR_PIXEL(i * 8 + 36, 40, {c, c, c, c});
      CHECK_NEAR_PIXEL(i * 8 + 36, 41, {0, 0, 0, 0});
    }
    free(pixels);
  }
}

TEST(float_samples_average_light) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    if (!has_samples(&g) || !gfx_get_caps(g.gfx)->hdr_target) continue;
    scene s;
    scene_open(&s, &g);
    gfx_texture samples = samples_target(&g, GFX_RGBA16F);
    gfx_texture average = scene_target(&s, SIZE, SIZE, GFX_RGBA16F);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline draw = samples_pipeline(&s, GFX_RGBA16F, GFX_FORMAT_NONE, false);
    gfx_pipeline show = scene_pipeline(&s, GFX_RGBA8);
    int half = scene_rect(&s, 0, 0, 16.5f, SIZE, 0.5f, WHITE);
    int all = scene_rect(&s, 0, 0, SIZE, SIZE, 0.5f, WHITE);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = samples, .resolve = average, .name = "samples"});
    scene_show(&s, SHOW_COLOR);
    gfx_set_pipeline(g.gfx, draw);
    scene_draw(&s, half);
    gfx_pass_end(g.gfx);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = target, .name = "show"});
    scene_show(&s, SHOW_ENCODED);
    gfx_set_pipeline(g.gfx, show);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, average, (gfx_sampler){0});
    scene_draw(&s, all);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_NEAR_PIXEL(15, 30, {255, 255, 255, 255});
    CHECK_NEAR_PIXEL(16, 30, {188, 188, 188, 128}); // Half the light, encoded.
    CHECK_NEAR_PIXEL(17, 30, {0, 0, 0, 0});
    free(pixels);
  }
}

TEST(kept_depth_has_samples_too) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    if (!has_samples(&g)) continue;
    scene s;
    scene_open(&s, &g);
    gfx_texture samples = samples_target(&g, GFX_RGBA8), depth = samples_target(&g, GFX_DEPTH);
    gfx_texture first = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_texture second = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline p = samples_pipeline(&s, GFX_RGBA8, GFX_DEPTH, false);
    int near = scene_rect(&s, 0, 0, 16.5f, SIZE, 0.75f, RED);
    int far = scene_rect(&s, 0, 0, SIZE, SIZE, 0.25f, GREEN);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    gfx_pass_begin(
        g.gfx, &(gfx_pass_desc){
                   .color = samples, .depth = depth, .resolve = first, .keep_depth = true, .name = "first"});
    gfx_set_pipeline(g.gfx, p);
    scene_draw(&s, near);
    gfx_pass_end(g.gfx);
    // The same samples again, cleared, into another picture.
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = samples,
                                           .depth = depth,
                                           .resolve = second,
                                           .depth_load = GFX_LOAD_KEEP,
                                           .name = "second"});
    gfx_set_pipeline(g.gfx, p);
    scene_draw(&s, far);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, second);
    CHECK_NEAR_PIXEL(15, 30, {0, 0, 0, 0});
    CHECK_NEAR_PIXEL(16, 30, {0, 128, 0, 128});
    CHECK_NEAR_PIXEL(17, 30, {0, 255, 0, 255});
    free(pixels);
  }
}

// The samples alpha chooses take the whole colour and an alpha of 0. Cards may spread the choice over
// neighbouring pixels, so shares are compared as the average of a block.
TEST(alpha_chooses_samples) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    if (!has_samples(&g)) continue;
    scene s;
    scene_open(&s, &g);
    gfx_texture samples = samples_target(&g, GFX_RGBA8), depth = samples_target(&g, GFX_DEPTH);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline cut = samples_pipeline(&s, GFX_RGBA8, GFX_DEPTH, true);
    gfx_pipeline solid = samples_pipeline(&s, GFX_RGBA8, GFX_DEPTH, false);
    int quads[4];
    const uint8_t alphas[4] = {0, 128, 192, 255};
    for (int i = 0; i < 4; i++)
      quads[i] =
          scene_rect(&s, (float)i * 16, 0, (float)i * 16 + 16, 32, 0.75f, (rgba){255, 0, 0, alphas[i]});
    int behind = scene_rect(&s, 0, 16, SIZE, 32, 0.25f, (rgba){0, 255, 0, 0});
    int after = scene_rect(&s, 0, 48, SIZE, 64, 0.25f, (rgba){0, 0, 255, 77});
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = samples,
                                           .depth = depth,
                                           .resolve = target,
                                           .clear_color = {0, 0, 0, 1},
                                           .name = "samples"});
    gfx_set_pipeline(g.gfx, cut);
    for (int i = 0; i < 4; i++) scene_draw(&s, quads[i]);
    gfx_set_pipeline(g.gfx, solid);
    scene_draw(&s, behind); // Fills the samples left over: depth was only written where alpha chose.
    scene_draw(&s, after);  // Alpha no longer chooses anything.
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_NEAR_PIXEL(8, 8, {0, 0, 0, 255});
    CHECK_NEAR_PIXEL(8, 24, {0, 255, 0, 0});
    CHECK_NEAR_PIXEL(56, 8, {255, 0, 0, 0});
    CHECK_NEAR_PIXEL(56, 24, {255, 0, 0, 0});
    CHECK_NEAR_PIXEL(30, 56, {0, 0, 255, 77});
    for (uint32_t i = 1; i < 3; i++) {
      int red = 0, alpha = 0, wrong = 0;
      for (uint32_t y = 4; y < 12; y++)
        for (uint32_t x = i * 16 + 4; x < i * 16 + 12; x++) {
          rgba above = scene_pixel(pixels, SIZE, x, y), below = scene_pixel(pixels, SIZE, x, y + 16);
          red += above.r;
          alpha += above.a;
          wrong += abs(above.r + above.a - 255) > 1;
          wrong += abs(below.r + below.g - 255) > 1 || below.a != 0;
        }
      CHECK_NEAR(red / 64.0, alphas[i], 8);
      CHECK_NEAR(alpha / 64.0, 255 - alphas[i], 8);
      CHECK_INT(wrong, 0);
    }
    free(pixels);
  }
}
