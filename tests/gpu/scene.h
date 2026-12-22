// What the conformance tests share: quads, targets and reading pictures back.
#ifndef SPFX_TEST_GPU_SCENE_H
#define SPFX_TEST_GPU_SCENE_H

#include "gpu_backends.h"

#define SIZE 64u // Width and height of the usual target.

typedef struct rgba {
  uint8_t r, g, b, a;
} rgba;

typedef struct vertex {
  float x, y, z, w; // Clip space.
  float u, v;
  rgba color;
} vertex;

typedef enum scene_mode { SHOW_COLOR, SHOW_IMAGE, SHOW_POSITION, SHOW_ENCODED } scene_mode;

// Quads collected before a pass and drawn in it by number.
typedef struct scene {
  gpu_test *g;
  gfx_shader shader; // conformance.slang
  vertex vertices[256];
  uint16_t indices[384];
  int quads;
  gfx_slice vertex_slice, index_slice;
} scene;

void scene_open(scene *s, gpu_test *g);
gfx_texture scene_target(scene *s, uint32_t width, uint32_t height, gfx_format format);
gfx_texture scene_image(scene *s, uint32_t width, uint32_t height, gfx_format format, const void *pixels,
                        size_t bytes);
// A pipeline for conformance.slang and `vertex`, to change before creating it.
gfx_pipeline_desc scene_pipeline_desc(const scene *s, gfx_format color);
gfx_pipeline scene_pipeline(scene *s, gfx_format color);

// Counter-clockwise from the lower left corner, in clip space. Returns the quad's number.
int scene_quad(scene *s, float left, float bottom, float right, float top, float depth, rgba color);
// The same in pixels of a target of SIZE, +Y down. An image covers it upright.
int scene_rect(scene *s, float left, float top, float right, float bottom, float depth, rgba color);
void scene_uv(scene *s, int quad, float u0, float v0, float u1, float v1); // The upper left corner first.
void scene_stream(scene *s); // After the last quad, before the pass.
void scene_reset(scene *s);  // Forgets the quads.
void scene_show(scene *s, scene_mode mode);
void scene_draw(scene *s, int quad); // The caller sets the pipeline and textures.

// Asks for a readback, ends the frame and waits. free() the result, tight RGBA8 rows.
uint8_t *scene_finish(scene *s, gfx_texture target);
uint8_t *scene_wait(gpu_test *g, gfx_readback readback, uint32_t width, uint32_t height);
rgba scene_pixel(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y);

#define CHECK_PIXEL(g, pixels, width, x, y, ...)                                                             \
  check_pixel(__FILE__, __LINE__, g, pixels, width, x, y, (rgba)__VA_ARGS__)
void check_pixel(const char *file, int line, const gpu_test *g, const uint8_t *pixels, uint32_t width,
                 uint32_t x, uint32_t y, rgba expected);

#endif
