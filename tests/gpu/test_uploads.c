// Data on its way to the GPU: a draw must see what was written before it and nothing that came later, with
// several frames under way and whatever the size of the write.
#include "gen/test_shaders.h"
#include "gpu_backends.h"
#include "test.h"

#include <stdlib.h>

enum { SIZE = 8 };

typedef struct scene {
  gfx_device *gfx;
  gfx_shader shader;
  gfx_pipeline pipeline;
  gfx_buffer corners, places, indices;
  gfx_texture target, image;
} scene;

static const float left[4] = {0.5f, 1, -0.5f, 0}, right[4] = {0.5f, 1, 0.5f, 0}, full[4] = {1, 1, 0, 0};
static const float white[4] = {1, 1, 1, 1};
static const uint8_t opaque[4] = {255, 255, 255, 255}, red[4] = {255, 0, 0, 255}, green[4] = {0, 255, 0, 255};

static void scene_open(scene *s, gpu_test *test) {
  gfx_device *gfx = test->gfx;
  static const float corners[8] = {-1, -1, 1, -1, 1, 1, -1, 1};
  static const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
  *s = (scene){.gfx = gfx};
  s->shader = gpu_shader(test, "patch", spfx_shader_patch, spfx_shader_patch_size);
  s->pipeline =
      gfx_pipeline_create(gfx, &(gfx_pipeline_desc){.shader = s->shader,
                                                    .attributes = {{GFX_FLOAT2, 0, 0}, {GFX_FLOAT4, 1, 0}},
                                                    .stride = {8, 16},
                                                    .color_format = GFX_RGBA8,
                                                    .name = "patch"});
  s->corners = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof corners, .name = "corners"});
  s->places = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 16, .name = "places"});
  s->indices =
      gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof indices, .index = true, .name = "indices"});
  s->target = gfx_texture_create(
      gfx, &(gfx_texture_desc){
               .width = SIZE, .height = SIZE, .format = GFX_RGBA8, .target = true, .name = "target"});
  s->image = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = 1, .height = 1, .format = GFX_RGBA8, .name = "image"});
  CHECK(s->pipeline.id && s->corners.id && s->places.id && s->indices.id && s->target.id && s->image.id);
  CHECK(gfx_buffer_write(gfx, s->corners, 0, corners, sizeof corners));
  CHECK(gfx_buffer_write(gfx, s->indices, 0, indices, sizeof indices));
  CHECK(gfx_buffer_write(gfx, s->places, 0, full, sizeof full));
  CHECK(gfx_texture_write(gfx, s->image, NULL, opaque, 4));
}

static void scene_close(scene *s) {
  gfx_texture_destroy(s->gfx, s->image);
  gfx_texture_destroy(s->gfx, s->target);
  gfx_buffer_destroy(s->gfx, s->indices);
  gfx_buffer_destroy(s->gfx, s->places);
  gfx_buffer_destroy(s->gfx, s->corners);
  gfx_pipeline_destroy(s->gfx, s->pipeline);
  gfx_shader_destroy(s->gfx, s->shader);
}

static void draw(scene *s, gfx_load load, gfx_slice places, const float tint[4]) {
  gfx_pass_begin(s->gfx, &(gfx_pass_desc){.color = s->target, .color_load = load, .name = "patch"});
  gfx_set_pipeline(s->gfx, s->pipeline);
  gfx_set_vertices(s->gfx, 0, (gfx_slice){s->corners, 0});
  gfx_set_vertices(s->gfx, 1, places);
  gfx_set_indices(s->gfx, (gfx_slice){s->indices, 0}, false);
  gfx_set_texture(s->gfx, GFX_FRAGMENT, 0, s->image, (gfx_sampler){0});
  gfx_set_uniforms(s->gfx, 0, tint, 16);
  gfx_draw(s->gfx, 0, 6, 1);
  gfx_pass_end(s->gfx);
}

// Checks one pixel in the left half and one in the right half, then lets go of the readback.
static void check_halves(gfx_device *gfx, gfx_readback readback, const uint8_t want_left[4],
                         const uint8_t want_right[4]) {
  uint32_t width = 0, height = 0;
  const uint8_t *pixels = gfx_readback_poll(gfx, readback, &width, &height);
  CHECK(pixels != NULL);
  if (pixels) {
    CHECK_INT(width, SIZE);
    CHECK_INT(height, SIZE);
    const uint8_t *row = pixels + (size_t)4 * SIZE * (SIZE / 2);
    for (int i = 0; i < 4; i++) {
      CHECK_INT(row[4 + i], want_left[i]);
      CHECK_INT(row[4 * (SIZE - 2) + i], want_right[i]);
    }
  }
  gfx_readback_release(gfx, readback);
}

