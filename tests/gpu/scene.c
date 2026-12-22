#include "gpu/scene.h"

#include "gen/test_shaders.h"

void scene_open(scene *s, gpu_test *g) {
  *s = (scene){.g = g};
  s->shader = gpu_shader(g, "conformance", spfx_shader_conformance, spfx_shader_conformance_size);
}

gfx_texture scene_target(scene *s, uint32_t width, uint32_t height, gfx_format format) {
  gfx_texture_desc desc = {
      .width = width, .height = height, .format = format, .target = true, .name = "target"};
  gfx_texture t = gfx_texture_create(s->g->gfx, &desc);
  CHECK(t.id != 0);
  return t;
}

gfx_texture scene_image(scene *s, uint32_t width, uint32_t height, gfx_format format, const void *pixels,
                        size_t bytes) {
  gfx_texture_desc desc = {.width = width, .height = height, .format = format, .name = "image"};
  gfx_texture t = gfx_texture_create(s->g->gfx, &desc);
  CHECK(gfx_texture_write(s->g->gfx, t, NULL, pixels, bytes));
  return t;
}

gfx_pipeline_desc scene_pipeline_desc(const scene *s, gfx_format color) {
  return (gfx_pipeline_desc){
      .shader = s->shader,
      .attributes = {{GFX_FLOAT4, 0, offsetof(vertex, x)},
                     {GFX_FLOAT2, 0, offsetof(vertex, u)},
                     {GFX_UBYTE4_NORM, 0, offsetof(vertex, color)}},
      .stride = {sizeof(vertex)},
      .color_format = color,
      .name = "conformance",
  };
}

gfx_pipeline scene_pipeline(scene *s, gfx_format color) {
  gfx_pipeline_desc desc = scene_pipeline_desc(s, color);
  gfx_pipeline p = gfx_pipeline_create(s->g->gfx, &desc);
  CHECK(p.id != 0);
  return p;
}

int scene_quad(scene *s, float left, float bottom, float right, float top, float depth, rgba color) {
  int n = s->quads++;
  vertex *v = &s->vertices[n * 4];
  const float x[4] = {left, right, right, left}, y[4] = {bottom, bottom, top, top};
  for (int i = 0; i < 4; i++) v[i] = (vertex){x[i], y[i], depth, 1, 0, 0, color};
  scene_uv(s, n, 0, 0, 1, 1);
  static const int corners[6] = {0, 1, 2, 0, 2, 3};
  for (int i = 0; i < 6; i++) s->indices[n * 6 + i] = (uint16_t)(n * 4 + corners[i]);
  return n;
}

int scene_rect(scene *s, float left, float top, float right, float bottom, float depth, rgba color) {
  const float half = SIZE / 2.0f;
  return scene_quad(s, left / half - 1, 1 - bottom / half, right / half - 1, 1 - top / half, depth, color);
}

void scene_uv(scene *s, int quad, float u0, float v0, float u1, float v1) {
  vertex *v = &s->vertices[quad * 4];
  v[0].u = v[3].u = u0;
  v[1].u = v[2].u = u1;
  v[2].v = v[3].v = v0;
  v[0].v = v[1].v = v1;
}

void scene_stream(scene *s) {
  size_t vertices = sizeof(vertex) * 4 * (size_t)s->quads, indices = sizeof(uint16_t) * 6 * (size_t)s->quads;
  void *v = gfx_stream(s->g->gfx, false, (uint32_t)vertices, &s->vertex_slice);
  void *i = gfx_stream(s->g->gfx, true, (uint32_t)indices, &s->index_slice);
  CHECK(v && i);
  if (v) memcpy(v, s->vertices, vertices);
  if (i) memcpy(i, s->indices, indices);
}

void scene_reset(scene *s) {
  s->quads = 0;
}

void scene_show(scene *s, scene_mode mode) {
  gfx_set_uniforms(s->g->gfx, 0, (float[4]){(float)mode}, 16);
}

void scene_draw(scene *s, int quad) {
  gfx_set_vertices(s->g->gfx, 0, s->vertex_slice);
  gfx_set_indices(s->g->gfx, s->index_slice, false);
  gfx_draw(s->g->gfx, (uint32_t)quad * 6, 6, 1);
}

uint8_t *scene_wait(gpu_test *g, gfx_readback readback, uint32_t width, uint32_t height) {
  uint32_t w, h;
  gfx_wait_idle(g->gfx);
  const uint8_t *pixels = gfx_readback_poll(g->gfx, readback, &w, &h);
  size_t bytes = (size_t)width * height * 4;
  uint8_t *copy = calloc(1, bytes);
  if (!copy) abort();
  if (!pixels || w != width || h != height)
    test_fail(__FILE__, __LINE__, "%s: no %u x %u picture came back (%u x %u).", g->name, width, height, w,
              h);
  else
    memcpy(copy, pixels, bytes);
  gfx_readback_release(g->gfx, readback);
  return copy;
}

uint8_t *scene_finish(scene *s, gfx_texture target) {
  gfx_texture_desc desc;
  CHECK(gfx_texture_info(s->g->gfx, target, &desc));
  gfx_readback readback = gfx_readback_request(s->g->gfx, target);
  CHECK(gfx_frame_end(s->g->gfx));
  return scene_wait(s->g, readback, desc.width, desc.height);
}

rgba scene_pixel(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y) {
  const uint8_t *p = pixels + ((size_t)y * width + x) * 4;
  return (rgba){p[0], p[1], p[2], p[3]};
}

void check_pixel(const char *file, int line, const gpu_test *g, const uint8_t *pixels, uint32_t width,
                 uint32_t x, uint32_t y, rgba e) {
  rgba a = scene_pixel(pixels, width, x, y);
  if (a.r != e.r || a.g != e.g || a.b != e.b || a.a != e.a)
    test_fail(file, line, "%s: pixel %u, %u is %d %d %d %d, expected %d %d %d %d", g->name, x, y, a.r, a.g,
              a.b, a.a, e.r, e.g, e.b, e.a);
}
