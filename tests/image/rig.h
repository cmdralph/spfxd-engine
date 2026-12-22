// Draws render lists on every graphics backend and looks at single pixels. The expected colours follow from
// the scene and the lighting formula, so no stored pictures are needed. Whatever a test draws is also
// compared between the backends.
#ifndef IMAGE_RIG_H
#define IMAGE_RIG_H

#include "render/render.h"
#include "test.h"

#define RIG_PICTURES 8

typedef struct rig_picture {
  uint8_t *pixels; // RGBA8, top row first.
  uint32_t width, height;
} rig_picture;

typedef struct rig {
  const char *test, *backend;
  gfx_device *gfx;
  rnd_renderer *renderer;
  rnd_list *list; // The renderer's own.
  gfx_texture target;
  uint32_t width, height;
  rig_picture pictures[RIG_PICTURES];
  int picture_count;
  bool exact;    // The backends must agree on every byte.
  int reports;   // Diagnostics the renderer filed so far.
  int expected;  // How many the test provokes, those of gfx included.
  char code[64]; // The last one's code.
} rig;

// Runs the body once per backend, then compares the pictures.
#define IMAGE_TEST(name)                                                                                     \
  static void image_##name(rig *t);                                                                          \
  TEST(name) {                                                                                               \
    rig_run(#name, image_##name);                                                                            \
  }                                                                                                          \
  static void image_##name(rig *t)
void rig_run(const char *name, void (*body)(rig *t));

// Sets the size of the target and empties the list. The camera is orthographic and shows one metre per pixel,
// with the world's origin in the lower left corner.
void rig_reset(rig *t, uint32_t width, uint32_t height, const rnd_environment *environment);
rnd_camera rig_camera(uint32_t width, uint32_t height);
// Draws the list into the whole target and reads the picture back.
void rig_draw(rig *t);
// The same in steps, for several views.
void rig_begin(rig *t, uint32_t width, uint32_t height);
void rig_view(rig *t, rnd_list *list, int32_t x, int32_t y, uint32_t width, uint32_t height, bool clear);
void rig_end(rig *t);
// How often this backend's device and renderer have asked for memory so far.
long long rig_allocations(const rig *t);

// The last picture's pixel.
const uint8_t *rig_pixel(const rig *t, int x, int y);
void rig_check(const char *file, int line, rig *t, int x, int y, spfx_color expected, float tolerance);
// Compares a pixel with an sRGB colour, 0 to 255 per channel, off by at most `tolerance`.
#define CHECK_PIXEL(x, y, r, g, b, tolerance)                                                                \
  rig_check(__FILE__, __LINE__, t, x, y, (spfx_color){(r), (g), (b), 255}, tolerance)
#define CHECK_LINEAR(x, y, light, tolerance)                                                                 \
  rig_check(__FILE__, __LINE__, t, x, y, rig_encode(light), tolerance)

spfx_color rig_encode(spfx_vec3 linear); // Linear light to sRGB, 0 to 255.
float rig_to_linear(float srgb);         // One channel, 0 to 1.

// Writes a picture into SPFX_TEST_OUTPUT as <name>.bmp.
void rig_save(const char *name, const rig_picture *picture);

// ---- Things to draw ----

// A colour image of one layer. Freed with the test.
gfx_texture rig_image(rig *t, uint32_t width, uint32_t height, const uint8_t *rgba);
gfx_texture rig_solid(rig *t, uint32_t rgb);
// A layer sprite that covers the pixels from (x, y), counted from the top left, on layer 0. White and unlit;
// change what it returns.
rnd_sprite *rig_sprite(rig *t, gfx_texture image, float x, float y, float width, float height);

typedef struct rig_model {
  gfx_buffer vertices, indices;
  uint32_t index_count;
} rig_model;
rig_model rig_model_make(rig *t, const spfx_mesh_vertex *vertices, int vertex_count, const uint16_t *indices,
                         int index_count);
// A square from -1 to 1 in x and y, facing +Z, with uv (0, 0) at its top left.
rig_model rig_quad(rig *t);
rnd_mesh *rig_mesh(rig *t, const rig_model *model, const spfx_mat4 *transform);
spfx_mat4 rig_trs(spfx_vec3 position, spfx_quat rotation, spfx_vec3 scale);
rnd_light *rig_light(rig *t, rnd_light light);

// ---- The lighting formula, written a second time ----

typedef struct rig_surface {
  spfx_vec3 albedo, position, normal;
  float roughness, metallic;
} rig_surface;
// Light from one direction: Lambert and GGX. `to_eye` and `to_light` have length 1.
spfx_vec3 rig_shade(const rig_surface *s, spfx_vec3 to_eye, spfx_vec3 to_light, spfx_vec3 radiance);
// Light from one point or spot light.
spfx_vec3 rig_shade_light(const rig_surface *s, spfx_vec3 to_eye, const rnd_light *light);
float rig_falloff(float distance, float range);

#endif
