// What the tests of the graphics device share: a device that writes down what it is told, with one of each
// thing that a draw needs.
#ifndef GFX_KIT_H
#define GFX_KIT_H

#include "gfx/recording.h"
#include "test.h"

// What one draw needs, made with names so that messages can be checked.
typedef struct kit {
  recording r;
  gfx_device *gfx;
  gfx_buffer vertices, instances, indices;  // Objects #1 to #3.
  gfx_texture target, depth, image, layers; // #4 to #7.
  gfx_shader shader;                        // #8
  gfx_pipeline pipeline;                    // #9
} kit;

static inline gfx_shader_desc shader_desc(void) {
  gfx_shader_desc d = {.vertex = {.code = "v", .bytes = 2, .uniform_count = 1},
                       .fragment = {.code = "f", .bytes = 2, .texture_count = 2},
                       .name = "picture"};
  d.fragment.texture_kinds[0] = SPFX_SHADER_TEXTURE_2D;
  d.fragment.texture_kinds[1] = SPFX_SHADER_TEXTURE_2D_ARRAY;
  return d;
}

static inline gfx_pipeline_desc pipeline_desc(gfx_shader shader) {
  return (gfx_pipeline_desc){.shader = shader,
                             .attributes = {{GFX_FLOAT2, 0, 0}, {GFX_FLOAT4, 1, 0}},
                             .stride = {8, 16},
                             .color_format = GFX_RGBA8,
                             .name = "sprites"};
}

static inline void kit_open(kit *k) {
  gfx_device *gfx = k->gfx = recording_open(&k->r);
  k->vertices = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 32, .name = "corners"});
  k->instances = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 64, .name = "things"});
  k->indices = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 12, .index = true, .name = "order"});
  k->target = gfx_texture_create(
      gfx,
      &(gfx_texture_desc){.width = 64, .height = 32, .format = GFX_RGBA8, .target = true, .name = "canvas"});
  k->depth = gfx_texture_create(
      gfx, &(gfx_texture_desc){
               .width = 64, .height = 32, .format = GFX_DEPTH, .target = true, .name = "distance"});
  k->image = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = 4, .height = 4, .format = GFX_RGBA8_SRGB, .name = "hero"});
  k->layers = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = 4, .height = 4, .layers = 3, .format = GFX_RGBA8, .name = "pages"});
  gfx_shader_desc shader = shader_desc();
  k->shader = gfx_shader_create(gfx, &shader);
  gfx_pipeline_desc pipeline = pipeline_desc(k->shader);
  k->pipeline = gfx_pipeline_create(gfx, &pipeline);
  CHECK(k->vertices.id && k->instances.id && k->indices.id && k->target.id && k->depth.id && k->image.id &&
        k->layers.id && k->shader.id && k->pipeline.id);
  CHECK_INT(k->r.diag_count, 0);
  recording_clear(&k->r);
}

static inline void begin_pass(kit *k) {
  gfx_pass_begin(k->gfx, &(gfx_pass_desc){.color = k->target, .name = "main"});
}

static inline void bind_all(kit *k) {
  gfx_set_pipeline(k->gfx, k->pipeline);
  gfx_set_vertices(k->gfx, 0, (gfx_slice){k->vertices, 0});
  gfx_set_vertices(k->gfx, 1, (gfx_slice){k->instances, 16});
  gfx_set_indices(k->gfx, (gfx_slice){k->indices, 0}, false);
  gfx_set_texture(k->gfx, GFX_FRAGMENT, 0, k->image, (gfx_sampler){.linear = true});
  gfx_set_texture(k->gfx, GFX_FRAGMENT, 1, k->layers, (gfx_sampler){.repeat = true});
}

// Checks that exactly one diagnostic was filed, with this code and these words, and forgets it.
static inline void expect_diag_at(int line, recording *r, const char *code, const char *words) {
  if (r->diag_count != 1 || strcmp(r->diag_code, code) != 0 || !strstr(r->diag_message, words) ||
      !r->diag_hint)
    test_fail(__FILE__, line, "expected one %s with \"%s\", got %d, the last being %s: %s", code, words,
              r->diag_count, r->diag_code, r->diag_message);
  r->diag_count = 0;
}
#define EXPECT_DIAG(r, code, words) expect_diag_at(__LINE__, r, code, words)

#endif
