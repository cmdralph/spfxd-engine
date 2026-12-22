// The conventions at the top of gfx.h, checked by drawing. gpu_backends.h explains which backends run and how
// SPFX_GPU_TESTS chooses them. The pictures in tests/references/gpu-*.png were computed from the conventions,
// not taken from a backend, and must match exactly.
#include "gpu/scene.h"
#include "image_compare.h"

#define RED     ((rgba){255, 0, 0, 255})
#define GREEN   ((rgba){0, 255, 0, 255})
#define BLUE    ((rgba){0, 0, 255, 255})
#define YELLOW  ((rgba){255, 255, 0, 255})
#define MAGENTA ((rgba){255, 0, 255, 255})
#define WHITE   ((rgba){255, 255, 255, 255})

#define CHECK_EXACT(name, pixels) CHECK_IMAGE(name, pixels, (int)SIZE, (int)SIZE, 0, 0)

static const float black[4] = {0, 0, 0, 1};

static void begin(gfx_device *gfx, gfx_texture color, const float clear[4]) {
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = color,
                                       .clear_color = {clear[0], clear[1], clear[2], clear[3]},
                                       .name = "conventions"});
}

TEST(clip_space_and_winding) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline cull[3];
    for (int i = 0; i < 3; i++) {
      gfx_pipeline_desc desc = scene_pipeline_desc(&s, GFX_RGBA8);
      desc.cull = (gfx_cull)i;
      cull[i] = gfx_pipeline_create(g.gfx, &desc);
    }
    // Swapping left and right turns a quad clockwise.
    int upper_left = scene_quad(&s, -1, 0, 0, 1, 0.5f, RED);
    int hidden_front = scene_quad(&s, -1, 0, 0, 1, 0.5f, WHITE);
    int hidden_back = scene_quad(&s, 1, 0, 0, 1, 0.5f, WHITE);
    int lower_left = scene_quad(&s, 0, -1, -1, 0, 0.5f, GREEN);
    int lower_right = scene_quad(&s, 0.75f, -1, 0, -0.25f, 0.5f, BLUE);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, cull[GFX_CULL_BACK]);
    scene_draw(&s, upper_left);
    scene_draw(&s, hidden_back);
    gfx_set_pipeline(g.gfx, cull[GFX_CULL_FRONT]);
    scene_draw(&s, hidden_front);
    scene_draw(&s, lower_left);
    gfx_set_pipeline(g.gfx, cull[GFX_CULL_NONE]);
    scene_draw(&s, lower_right);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_EXACT("gpu-clip", pixels);
    free(pixels);
  }
}

