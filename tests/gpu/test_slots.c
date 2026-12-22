// A texture set in a slot the current pipeline leaves unused is there for the next pipeline that reads it, on
// every backend alike.
#include "gen/test_shaders.h"
#include "gpu/scene.h"

static gfx_pipeline pipeline_of(scene *s, const char *name, const void *bytes, size_t size) {
  gfx_pipeline_desc desc = scene_pipeline_desc(s, GFX_RGBA8);
  desc.shader = gpu_shader(s->g, name, bytes, size);
  desc.name = name;
  return gfx_pipeline_create(s->g->gfx, &desc);
}

static void set(scene *s, uint32_t slot, gfx_texture texture) {
  gfx_set_texture(s->g->gfx, GFX_FRAGMENT, slot, texture, (gfx_sampler){0});
}

TEST(a_texture_set_behind_a_gap_reaches_the_next_pipeline) {
  static const uint8_t white[4] = {255, 255, 255, 255}, green[4] = {0, 255, 0, 255},
                       magenta[4] = {255, 0, 255, 255};
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_texture plain = scene_image(&s, 1, 1, GFX_RGBA8, white, 4);
    gfx_texture wanted = scene_image(&s, 1, 1, GFX_RGBA8, green, 4);
    gfx_texture old = scene_image(&s, 1, 1, GFX_RGBA8, magenta, 4);
    gfx_pipeline gap = pipeline_of(&s, "gap", spfx_shader_gap, spfx_shader_gap_size);
    gfx_pipeline behind = pipeline_of(&s, "behind", spfx_shader_behind, spfx_shader_behind_size);
    int left = scene_quad(&s, -1, -1, 0, 1, 0.5f, (rgba){0}),
        right = scene_quad(&s, 0, -1, 1, 1, 0.5f, (rgba){0});
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    // In the first pass the slot was never bound, in the second it still holds an older texture.
    for (int pass = 0; pass < 2; pass++) {
      gfx_pass_begin(g.gfx, &(gfx_pass_desc){.color = target,
                                             .color_load = pass ? GFX_LOAD_KEEP : GFX_LOAD_CLEAR,
                                             .name = "gaps"});
      if (pass) {
        gfx_set_pipeline(g.gfx, behind);
        set(&s, 1, old);
        scene_draw(&s, right);
      }
      gfx_set_pipeline(g.gfx, gap);
      set(&s, 0, plain);
      set(&s, 1, wanted);
      set(&s, 2, plain);
      scene_draw(&s, pass ? right : left);
      gfx_set_pipeline(g.gfx, behind);
      scene_draw(&s, pass ? right : left);
      gfx_pass_end(g.gfx);
    }
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_PIXEL(&g, pixels, SIZE, 10, 32, {0, 255, 0, 255});
    CHECK_PIXEL(&g, pixels, SIZE, 50, 32, {0, 255, 0, 255});
    free(pixels);
  }
}