// The same buffer and texture are written before each of two draws in one frame.
static void check_rewrite_between_draws(gpu_test *test) {
  gfx_device *gfx = test->gfx;
  scene s;
  scene_open(&s, test);
  for (int frame = 0; frame < 4; frame++) {
    CHECK(gfx_frame_begin(gfx));
    CHECK(gfx_buffer_write(gfx, s.places, 0, left, sizeof left));
    CHECK(gfx_texture_write(gfx, s.image, &(gfx_region){.discard = true}, red, 4));
    draw(&s, GFX_LOAD_CLEAR, (gfx_slice){s.places, 0}, white);
    CHECK(gfx_buffer_write(gfx, s.places, 0, right, sizeof right));
    CHECK(gfx_texture_write(gfx, s.image, &(gfx_region){.discard = frame & 1}, green, 4));
    draw(&s, GFX_LOAD_KEEP, (gfx_slice){s.places, 0}, white);
    gfx_readback readback = gfx_readback_request(gfx, s.target);
    CHECK(gfx_frame_end(gfx));
    gfx_wait_idle(gfx);
    check_halves(gfx, readback, red, green);
  }
  scene_close(&s);
}

// Every frame draws something else from the stream, and nobody waits until all of them are submitted.
static void check_frames_in_flight(gpu_test *test) {
  gfx_device *gfx = test->gfx;
  enum { FRAMES = 7 };
  scene s;
  scene_open(&s, test);
  gfx_readback readbacks[FRAMES];
  for (int frame = 0; frame < FRAMES; frame++) {
    CHECK(gfx_frame_begin(gfx));
    const float *halves[2] = {frame & 1 ? left : right, frame & 1 ? right : left};
    const float tint[4] = {(float)(frame + 1) / 255, 0, 0, 1};
    gfx_slice slices[2];
    for (int i = 0; i < 2; i++) {
      float *place = gfx_stream(gfx, false, 16, &slices[i]);
      CHECK(place != NULL);
      if (!place) return;
      memcpy(place, halves[i], 16);
      draw(&s, i ? GFX_LOAD_KEEP : GFX_LOAD_CLEAR, slices[i], white);
    }
    // What was streamed first is still there after more was streamed.
    draw(&s, GFX_LOAD_KEEP, slices[0], tint);
    readbacks[frame] = gfx_readback_request(gfx, s.target);
    CHECK(gfx_frame_end(gfx));
  }
  gfx_wait_idle(gfx);
  for (int frame = 0; frame < FRAMES; frame++) {
    uint8_t tinted[4] = {(uint8_t)(frame + 1), 0, 0, 255};
    check_halves(gfx, readbacks[frame], frame & 1 ? tinted : opaque, frame & 1 ? opaque : tinted);
  }
  scene_close(&s);
}

// Far more data than any staging memory holds, in large and in small pieces. The last write wins.
static void check_loading(gpu_test *test) {
  gfx_device *gfx = test->gfx;
  enum { EDGE = 1024, LARGE = 24, SMALL = 600, ROWS = 32 };
  scene s;
  scene_open(&s, test);
  gfx_texture big = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = EDGE, .height = EDGE, .format = GFX_RGBA8, .name = "big"});
  size_t bytes = (size_t)EDGE * EDGE * 4;
  uint8_t *pixels = malloc(bytes);
  CHECK(big.id && pixels);
  if (pixels) {
    for (int i = 0; i < LARGE; i++) {
      memset(pixels, i, bytes);
      CHECK(gfx_texture_write(gfx, big, NULL, pixels, bytes));
    }
    memset(pixels, 255, bytes);
    for (int i = 0; i < SMALL; i++)
      CHECK(gfx_texture_write(gfx, big, &(gfx_region){.y = (uint32_t)(i * ROWS) % EDGE, .height = ROWS},
                              pixels, (size_t)EDGE * ROWS * 4));
  }
  free(pixels);
  gfx_texture_destroy(gfx, s.image);
  s.image = big;
  CHECK(gfx_frame_begin(gfx));
  draw(&s, GFX_LOAD_CLEAR, (gfx_slice){s.places, 0}, white);
  gfx_readback readback = gfx_readback_request(gfx, s.target);
  CHECK(gfx_frame_end(gfx));
  gfx_wait_idle(gfx);
  check_halves(gfx, readback, opaque, opaque);
  scene_close(&s);
}

// Destroying something the GPU still reads is safe, also in the frame that uses it.
static void check_destroy_in_use(gpu_test *test) {
  gfx_device *gfx = test->gfx;
  scene s;
  scene_open(&s, test);
  CHECK(gfx_frame_begin(gfx));
  draw(&s, GFX_LOAD_CLEAR, (gfx_slice){s.places, 0}, white);
  gfx_readback readback = gfx_readback_request(gfx, s.target);
  scene_close(&s);
  CHECK(gfx_frame_end(gfx));
  gfx_wait_idle(gfx);
  check_halves(gfx, readback, opaque, opaque);
}

TEST(a_draw_reads_what_was_written_before_it) {
  for (gpu_test g = {0}; gpu_next(&g);) check_rewrite_between_draws(&g);
}

TEST(frames_in_flight_keep_their_own_data) {
  for (gpu_test g = {0}; gpu_next(&g);) check_frames_in_flight(&g);
}

TEST(loading_more_than_staging_holds) {
  for (gpu_test g = {0}; gpu_next(&g);) check_loading(&g);
}

TEST(destroying_what_the_gpu_reads) {
  for (gpu_test g = {0}; gpu_next(&g);) check_destroy_in_use(&g);
}