TEST(depth_is_reversed) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_texture depth = scene_target(&s, SIZE, SIZE, GFX_DEPTH);
    gfx_pipeline_desc desc = scene_pipeline_desc(&s, GFX_RGBA8);
    desc.depth_format = GFX_DEPTH;
    desc.depth = GFX_DEPTH_TEST_WRITE;
    gfx_pipeline write = gfx_pipeline_create(g.gfx, &desc);
    desc.depth = GFX_DEPTH_TEST;
    gfx_pipeline test = gfx_pipeline_create(g.gfx, &desc);

    scene_rect(&s, 0, 0, 16, 64, 0.75f, RED);
    scene_rect(&s, 0, 16, 16, 48, 0.25f, GREEN); // Farther: hidden.
    scene_rect(&s, 16, 0, 32, 64, 0.25f, GREEN);
    scene_rect(&s, 16, 16, 32, 48, 0.75f, RED); // Nearer: covers.
    scene_rect(&s, 32, 0, 48, 64, 0.5f, RED);
    scene_rect(&s, 32, 32, 48, 64, 0.5f, BLUE);    // Equal: covers.
    scene_rect(&s, 48, 0, 64, 8, 1, RED);          // On the near plane.
    scene_rect(&s, 48, 8, 64, 16, 0, GREEN);       // On the far plane.
    scene_rect(&s, 48, 16, 64, 24, 1.25f, WHITE);  // In front of the near plane: clipped.
    scene_rect(&s, 48, 24, 64, 32, -0.25f, WHITE); // Behind the far plane: clipped.
    int far = scene_rect(&s, 48, 32, 64, 40, 0.5f, YELLOW);
    for (int i = 0; i < 4; i++) { // The same place with w = 2, as a perspective camera makes it.
      vertex *v = &s.vertices[far * 4 + i];
      *v = (vertex){v->x * 2, v->y * 2, v->z * 2, 2, 0, 0, YELLOW};
    }
    scene_rect(&s, 48, 32, 64, 40, 0.4f, GREEN); // Hidden, if depth is z / w.
    scene_rect(&s, 48, 48, 64, 56, 0.6f, RED);
    int written = s.quads;
    scene_rect(&s, 48, 40, 64, 48, 0.9f, WHITE); // Tests without writing...
    scene_rect(&s, 56, 40, 64, 48, 0.1f, RED);   // ...so this covers it.
    int first_pass = s.quads;
    scene_rect(&s, 48, 48, 64, 64, 0.5f, GREEN); // Meets the depth the first pass kept.
    int second_pass = s.quads;
    scene_rect(&s, 0, 0, 16, 8, 0.4f, MAGENTA); // Behind the depth the third pass clears to.
    scene_rect(&s, 0, 56, 16, 64, 0.6f, MAGENTA);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = target,
                                           .depth = depth,
                                           .clear_color = {0, 0, 0, 1},
                                           .keep_depth = true,
                                           .name = "first"});
    gfx_set_pipeline(g.gfx, write);
    for (int i = 0; i < written; i++) scene_draw(&s, i);
    gfx_set_pipeline(g.gfx, test);
    for (int i = written; i < first_pass; i++) scene_draw(&s, i);
    gfx_pass_end(g.gfx);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = target,
                                           .depth = depth,
                                           .color_load = GFX_LOAD_KEEP,
                                           .depth_load = GFX_LOAD_KEEP,
                                           .name = "second"});
    gfx_set_pipeline(g.gfx, test); // Writes no depth, but the clear of the next pass must.
    for (int i = first_pass; i < second_pass; i++) scene_draw(&s, i);
    gfx_pass_end(g.gfx);
    gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = target,
                                           .depth = depth,
                                           .color_load = GFX_LOAD_KEEP,
                                           .clear_depth = 0.5f,
                                           .name = "third"});
    gfx_set_pipeline(g.gfx, write);
    for (int i = second_pass; i < s.quads; i++) scene_draw(&s, i);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_EXACT("gpu-depth", pixels);
    free(pixels);
  }
}

TEST(viewport_and_scissor_start_at_the_top_left) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int red = scene_quad(&s, -1, -1, 1, 1, 0.5f, RED), green = scene_quad(&s, -1, -1, 1, 1, 0.5f, GREEN);
    int blue = scene_quad(&s, -1, -1, 1, 1, 0.5f, BLUE), white = scene_quad(&s, -1, -1, 1, 1, 0.5f, WHITE);
    int left = scene_quad(&s, -1, -1, 0, 1, 0.5f, MAGENTA), upper = scene_quad(&s, 0, 0, 1, 1, 0.5f, YELLOW);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_viewport(g.gfx, 8, 4, 16, 24);
    scene_draw(&s, red);
    gfx_viewport(g.gfx, 40, 30, 24, 20); // Touches the right edge.
    scene_draw(&s, blue);
    gfx_viewport(g.gfx, 0, 32, 32, 32); // Touches the left and lower ones.
    scene_draw(&s, left);
    scene_draw(&s, upper);
    gfx_viewport(g.gfx, 0, 0, SIZE, SIZE);
    gfx_scissor(g.gfx, 30, 10, 20, 10);
    scene_draw(&s, green);
    gfx_scissor(g.gfx, -5, 60, 10, 10);
    scene_draw(&s, white);
    gfx_scissor(g.gfx, 20, 64, 10, 10); // Outside.
    scene_draw(&s, red);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_EXACT("gpu-viewport", pixels);
    free(pixels);
  }
}

TEST(a_clear_ignores_the_last_scissor) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int red = scene_quad(&s, -1, -1, 1, 1, 0.5f, RED);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_viewport(g.gfx, 4, 4, 4, 4);
    gfx_scissor(g.gfx, 4, 4, 4, 4);
    scene_draw(&s, red);
    gfx_pass_end(g.gfx);
    begin(g.gfx, target, (float[4]){0, 0, 1, 1});
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_PIXEL(&g, pixels, SIZE, 0, 0, {0, 0, 255, 255});
    CHECK_PIXEL(&g, pixels, SIZE, 5, 5, {0, 0, 255, 255});
    CHECK_PIXEL(&g, pixels, SIZE, 63, 63, {0, 0, 255, 255});
    free(pixels);
  }
}

TEST(fragment_position_counts_from_the_top_left) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, 37, 21, GFX_RGBA8);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int quad = scene_quad(&s, -1, -1, 1, 1, 0.5f, RED);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_POSITION);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, pipeline);
    scene_draw(&s, quad);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    for (uint32_t y = 0; y < 21; y++)
      for (uint32_t x = 0; x < 37; x++) CHECK_PIXEL(&g, pixels, 37, x, y, {(uint8_t)x, (uint8_t)y, 0, 255});
    free(pixels);
  }
}

TEST(pictures_are_upright_from_upload_and_from_targets) {
  rgba picture[16]; // Without any symmetry.
  for (int i = 0; i < 16; i++) {
    int x = i % 4, y = i / 4;
    picture[i] = (rgba){(uint8_t)(15 + 60 * x), (uint8_t)(15 + 60 * y), (uint8_t)(200 - 20 * (x + y)), 255};
  }
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture image = scene_image(&s, 4, 4, GFX_RGBA8, picture, sizeof picture);
    gfx_texture first = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_texture second = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int whole = scene_rect(&s, 0, 0, 32, 32, 0.5f, WHITE), part = scene_rect(&s, 32, 0, 48, 16, 0.5f, WHITE);
    int repeated = scene_rect(&s, 0, 32, 32, 64, 0.5f, WHITE);
    int clamped = scene_rect(&s, 32, 32, 64, 64, 0.5f, WHITE);
    int copy = scene_rect(&s, 0, 0, 64, 64, 0.5f, WHITE);
    scene_uv(&s, part, 0.25f, 0.5f, 0.75f, 1);
    scene_uv(&s, repeated, 0, 0, 2, 2);
    scene_uv(&s, clamped, -0.5f, -0.5f, 1.5f, 1.5f);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_IMAGE);
    begin(g.gfx, first, black);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, image, (gfx_sampler){0});
    scene_draw(&s, whole);
    scene_draw(&s, part);
    scene_draw(&s, clamped);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, image, (gfx_sampler){.repeat = true});
    scene_draw(&s, repeated);
    gfx_pass_end(g.gfx);
    // A target that is sampled shows the same picture.
    begin(g.gfx, second, (float[4]){1, 1, 1, 1});
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, first, (gfx_sampler){0});
    scene_draw(&s, copy);
    gfx_pass_end(g.gfx);
    gfx_readback direct = gfx_readback_request(g.gfx, first);
    uint8_t *sampled = scene_finish(&s, second), *drawn = scene_wait(&g, direct, SIZE, SIZE);
    CHECK_EXACT("gpu-picture", drawn);
    CHECK_EXACT("gpu-picture", sampled);
    free(sampled);
    free(drawn);
  }
}

TEST(linear_sampling_weighs_neighbours) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    const rgba two[2] = {{0, 128, 0, 255}, {128, 0, 0, 255}};
    gfx_texture image = scene_image(&s, 2, 1, GFX_RGBA8, two, sizeof two);
    gfx_texture target = scene_target(&s, 4, 1, GFX_RGBA8);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int quad = scene_quad(&s, -1, -1, 1, 1, 0.5f, WHITE);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_IMAGE);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, image, (gfx_sampler){.linear = true});
    scene_draw(&s, quad);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_PIXEL(&g, pixels, 4, 0, 0, {0, 128, 0, 255});
    CHECK_PIXEL(&g, pixels, 4, 1, 0, {32, 96, 0, 255});
    CHECK_PIXEL(&g, pixels, 4, 2, 0, {96, 32, 0, 255});
    CHECK_PIXEL(&g, pixels, 4, 3, 0, {128, 0, 0, 255});
    free(pixels);
  }
}

TEST(blending_is_premultiplied) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline opaque = scene_pipeline(&s, GFX_RGBA8);
    gfx_pipeline_desc desc = scene_pipeline_desc(&s, GFX_RGBA8);
    desc.blend = true;
    gfx_pipeline blend = gfx_pipeline_create(g.gfx, &desc);
    int white = scene_rect(&s, 0, 0, 32, 64, 0.5f, WHITE);
    int half = scene_rect(&s, 0, 0, 64, 16, 0.5f, (rgba){64, 32, 16, 128});
    int add = scene_rect(&s, 0, 16, 64, 32, 0.5f, (rgba){50, 60, 70, 0});
    int cover = scene_rect(&s, 0, 32, 64, 48, 0.5f, (rgba){10, 20, 30, 255});
    int raw = scene_rect(&s, 0, 48, 64, 64, 0.5f, (rgba){10, 20, 30, 40});
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, opaque);
    scene_draw(&s, white);
    gfx_set_pipeline(g.gfx, blend);
    scene_draw(&s, half);
    scene_draw(&s, add);
    scene_draw(&s, cover);
    gfx_set_pipeline(g.gfx, opaque);
    scene_draw(&s, raw);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_EXACT("gpu-blend", pixels);
    free(pixels);
  }
}

static double to_linear(double c) {
  return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

TEST(srgb_images_and_targets) {
  rgba ramp[256];
  for (int i = 0; i < 256; i++)
    ramp[i] = (rgba){(uint8_t)i, (uint8_t)(255 - i), (uint8_t)(i ^ 85), (uint8_t)i};
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture image = scene_image(&s, 256, 1, GFX_RGBA8_SRGB, ramp, sizeof ramp);
    gfx_texture encoded = scene_target(&s, 256, 1, GFX_RGBA8);   // Encoded by the shader.
    gfx_texture linear = scene_target(&s, 256, 1, GFX_RGBA8);    // What the sampler returns.
    gfx_texture srgb = scene_target(&s, 256, 1, GFX_RGBA8_SRGB); // Encoded by the target.
    gfx_texture back = scene_target(&s, 256, 1, GFX_RGBA8);
    gfx_texture mixed = scene_target(&s, 256, 1, GFX_RGBA8_SRGB);
    gfx_texture mixed_back = scene_target(&s, 256, 1, GFX_RGBA8);
    gfx_pipeline plain = scene_pipeline(&s, GFX_RGBA8), to_srgb = scene_pipeline(&s, GFX_RGBA8_SRGB);
    gfx_pipeline_desc desc = scene_pipeline_desc(&s, GFX_RGBA8_SRGB);
    desc.blend = true;
    gfx_pipeline blend = gfx_pipeline_create(g.gfx, &desc);
    int quad = scene_quad(&s, -1, -1, 1, 1, 0.5f, WHITE);
    int veil = scene_quad(&s, 0, -1, 1, 1, 0.5f, (rgba){0, 0, 0, 128}); // The right half.
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    // Clear colours are linear, and blending happens in linear light.
    begin(g.gfx, mixed, (float[4]){0.25f, 0.5f, 1, 1});
    scene_show(&s, SHOW_COLOR);
    gfx_set_pipeline(g.gfx, blend);
    scene_draw(&s, veil);
    gfx_pass_end(g.gfx);
    const struct {
      gfx_texture from, to;
      gfx_pipeline pipeline;
      scene_mode mode;
    } steps[] = {{image, encoded, plain, SHOW_ENCODED},
                 {image, linear, plain, SHOW_IMAGE},
                 {image, srgb, to_srgb, SHOW_IMAGE},
                 {srgb, back, plain, SHOW_ENCODED},
                 {mixed, mixed_back, plain, SHOW_IMAGE}};
    for (int i = 0; i < 5; i++) {
      begin(g.gfx, steps[i].to, black);
      scene_show(&s, steps[i].mode);
      gfx_set_pipeline(g.gfx, steps[i].pipeline);
      gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, steps[i].from, (gfx_sampler){0});
      scene_draw(&s, quad);
      gfx_pass_end(g.gfx);
    }
    gfx_readback readback[3] = {gfx_readback_request(g.gfx, encoded), gfx_readback_request(g.gfx, linear),
                                gfx_readback_request(g.gfx, back)};
    uint8_t *mix = scene_finish(&s, mixed_back), *p[3];
    for (int i = 0; i < 3; i++) p[i] = scene_wait(&g, readback[i], 256, 1);
    for (uint32_t i = 0; i < 256; i++) {
      // Every value of every channel survives decoding and encoding, in the shader and in the target.
      CHECK_PIXEL(&g, p[0], 256, i, 0, {ramp[i].r, ramp[i].g, ramp[i].b, ramp[i].a});
      CHECK_PIXEL(&g, p[2], 256, i, 0, {ramp[i].r, ramp[i].g, ramp[i].b, ramp[i].a});
      rgba l = scene_pixel(p[1], 256, i, 0);
      CHECK_NEAR(l.r, to_linear(ramp[i].r / 255.0) * 255, 1);
      CHECK_NEAR(l.g, to_linear(ramp[i].g / 255.0) * 255, 1);
      CHECK_INT(l.a, ramp[i].a); // Alpha is never converted.
    }
    rgba clear = scene_pixel(mix, 256, 0, 0), veiled = scene_pixel(mix, 256, 255, 0);
    CHECK_NEAR(clear.r, 0.25 * 255, 1);
    CHECK_NEAR(clear.g, 0.5 * 255, 1);
    CHECK_INT(clear.b, 255);
    CHECK_NEAR(veiled.g, 0.5 * 127, 1);
    CHECK_NEAR(veiled.b, 127, 1);
    for (int i = 0; i < 3; i++) free(p[i]);
    free(mix);
  }
}

TEST(float_targets_hold_more_than_one) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    if (!gfx_get_caps(g.gfx)->hdr_target) continue;
    scene s;
    scene_open(&s, &g);
    gfx_texture hdr = scene_target(&s, SIZE, SIZE, GFX_RGBA16F);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline_desc desc = scene_pipeline_desc(&s, GFX_RGBA16F);
    desc.blend = true;
    gfx_pipeline add = gfx_pipeline_create(g.gfx, &desc), plain = scene_pipeline(&s, GFX_RGBA8);
    int light = scene_quad(&s, -1, -1, 1, 1, 0.5f, (rgba){255, 51, 0, 0});
    int dimmed = scene_quad(&s, -1, -1, 1, 1, 0.5f, (rgba){51, 51, 51, 255});
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_COLOR);
    begin(g.gfx, hdr, black);
    gfx_set_pipeline(g.gfx, add);
    for (int i = 0; i < 3; i++) scene_draw(&s, light);
    gfx_pass_end(g.gfx);
    scene_show(&s, SHOW_IMAGE);
    begin(g.gfx, target, black);
    gfx_set_pipeline(g.gfx, plain);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, hdr, (gfx_sampler){.linear = true});
    scene_draw(&s, dimmed);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    rgba p = scene_pixel(pixels, SIZE, 9, 9);
    CHECK_NEAR(p.r, 153, 1); // Three times full light, a fifth of it shown.
    CHECK_NEAR(p.g, 31, 1);
    CHECK_INT(p.a, 255);
    free(pixels);
  }
}
