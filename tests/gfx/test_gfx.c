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

static gfx_shader_desc shader_desc(void) {
  gfx_shader_desc d = {.vertex = {.code = "v", .bytes = 2, .uniform_count = 1},
                       .fragment = {.code = "f", .bytes = 2, .texture_count = 2},
                       .name = "picture"};
  d.fragment.texture_kinds[0] = SPFX_SHADER_TEXTURE_2D;
  d.fragment.texture_kinds[1] = SPFX_SHADER_TEXTURE_2D_ARRAY;
  return d;
}

static gfx_pipeline_desc pipeline_desc(gfx_shader shader) {
  return (gfx_pipeline_desc){.shader = shader,
                             .attributes = {{GFX_FLOAT2, 0, 0}, {GFX_FLOAT4, 1, 0}},
                             .stride = {8, 16},
                             .color_format = GFX_RGBA8,
                             .name = "sprites"};
}

static void kit_open(kit *k) {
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

static void begin_pass(kit *k) {
  gfx_pass_begin(k->gfx, &(gfx_pass_desc){.color = k->target, .name = "main"});
}

static void bind_all(kit *k) {
  gfx_set_pipeline(k->gfx, k->pipeline);
  gfx_set_vertices(k->gfx, 0, (gfx_slice){k->vertices, 0});
  gfx_set_vertices(k->gfx, 1, (gfx_slice){k->instances, 16});
  gfx_set_indices(k->gfx, (gfx_slice){k->indices, 0}, false);
  gfx_set_texture(k->gfx, GFX_FRAGMENT, 0, k->image, (gfx_sampler){.linear = true});
  gfx_set_texture(k->gfx, GFX_FRAGMENT, 1, k->layers, (gfx_sampler){.repeat = true});
}

// Checks that exactly one diagnostic was filed, with this code and these words, and forgets it.
static void expect_diag_at(int line, recording *r, const char *code, const char *words) {
  if (r->diag_count != 1 || strcmp(r->diag_code, code) != 0 || !strstr(r->diag_message, words) ||
      !r->diag_hint)
    test_fail(__FILE__, line, "expected one %s with \"%s\", got %d, the last being %s: %s", code, words,
              r->diag_count, r->diag_code, r->diag_message);
  r->diag_count = 0;
}
#define EXPECT_DIAG(r, code, words) expect_diag_at(__LINE__, r, code, words)

TEST(draw_reaches_the_backend) {
  kit k;
  kit_open(&k);
  CHECK(gfx_frame_begin(k.gfx));
  begin_pass(&k);
  bind_all(&k);
  gfx_draw(k.gfx, 0, 6, 3);
  gfx_pass_end(k.gfx);
  CHECK(gfx_frame_end(k.gfx));
  CHECK_STR(k.r.log, "frame_begin\n"
                     "pass_begin color #4 depth #0\n"
                     "viewport 0,0 64x32\n"
                     "scissor 0,0 64x32\n"
                     "draw 0+6 x3 pipeline #9 vertices #1+0 #2+16 indices #3+0 f0=#6 linear f1=#7 repeat\n"
                     "pass_end\n"
                     "frame_end\n");
  CHECK_INT(k.r.diag_count, 0);
  recording_close(&k.r);
}

TEST(redundant_state_is_dropped_but_never_across_passes) {
  kit k;
  kit_open(&k);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  gfx_draw(k.gfx, 0, 6, 3);
  recording_clear(&k.r);
  bind_all(&k);
  gfx_viewport(k.gfx, 0, 0, 64, 32);
  gfx_scissor(k.gfx, 0, 0, 64, 32);
  gfx_draw(k.gfx, 0, 3, 1);
  CHECK_STR(k.r.log, "draw 0+3 x1\n");

  recording_clear(&k.r);
  gfx_set_vertices(k.gfx, 1, (gfx_slice){k.instances, 32});
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 0, k.image, (gfx_sampler){0});
  gfx_draw(k.gfx, 0, 3, 1);
  CHECK_STR(k.r.log, "draw 0+3 x1 vertices #1+0 #2+32 f0=#6\n");

  gfx_pass_end(k.gfx);
  recording_clear(&k.r);
  begin_pass(&k);
  bind_all(&k);
  gfx_draw(k.gfx, 0, 6, 3);
  CHECK(strstr(k.r.log, "pipeline #9 vertices #1+0 #2+16 indices #3+0 f0=#6 linear f1=#7 repeat\n") != NULL);
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(bindings_start_empty_in_every_pass) {
  kit k;
  kit_open(&k);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  gfx_pass_end(k.gfx);
  begin_pass(&k);
  recording_clear(&k.r);
  gfx_draw(k.gfx, 0, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-unset", "no pipeline");
  gfx_set_pipeline(k.gfx, k.pipeline);
  gfx_draw(k.gfx, 0, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-unset", "no indices");
  gfx_set_indices(k.gfx, (gfx_slice){k.indices, 0}, false);
  gfx_draw(k.gfx, 0, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-unset", "buffer 0");
  gfx_set_vertices(k.gfx, 0, (gfx_slice){k.vertices, 0});
  gfx_draw(k.gfx, 0, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-unset", "buffer 1");
  CHECK_INT(recording_count(&k.r, "draw "), 0);
  gfx_set_vertices(k.gfx, 1, (gfx_slice){k.instances, 0});
  gfx_draw(k.gfx, 0, 6, 1);
  // Unset textures read the backend's dummy.
  CHECK(strstr(k.r.log, "f0=#0 f1=#0\n") != NULL);
  CHECK_INT(k.r.diag_count, 0);
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(a_new_pipeline_dirties_what_depends_on_it) {
  kit k;
  kit_open(&k);
  gfx_shader_desc plain = {.vertex = {.code = "v", .bytes = 2}, .fragment = {.code = "f", .bytes = 2}};
  gfx_pipeline_desc desc = pipeline_desc(gfx_shader_create(k.gfx, &plain));
  gfx_pipeline other = gfx_pipeline_create(k.gfx, &desc); // #11, reads no textures.
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  gfx_set_pipeline(k.gfx, other);
  recording_clear(&k.r);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_STR(k.r.log, "draw 0+6 x1 pipeline #11 vertices #1+0 #2+16 indices #3+0\n");
  recording_clear(&k.r);
  gfx_set_pipeline(k.gfx, k.pipeline);
  gfx_draw(k.gfx, 0, 6, 1); // The textures bound earlier have not reached the backend yet.
  CHECK_STR(k.r.log, "draw 0+6 x1 pipeline #9 vertices #1+0 #2+16 f0=#6 linear f1=#7 repeat\n");
  gfx_pass_end(k.gfx);

  begin_pass(&k);
  bind_all(&k);
  gfx_texture_destroy(k.gfx, k.image); // Leaves slot 0 on the dummy, whose shape depends on the pipeline.
  gfx_draw(k.gfx, 0, 6, 1);
  gfx_set_pipeline(k.gfx, other);
  gfx_draw(k.gfx, 0, 6, 1);
  recording_clear(&k.r);
  gfx_set_pipeline(k.gfx, k.pipeline);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_STR(k.r.log, "draw 0+6 x1 pipeline #9 vertices #1+0 #2+16 f0=#0\n");
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

// The gap's slot was never handed to the backend, so it has to stay dirty for the pipeline that reads it.
TEST(a_texture_behind_a_gap_stays_for_the_next_pipeline) {
  kit k;
  kit_open(&k);
  gfx_shader_desc gap = {.vertex = {.code = "v", .bytes = 2},
                         .fragment = {.code = "f", .bytes = 2, .texture_count = 3},
                         .name = "gap"};
  gap.fragment.texture_kinds[0] = gap.fragment.texture_kinds[2] = SPFX_SHADER_TEXTURE_2D;
  gfx_shader_desc two = {.vertex = {.code = "v", .bytes = 2},
                         .fragment = {.code = "f", .bytes = 2, .texture_count = 2},
                         .name = "two"};
  two.fragment.texture_kinds[0] = two.fragment.texture_kinds[1] = SPFX_SHADER_TEXTURE_2D;
  gfx_pipeline_desc gap_desc = pipeline_desc(gfx_shader_create(k.gfx, &gap));
  gfx_pipeline_desc two_desc = pipeline_desc(gfx_shader_create(k.gfx, &two));
  gfx_pipeline first = gfx_pipeline_create(k.gfx, &gap_desc);
  gfx_pipeline second = gfx_pipeline_create(k.gfx, &two_desc);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  gfx_set_pipeline(k.gfx, first);
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 1, k.image, (gfx_sampler){0});
  recording_clear(&k.r);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK(!strstr(k.r.log, " f1="));
  recording_clear(&k.r);
  gfx_set_pipeline(k.gfx, second);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK(strstr(k.r.log, " f1=#6"));
  CHECK_INT(k.r.diag_count, 0);
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(dead_handles_are_reported_once_by_name) {
  kit k;
  kit_open(&k);
  gfx_buffer_destroy(k.gfx, k.vertices);
  gfx_texture_destroy(k.gfx, k.image);
  gfx_pipeline_destroy(k.gfx, k.pipeline);
  gfx_shader_destroy(k.gfx, k.shader);
  CHECK_INT(k.r.diag_count, 0);
  recording_clear(&k.r);
  for (int i = 0; i < 3; i++) CHECK(!gfx_buffer_write(k.gfx, k.vertices, 0, "abcd", 4));
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "\"corners\"");
  gfx_buffer_destroy(k.gfx, k.vertices); // The same handle again: reported already.
  CHECK_INT(k.r.diag_count, 0);
  gfx_texture_desc info;
  for (int i = 0; i < 3; i++) CHECK(!gfx_texture_info(k.gfx, k.image, &info));
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "\"hero\"");
  gfx_pipeline_desc desc = pipeline_desc(k.shader);
  CHECK(!gfx_pipeline_create(k.gfx, &desc).id);
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "\"picture\"");
  gfx_pipeline_destroy(k.gfx, k.pipeline);
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "\"sprites\"");
  CHECK_STR(k.r.log, "");

  // A new resource takes the slot over. The old handle stays dead.
  gfx_texture next = gfx_texture_create(
      k.gfx, &(gfx_texture_desc){.width = 1, .height = 1, .format = GFX_R8, .name = "villain"});
  CHECK((uint32_t)next.id == (uint32_t)k.image.id && next.id != k.image.id);
  CHECK(gfx_texture_info(k.gfx, next, &info) && info.width == 1);
  CHECK_STR(info.name, "villain");
  CHECK(!gfx_texture_info(k.gfx, k.image, &info));
  recording_close(&k.r);
}

TEST(a_dead_handle_never_draws_with_the_binding_before_it) {
  kit k;
  kit_open(&k);
  gfx_buffer dead = gfx_buffer_create(k.gfx, &(gfx_buffer_desc){.bytes = 64, .name = "gone"});
  gfx_buffer_destroy(k.gfx, dead);
  gfx_texture_destroy(k.gfx, k.layers);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "\"pages\"");
  gfx_set_vertices(k.gfx, 1, (gfx_slice){dead, 0});
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "\"gone\"");
  recording_clear(&k.r);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_STR(k.r.log, "");
  CHECK_INT(k.r.diag_count, 0); // The bind was the report.
  gfx_set_vertices(k.gfx, 1, (gfx_slice){k.instances, 0});
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_INT(recording_count(&k.r, "f1=#0"), 1);
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(destroying_inside_a_pass_waits_for_its_end) {
  kit k;
  kit_open(&k);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  gfx_draw(k.gfx, 0, 6, 1);
  recording_clear(&k.r);
  gfx_texture_destroy(k.gfx, k.target);
  gfx_buffer_destroy(k.gfx, k.indices);
  gfx_pipeline_destroy(k.gfx, k.pipeline);
  gfx_draw(k.gfx, 0, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-unset", "no pipeline");
  CHECK_STR(k.r.log, "");
  gfx_pass_end(k.gfx);
  CHECK_STR(k.r.log, "pass_end\ntexture_destroy #4\nbuffer_destroy #3\npipeline_destroy #9\n");
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(refused_buffers_and_writes) {
  kit k;
  kit_open(&k);
  gfx_device *gfx = k.gfx;
  CHECK(!gfx_buffer_create(gfx, &(gfx_buffer_desc){.name = "nothing"}).id);
  EXPECT_DIAG(&k.r, "gfx.buffer-size", "\"nothing\"");
  CHECK(!gfx_buffer_write(gfx, (gfx_buffer){0}, 0, "abcd", 4));
  EXPECT_DIAG(&k.r, "gfx.no-handle", "buffer");
  uint8_t data[64] = {0};
  CHECK(!gfx_buffer_write(gfx, k.vertices, 4, data, 32));
  EXPECT_DIAG(&k.r, "gfx.write-range", "\"corners\"");
  CHECK(!gfx_buffer_write(gfx, k.indices, UINT32_MAX, data, 4)); // The sum would wrap around.
  EXPECT_DIAG(&k.r, "gfx.write-range", "\"order\"");
  CHECK(!gfx_buffer_write(gfx, k.vertices, 2, data, 4));
  EXPECT_DIAG(&k.r, "gfx.write-alignment", "\"corners\"");
  CHECK(!gfx_buffer_write(gfx, k.indices, 0, data, 6));
  EXPECT_DIAG(&k.r, "gfx.write-alignment", "\"order\"");
  CHECK_STR(k.r.log, "");
  // An odd number of 16-bit indices fills its buffer. The backend's buffer is rounded up.
  gfx_buffer odd = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 6, .index = true, .name = "odd"});
  CHECK(gfx_buffer_write(gfx, odd, 0, data, 6));
  CHECK(gfx_buffer_write(gfx, odd, 4, data, 2));
  CHECK_STR(k.r.log, "buffer_create #10 indices 8\nbuffer_write #10 0+6\nbuffer_write #10 4+2\n");
  CHECK_INT(k.r.diag_count, 0);

  gfx_frame_begin(gfx);
  begin_pass(&k);
  CHECK(!gfx_buffer_write(gfx, k.vertices, 0, data, 4));
  EXPECT_DIAG(&k.r, "gfx.write-in-pass", "\"corners\"");
  CHECK(!gfx_texture_write(gfx, k.image, NULL, data, 64));
  EXPECT_DIAG(&k.r, "gfx.write-in-pass", "\"hero\"");
  gfx_pass_end(gfx);
  CHECK(gfx_buffer_write(gfx, k.vertices, 0, data, 4)); // Between passes it is fine.
  gfx_frame_end(gfx);
  recording_close(&k.r);
}

TEST(refused_textures) {
  static const struct {
    gfx_texture_desc desc;
    const char *code;
  } bad[] = {
      {{.width = 0, .height = 1, .format = GFX_RGBA8, .name = "a"}, "gfx.texture-size"},
      {{.width = 1, .height = 4097, .format = GFX_RGBA8, .name = "b"}, "gfx.texture-size"},
      {{.width = 1, .height = 1, .layers = 257, .format = GFX_RGBA8, .name = "c"}, "gfx.texture-layers"},
      {{.width = 1, .height = 1, .name = "d"}, "gfx.texture-format"},
      {{.width = 1, .height = 1, .format = GFX_BGRA8, .name = "e"}, "gfx.texture-format"},
      {{.width = 1, .height = 1, .format = (gfx_format)99, .name = "f"}, "gfx.texture-format"},
      {{.width = 1, .height = 1, .format = GFX_DEPTH, .name = "g"}, "gfx.texture-target"},
      {{.width = 1, .height = 1, .layers = 1, .format = GFX_RGBA8, .target = true, .name = "h"},
       "gfx.texture-target"},
      {{.width = 1, .height = 1, .format = GFX_RGBA32F, .target = true, .name = "i"}, "gfx.texture-target"},
      {{.width = 1, .height = 1, .format = GFX_RGBA16F, .target = true, .name = "j"}, "gfx.texture-target"},
  };
  recording r;
  recording_init(&r);
  r.caps.hdr_target = false;
  gfx_device *gfx = recording_start(&r);
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    char name[8];
    snprintf(name, sizeof name, "\"%s\"", bad[i].desc.name);
    CHECK(!gfx_texture_create(gfx, &bad[i].desc).id);
    EXPECT_DIAG(&r, bad[i].code, name);
  }
  CHECK_STR(r.log, "");
  recording_close(&r);
}

TEST(texture_writes) {
  kit k;
  kit_open(&k);
  uint8_t pixels[4 * 4 * 4] = {0};
  CHECK(gfx_texture_write(k.gfx, k.image, NULL, pixels, 64));
  CHECK(gfx_texture_write(k.gfx, k.layers, &(gfx_region){.x = 1, .y = 2, .layer = 2, .discard = true}, pixels,
                          3 * 2 * 4));
  CHECK_STR(k.r.log, "texture_write #6 0,0 4x4 layer 0\ntexture_write #7 1,2 3x2 layer 2 discard\n");
  recording_clear(&k.r);
  CHECK(!gfx_texture_write(k.gfx, k.image, NULL, pixels, 60));
  EXPECT_DIAG(&k.r, "gfx.write-size", "64 bytes");
  CHECK(!gfx_texture_write(k.gfx, k.image, &(gfx_region){.x = 4}, pixels, 0));
  EXPECT_DIAG(&k.r, "gfx.write-range", "\"hero\"");
  CHECK(!gfx_texture_write(k.gfx, k.layers, &(gfx_region){.layer = 3}, pixels, 64));
  EXPECT_DIAG(&k.r, "gfx.write-range", "\"pages\"");
  CHECK(!gfx_texture_write(k.gfx, k.target, &(gfx_region){.x = 1, .width = UINT32_MAX}, pixels, 64));
  EXPECT_DIAG(&k.r, "gfx.write-range", "\"canvas\"");
  CHECK(!gfx_texture_write(k.gfx, k.depth, NULL, pixels, 64));
  EXPECT_DIAG(&k.r, "gfx.write-target", "\"distance\"");
  CHECK_STR(k.r.log, "");
  recording_close(&k.r);
}

TEST(refused_shaders_and_pipelines) {
  kit k;
  kit_open(&k);
  gfx_shader_desc s = shader_desc();
  s.vertex.code = NULL;
  CHECK(!gfx_shader_create(k.gfx, &s).id);
  EXPECT_DIAG(&k.r, "gfx.shader-code", "vertex");
  s = shader_desc();
  s.fragment.uniform_count = SPFX_SHADER_UNIFORM_SLOTS + 1;
  CHECK(!gfx_shader_create(k.gfx, &s).id);
  EXPECT_DIAG(&k.r, "gfx.shader-slots", "\"picture\"");
  s = shader_desc();
  s.fragment.texture_kinds[1] = SPFX_SHADER_TEXTURE_2D_SHADOW;
  CHECK(!gfx_shader_create(k.gfx, &s).id);
  EXPECT_DIAG(&k.r, "gfx.shader-texture", "slot 1");

  gfx_pipeline_desc p = pipeline_desc((gfx_shader){0});
  CHECK(!gfx_pipeline_create(k.gfx, &p).id);
  EXPECT_DIAG(&k.r, "gfx.no-handle", "shader");
  static const struct {
    const char *name, *code;
    gfx_attribute attribute;
    uint16_t stride;
    gfx_format color, depth;
    gfx_depth test;
  } bad[] = {
      {"a", "gfx.pipeline-stride", {GFX_FLOAT2, 0, 0}, 10, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"b", "gfx.pipeline-stride", {GFX_FLOAT2, 0, 0}, 4096, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"c", "gfx.pipeline-attribute", {GFX_FLOAT4, 0, 0}, 12, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"d", "gfx.pipeline-attribute", {GFX_FLOAT2, 0, 2}, 16, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"e", "gfx.pipeline-attribute", {GFX_FLOAT2, 2, 0}, 16, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"f", "gfx.pipeline-attribute", {99, 0, 0}, 16, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"g", "gfx.pipeline-format", {GFX_FLOAT2, 0, 0}, 8, GFX_FORMAT_NONE, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"h", "gfx.pipeline-format", {GFX_FLOAT2, 0, 0}, 8, GFX_RGBA32F, GFX_FORMAT_NONE, GFX_DEPTH_OFF},
      {"i", "gfx.pipeline-format", {GFX_FLOAT2, 0, 0}, 8, GFX_RGBA8, GFX_RGBA8, GFX_DEPTH_OFF},
      {"j", "gfx.pipeline-depth", {GFX_FLOAT2, 0, 0}, 8, GFX_RGBA8, GFX_FORMAT_NONE, GFX_DEPTH_TEST},
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    char name[8];
    snprintf(name, sizeof name, "\"%s\"", bad[i].name);
    p = (gfx_pipeline_desc){.shader = k.shader,
                            .attributes = {bad[i].attribute},
                            .stride = {bad[i].stride},
                            .color_format = bad[i].color,
                            .depth_format = bad[i].depth,
                            .depth = bad[i].test,
                            .name = bad[i].name};
    CHECK(!gfx_pipeline_create(k.gfx, &p).id);
    EXPECT_DIAG(&k.r, bad[i].code, name);
  }
  gfx_shader_desc depth_only = {.vertex = {.code = "v", .bytes = 2}, .name = "shadow"};
  p = pipeline_desc(gfx_shader_create(k.gfx, &depth_only));
  CHECK(!gfx_pipeline_create(k.gfx, &p).id);
  EXPECT_DIAG(&k.r, "gfx.pipeline-stage", "fragment");
  p.color_format = GFX_FORMAT_NONE;
  p.depth_format = GFX_DEPTH;
  CHECK(gfx_pipeline_create(k.gfx, &p).id);
  CHECK_INT(k.r.diag_count, 0);
  recording_close(&k.r);
}

TEST(backend_failures_name_the_resource_and_the_reason) {
  kit k;
  kit_open(&k);
  k.r.fail = "buffer_create";
  CHECK(!gfx_buffer_create(k.gfx, &(gfx_buffer_desc){.bytes = 4, .name = "big"}).id);
  EXPECT_DIAG(&k.r, "gfx.buffer-failed", "\"big\" (4 bytes) could not be made: made to fail");
  k.r.fail = "texture_create";
  gfx_texture_desc texture = {.width = 1, .height = 1, .format = GFX_R8, .name = "big"};
  CHECK(!gfx_texture_create(k.gfx, &texture).id);
  EXPECT_DIAG(&k.r, "gfx.texture-failed", "made to fail");
  gfx_shader_desc shader = shader_desc();
  k.r.fail = "shader_create";
  CHECK(!gfx_shader_create(k.gfx, &shader).id);
  EXPECT_DIAG(&k.r, "gfx.shader-failed", "made to fail");
  gfx_pipeline_desc pipeline = pipeline_desc(k.shader);
  k.r.fail = "pipeline_create";
  CHECK(!gfx_pipeline_create(k.gfx, &pipeline).id);
  EXPECT_DIAG(&k.r, "gfx.pipeline-failed", "made to fail");
  k.r.fail = "buffer_write";
  CHECK(!gfx_buffer_write(k.gfx, k.vertices, 0, "abcd", 4));
  EXPECT_DIAG(&k.r, "gfx.write-failed", "\"corners\"");
  k.r.fail = "texture_write";
  uint8_t pixels[64] = {0};
  CHECK(!gfx_texture_write(k.gfx, k.image, NULL, pixels, 64));
  EXPECT_DIAG(&k.r, "gfx.write-failed", "\"hero\"");
  gfx_frame_begin(k.gfx);
  gfx_slice slice;
  k.r.fail = "stream_create";
  CHECK(!gfx_stream(k.gfx, false, 16, &slice) && !slice.buffer.id);
  EXPECT_DIAG(&k.r, "gfx.stream-failed", "made to fail");
  k.r.fail = "stream_map";
  CHECK(!gfx_stream(k.gfx, false, 16, &slice) && !slice.buffer.id);
  EXPECT_DIAG(&k.r, "gfx.stream-map", "made to fail");
  k.r.fail = "readback_request";
  CHECK(!gfx_readback_request(k.gfx, k.target).id);
  EXPECT_DIAG(&k.r, "gfx.readback-failed", "\"canvas\"");
  k.r.fail = NULL;
  CHECK(gfx_stream(k.gfx, false, 16, &slice) != NULL); // It recovers.
  CHECK(gfx_frame_end(k.gfx));
  recording_close(&k.r);
}

TEST(refused_passes_are_skipped_whole) {
  kit k;
  kit_open(&k);
  gfx_device *gfx = k.gfx;
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = k.target, .name = "early"});
  EXPECT_DIAG(&k.r, "gfx.no-frame", "\"early\"");
  gfx_draw(gfx, 0, 3, 1);
  EXPECT_DIAG(&k.r, "gfx.no-pass", "gfx_draw");
  gfx_pass_end(gfx);
  EXPECT_DIAG(&k.r, "gfx.no-pass", "never began");
  gfx_frame_end(gfx);
  EXPECT_DIAG(&k.r, "gfx.no-frame", "never began");
  gfx_frame_begin(gfx);
  CHECK(gfx_frame_begin(gfx)); // The open frame goes on.
  EXPECT_DIAG(&k.r, "gfx.frame-open", "another");

  gfx_texture small = gfx_texture_create(
      gfx,
      &(gfx_texture_desc){.width = 8, .height = 8, .format = GFX_DEPTH, .target = true, .name = "small"});
  const struct {
    gfx_pass_desc desc;
    const char *code, *words;
  } bad[] = {
      {{.name = "empty"}, "gfx.pass-empty", "\"empty\""},
      {{.color = k.image, .name = "x"}, "gfx.pass-target", "\"hero\" can't be the colour"},
      {{.color = k.depth, .name = "x"}, "gfx.pass-target", "\"distance\" can't be the colour"},
      {{.color = k.target, .depth = k.target, .name = "x"},
       "gfx.pass-target",
       "\"canvas\" can't be the depth"},
      {{.color = k.target, .depth = small, .name = "sizes"}, "gfx.pass-size", "8 x 8"},
  };
  recording_clear(&k.r);
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    gfx_pass_begin(gfx, &bad[i].desc);
    EXPECT_DIAG(&k.r, bad[i].code, bad[i].words);
    bind_all(&k);
    gfx_draw(gfx, 0, 6, 1);
    gfx_pass_end(gfx);
    CHECK_INT(k.r.diag_count, 0);
  }
  CHECK_STR(k.r.log, "");

  begin_pass(&k);
  begin_pass(&k);
  EXPECT_DIAG(&k.r, "gfx.pass-nested", "\"main\"");
  gfx_wait_idle(gfx);
  EXPECT_DIAG(&k.r, "gfx.wait-in-frame", "open");
  CHECK(gfx_frame_end(gfx));
  EXPECT_DIAG(&k.r, "gfx.pass-open", "inside a pass");
  CHECK_INT(recording_count(&k.r, "pass_begin"), 1);
  CHECK_INT(recording_count(&k.r, "pass_end\nframe_end\n"), 1);
  recording_close(&k.r);
}

TEST(refused_bindings_and_draws) {
  kit k;
  kit_open(&k);
  gfx_device *gfx = k.gfx;
  gfx_frame_begin(gfx);
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = k.target, .depth = k.depth, .name = "deep"});
  gfx_set_pipeline(gfx, k.pipeline);
  EXPECT_DIAG(&k.r, "gfx.pipeline-target", "\"sprites\"");
  gfx_pass_end(gfx);

  begin_pass(&k);
  bind_all(&k);
  recording_clear(&k.r);
  gfx_set_vertices(gfx, 2, (gfx_slice){k.vertices, 0});
  EXPECT_DIAG(&k.r, "gfx.vertex-buffer", "2");
  gfx_set_vertices(gfx, 0, (gfx_slice){k.indices, 0});
  EXPECT_DIAG(&k.r, "gfx.buffer-kind", "\"order\"");
  gfx_set_vertices(gfx, 0, (gfx_slice){k.vertices, 32});
  EXPECT_DIAG(&k.r, "gfx.slice-offset", "\"corners\"");
  gfx_set_indices(gfx, (gfx_slice){k.indices, 2}, true);
  EXPECT_DIAG(&k.r, "gfx.slice-offset", "multiple of 4");
  bind_all(&k);

  gfx_draw(gfx, 0, 4, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-triangles", "4 indices");
  gfx_draw(gfx, 1, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.draw-range", "indices");
  gfx_draw(gfx, UINT32_MAX, 3, 1);
  gfx_draw(gfx, 0, 6, 4);       // 48 bytes of instances are bound, not 64.
  CHECK_INT(k.r.diag_count, 0); // The same mistake with the same pipeline.
  gfx_draw(gfx, 0, 0, 1);
  gfx_draw(gfx, 0, 6, 0);
  CHECK_INT(recording_count(&k.r, "draw "), 0);

  static const uint8_t block[SPFX_SHADER_MAX_UNIFORM_BYTES + 1];
  gfx_set_uniforms(gfx, 3, block, SPFX_SHADER_MAX_UNIFORM_BYTES);
  CHECK_INT(recording_count(&k.r, "uniforms 3 4096 bytes"), 1);
  gfx_set_uniforms(gfx, 3, block, SPFX_SHADER_MAX_UNIFORM_BYTES + 1);
  EXPECT_DIAG(&k.r, "gfx.uniform-size", "4097");
  gfx_set_uniforms(gfx, 4, block, 16);
  EXPECT_DIAG(&k.r, "gfx.uniform-slot", "4");
  CHECK_INT(recording_count(&k.r, "uniforms"), 1);
  gfx_pass_end(gfx);
  gfx_frame_end(gfx);
  gfx_set_uniforms(gfx, 0, block, 16);
  EXPECT_DIAG(&k.r, "gfx.no-frame", "Uniforms");
  recording_close(&k.r);
}

TEST(refused_textures_read_the_dummy) {
  kit k;
  kit_open(&k);
  gfx_texture data = gfx_texture_create(
      k.gfx, &(gfx_texture_desc){.width = 4, .height = 4, .format = GFX_RGBA32F, .name = "numbers"});
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  gfx_draw(k.gfx, 0, 6, 1);
  recording_clear(&k.r);
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 0, k.target, (gfx_sampler){0});
  EXPECT_DIAG(&k.r, "gfx.texture-feedback", "\"canvas\"");
  gfx_draw(k.gfx, 0, 6, 1);
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 0, k.depth, (gfx_sampler){0});
  EXPECT_DIAG(&k.r, "gfx.texture-unreadable", "\"distance\"");
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_STR(k.r.log, "draw 0+6 x1 f0=#0\ndraw 0+6 x1\n");
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 16, k.image, (gfx_sampler){0});
  EXPECT_DIAG(&k.r, "gfx.texture-slot", "16");

  // Slot 0 is a Sampler2D and slot 1 a Sampler2DArray.
  recording_clear(&k.r);
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 0, k.layers, (gfx_sampler){0});
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 1, k.layers, (gfx_sampler){0});
  gfx_draw(k.gfx, 0, 6, 1);
  EXPECT_DIAG(&k.r, "gfx.texture-kind", "slot 0");
  CHECK_STR(k.r.log, "draw 0+6 x1 f0=#0 f1=#7\n");
  recording_clear(&k.r);
  gfx_set_texture(k.gfx, GFX_FRAGMENT, 0, data, (gfx_sampler){.linear = true, .repeat = true});
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_STR(k.r.log, "draw 0+6 x1 f0=#10 repeat\n"); // Data is never filtered.
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(viewport_and_scissor) {
  kit k;
  kit_open(&k);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  recording_clear(&k.r);
  gfx_viewport(k.gfx, 10, 12, 54, 20);
  gfx_scissor(k.gfx, -10, 8, 30, 1000);
  gfx_scissor(k.gfx, INT32_MAX, 0, UINT32_MAX, 1); // Empty: nothing is drawn, nothing fails.
  gfx_draw(k.gfx, 0, 6, 1);
  gfx_scissor(k.gfx, 0, 8, 20, 24); // What the backend already has.
  gfx_draw(k.gfx, 0, 6, 1);
  gfx_viewport(k.gfx, 0, 0, 0, 10);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_INT(k.r.diag_count, 0);
  CHECK_STR(k.r.log, "viewport 10,12 54x20\nscissor 0,8 20x24\n"
                     "draw 0+6 x1 pipeline #9 vertices #1+0 #2+16 indices #3+0 f0=#6 linear f1=#7 repeat\n");
  recording_clear(&k.r);
  static const struct {
    int32_t x, y;
    uint32_t width, height;
  } outside[] = {{11, 0, 54, 10}, {0, 1, 1, 32}, {-1, 0, 5, 5}, {0, -1, 5, 5}, {INT32_MAX, 0, UINT32_MAX, 1}};
  for (int i = 0; i < BAS_COUNT(outside); i++) {
    gfx_viewport(k.gfx, 0, 0, 64, 32);
    gfx_viewport(k.gfx, outside[i].x, outside[i].y, outside[i].width, outside[i].height);
    gfx_draw(k.gfx, 0, 6, 1);
  }
  EXPECT_DIAG(&k.r, "gfx.viewport", "54 x 10");
  CHECK_INT(recording_count(&k.r, "draw"), 0);
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_slices_are_aligned_and_flushed_before_passes) {
  kit k;
  kit_open(&k);
  gfx_slice a, b, c, none;
  CHECK(!gfx_stream(k.gfx, false, 16, &none));
  EXPECT_DIAG(&k.r, "gfx.stream-time", "outside a frame");
  gfx_frame_begin(k.gfx);
  CHECK(!gfx_stream(k.gfx, false, 0, &none) && !none.buffer.id);
  uint8_t *first = gfx_stream(k.gfx, false, 5, &a);
  uint8_t *second = gfx_stream(k.gfx, false, 32, &b);
  CHECK(gfx_stream(k.gfx, true, 12, &c) != NULL);
  CHECK(first && second == first + 16 && (uintptr_t)first % 16 == 0);
  CHECK_INT(a.offset, 0);
  CHECK_INT(b.offset, 16);
  CHECK(a.buffer.id == b.buffer.id && a.buffer.id != c.buffer.id);
  CHECK(!gfx_buffer_write(k.gfx, a.buffer, 0, "abcd", 4));
  EXPECT_DIAG(&k.r, "gfx.stream-write", "gfx_buffer_write");
  gfx_buffer_destroy(k.gfx, a.buffer);
  EXPECT_DIAG(&k.r, "gfx.not-yours", "Streamed geometry");
  recording_clear(&k.r);
  begin_pass(&k);
  CHECK(strstr(k.r.log, "stream_flush #10 0..48\nstream_flush #11 0..12\npass_begin") == k.r.log);
  CHECK(!gfx_stream(k.gfx, false, 16, &none));
  EXPECT_DIAG(&k.r, "gfx.stream-time", "inside a pass");
  bind_all(&k);
  gfx_set_vertices(k.gfx, 1, b);
  gfx_draw(k.gfx, 0, 6, 2);
  CHECK(strstr(k.r.log, "#10+16") != NULL);
  gfx_pass_end(k.gfx);

  // More after a pass: only the new bytes are flushed, and also when no pass follows.
  recording_clear(&k.r);
  CHECK(gfx_stream(k.gfx, false, 16, &a) == first + 48);
  gfx_frame_end(k.gfx);
  CHECK_STR(k.r.log, "stream_map #10\nstream_flush #10 48..64\nframe_end\n");

  // A slice lives as long as its frame.
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  gfx_set_vertices(k.gfx, 0, b);
  EXPECT_DIAG(&k.r, "gfx.old-frame", "Streamed geometry");
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_gaps_hold_zeros) {
  kit k;
  kit_open(&k);
  gfx_slice slice;
  gfx_frame_begin(k.gfx);
  uint8_t *memory = gfx_stream(k.gfx, false, 64, &slice);
  CHECK(memory != NULL);
  memset(memory, 255, 64);
  gfx_frame_end(k.gfx);
  // What earlier frames left between the pieces must not make equal frames look different.
  gfx_frame_begin(k.gfx);
  uint8_t *first = gfx_stream(k.gfx, false, 5, &slice);
  uint8_t *second = gfx_stream(k.gfx, false, 5, &slice);
  CHECK(first == memory && second == memory + 16);
  for (int i = 5; i < 16; i++) CHECK_INT(memory[i], 0);
  CHECK_INT(memory[4], 255);
  CHECK_INT(memory[16], 255);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_grows_while_a_frame_is_open) {
  kit k;
  kit_open(&k);
  gfx_slice old, big;
  for (int frame = 0; frame < 2; frame++) {
    recording_clear(&k.r);
    gfx_frame_begin(k.gfx);
    uint8_t *before = gfx_stream(k.gfx, false, 1000, &old);
    memset(before, 7, 1000);
    uint8_t *after = gfx_stream(k.gfx, false, 3u << 20, &big);
    CHECK(after != NULL);
    memset(after, 8, 3u << 20);
    CHECK_INT(before[999], 7);
    CHECK((old.buffer.id != big.buffer.id) == (frame == 0));
    begin_pass(&k);
    bind_all(&k);
    gfx_set_vertices(k.gfx, 0, old); // Slices from before the growth still draw.
    gfx_set_vertices(k.gfx, 1, big);
    gfx_draw(k.gfx, 0, 6, 1);
    CHECK_INT(recording_count(&k.r, "draw 0+6"), 1);
    gfx_pass_end(k.gfx);
    CHECK_INT(recording_count(&k.r, "stream_destroy"), 0);
    gfx_frame_end(k.gfx);
    CHECK_INT(recording_count(&k.r, "stream_create"), frame == 0 ? 2 : 0);
    CHECK_INT(recording_count(&k.r, "frame_end\nstream_destroy"), frame == 0 ? 1 : 0);
    CHECK_INT(k.r.diag_count, 0);
  }
  gfx_frame_begin(k.gfx);
  CHECK(!gfx_stream(k.gfx, false, UINT32_MAX, &big));
  EXPECT_DIAG(&k.r, "gfx.stream-size", "at most 512 MB");
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_is_settled_after_one_frame_whatever_the_pieces) {
  // The first piece makes a stream that the others fill and outgrow, so no single stream held the whole
  // frame.
  static const uint32_t pieces[] = {1000000, 900000, 1100000, 1000000, 200000};
  recording r;
  gfx_device *gfx = recording_open(&r);
  for (int frame = 0; frame < 3; frame++) {
    recording_clear(&r);
    gfx_frame_begin(gfx);
    gfx_slice slice;
    for (int i = 0; i < BAS_COUNT(pieces); i++) CHECK(gfx_stream(gfx, false, pieces[i], &slice) != NULL);
    gfx_frame_end(gfx);
    CHECK((recording_count(&r, "stream_create") > 0) == (frame == 0));
    CHECK((r.allocations > 0) == (frame == 0));
    CHECK_INT(gfx_get_stats(gfx).uploaded_bytes, 4200000);
  }
  recording_close(&r);
}

static void busy_frame(kit *k, SDL_Window *window) {
  gfx_frame_begin(k->gfx);
  uint32_t w, h;
  gfx_texture screen = gfx_window_acquire(k->gfx, window, &w, &h);
  CHECK(screen.id && w == 640 && h == 480);
  uint8_t pixels[64] = {0};
  gfx_texture_write(k->gfx, k->image, NULL, pixels, sizeof pixels);
  gfx_slice slice;
  for (int i = 0; i < 100; i++) CHECK(gfx_stream(k->gfx, i % 2, 20000, &slice) != NULL);
  gfx_stream(k->gfx, false, 160, &slice);
  begin_pass(k);
  bind_all(k);
  gfx_set_vertices(k->gfx, 1, slice);
  gfx_draw(k->gfx, 0, 6, 10);
  gfx_draw(k->gfx, 0, 3, 2);
  gfx_pass_end(k->gfx);
  gfx_pass_begin(k->gfx, &(gfx_pass_desc){.color = screen, .name = "screen"});
  gfx_set_vertices(k->gfx, 0, (gfx_slice){{0}, 0}); // A mistake in every frame costs nothing either.
  gfx_pass_end(k->gfx);
  gfx_readback readback = gfx_readback_request(k->gfx, k->target);
  gfx_frame_end(k->gfx);
  CHECK(gfx_readback_poll(k->gfx, readback, &w, &h) && w == 64 && h == 32);
  gfx_readback_release(k->gfx, readback);
}

TEST(a_second_identical_frame_allocates_nothing) {
  kit k;
  kit_open(&k);
  int storage;
  SDL_Window *window = (SDL_Window *)(void *)&storage; // Only its address matters.
  CHECK(gfx_window_attach(k.gfx, window, true));
  busy_frame(&k, window);
  CHECK(k.r.allocations > 0);
  gfx_stats first = gfx_get_stats(k.gfx);
  recording_clear(&k.r);
  busy_frame(&k, window);
  CHECK_INT(k.r.allocations, 0);
  CHECK_INT(k.r.diag_count, 0);
  gfx_stats second = gfx_get_stats(k.gfx);
  CHECK_INT(first.pipelines_created, 1); // Made while loading, before the first frame.
  CHECK_INT(second.pipelines_created, 0);
  CHECK_INT(second.passes, 2);
  CHECK_INT(second.draws, 2);
  CHECK_INT(second.instances, 12);
  CHECK_INT(second.uploaded_bytes, 64 + 100 * 20000 + 160);
  CHECK(second.gpu_wait_ms >= 0);
  recording_close(&k.r);
}

TEST(windows) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  int storage[3];
  SDL_Window *w[3];
  for (int i = 0; i < 3; i++) w[i] = (SDL_Window *)(void *)&storage[i]; // Only their addresses matter.
  CHECK(gfx_window_flags(gfx) == 42);
  CHECK(!gfx_window_attach(gfx, NULL, false));
  EXPECT_DIAG(&r, "gfx.no-window", "none");
  CHECK(gfx_window_attach(gfx, w[0], false) && gfx_window_attach(gfx, w[1], true) &&
        gfx_window_attach(gfx, w[2], true));
  CHECK(!gfx_window_attach(gfx, w[1], true));
  EXPECT_DIAG(&r, "gfx.window-attached", "already");
  uint32_t width = 1, height = 1;
  CHECK(!gfx_window_acquire(gfx, w[0], &width, &height).id && !width && !height);
  EXPECT_DIAG(&r, "gfx.no-frame", "window");

  gfx_frame_begin(gfx);
  recording_clear(&r);
  gfx_texture image[3];
  for (int i = 0; i < 3; i++) image[i] = gfx_window_acquire(gfx, w[i], &width, &height);
  CHECK_STR(r.log, "window_acquire #1\nwindow_acquire #2 may wait\nwindow_acquire #3\n");
  CHECK(!gfx_window_acquire(gfx, w[1], &width, &height).id);
  EXPECT_DIAG(&r, "gfx.window-twice", "twice");
  gfx_texture_desc info;
  CHECK(gfx_texture_info(gfx, image[1], &info));
  CHECK(info.width == 640 && info.height == 480 && info.format == GFX_BGRA8 && info.target);
  gfx_texture_destroy(gfx, image[1]);
  EXPECT_DIAG(&r, "gfx.not-yours", "window's image");
  uint8_t pixel[4] = {0};
  CHECK(!gfx_texture_write(gfx, image[1], &(gfx_region){.width = 1, .height = 1}, pixel, 4));
  EXPECT_DIAG(&r, "gfx.write-target", "window's image");
  CHECK(!gfx_readback_request(gfx, image[1]).id);
  EXPECT_DIAG(&r, "gfx.readback-window", "window's image");
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image[1], .name = "screen"});
  gfx_set_texture(gfx, GFX_FRAGMENT, 0, image[2], (gfx_sampler){0});
  EXPECT_DIAG(&r, "gfx.texture-unreadable", "window's image");
  gfx_window_detach(gfx, w[2]);
  EXPECT_DIAG(&r, "gfx.window-in-pass", "detached");
  gfx_pass_end(gfx);
  gfx_window_detach(gfx, w[1]); // Its image dies with it, and the next window sets the pace.
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image[1], .name = "gone"});
  EXPECT_DIAG(&r, "gfx.old-frame", "window's image");
  gfx_pass_end(gfx);
  gfx_frame_end(gfx);

  gfx_frame_begin(gfx);
  recording_clear(&r);
  gfx_window_acquire(gfx, w[2], &width, &height);
  CHECK_STR(r.log, "window_acquire #3 may wait\n");
  r.minimised = true;
  CHECK(!gfx_window_acquire(gfx, w[0], &width, &height).id && !width);
  CHECK_INT(r.diag_count, 0); // Being minimised is no mistake.
  gfx_frame_end(gfx);
  r.fail = "window_acquire";
  for (int i = 0; i < 2; i++) {
    gfx_frame_begin(gfx);
    CHECK(!gfx_window_acquire(gfx, w[0], &width, &height).id);
    gfx_frame_end(gfx);
  }
  EXPECT_DIAG(&r, "gfx.window-image", "made to fail");
  gfx_window_detach(gfx, w[0]);
  gfx_window_detach(gfx, w[0]); // Harmless.
  gfx_frame_begin(gfx);
  gfx_window_acquire(gfx, w[0], &width, &height);
  EXPECT_DIAG(&r, "gfx.window-detached", "not attached");
  gfx_frame_end(gfx);
  r.fail = "window_attach";
  CHECK(!gfx_window_attach(gfx, w[1], false));
  EXPECT_DIAG(&r, "gfx.window-failed", "made to fail");
  // A failure to attach must not hide a later failure of the same window's image.
  r.fail = NULL;
  r.minimised = false;
  CHECK(gfx_window_attach(gfx, w[1], false));
  r.fail = "window_acquire";
  gfx_frame_begin(gfx);
  CHECK(!gfx_window_acquire(gfx, w[1], &width, &height).id);
  EXPECT_DIAG(&r, "gfx.window-image", "made to fail");
  gfx_frame_end(gfx);
  recording_close(&r);
}

TEST(readback) {
  kit k;
  kit_open(&k);
  uint32_t w = 1, h = 1;
  CHECK(!gfx_readback_request(k.gfx, k.target).id);
  EXPECT_DIAG(&k.r, "gfx.readback-time", "outside a frame");
  gfx_frame_begin(k.gfx);
  CHECK(!gfx_readback_request(k.gfx, k.image).id);
  EXPECT_DIAG(&k.r, "gfx.readback-format", "\"hero\"");
  CHECK(!gfx_readback_request(k.gfx, k.layers).id);
  EXPECT_DIAG(&k.r, "gfx.readback-format", "\"pages\"");
  gfx_readback readback = gfx_readback_request(k.gfx, k.target);
  gfx_texture_destroy(k.gfx, k.target); // The copy does not need it any more.
  CHECK(readback.id && !gfx_readback_poll(k.gfx, readback, &w, &h) && !w && !h);
  gfx_frame_end(k.gfx);
  CHECK(gfx_readback_poll(k.gfx, readback, &w, &h) != NULL);
  CHECK(w == 64 && h == 32);
  gfx_readback_release(k.gfx, readback);
  CHECK(!gfx_readback_poll(k.gfx, readback, &w, &h));
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "readback");
  recording_close(&k.r);
}

static void call_everything(kit *k, SDL_Window *window) {
  gfx_device *gfx = k->gfx;
  uint32_t w, h;
  gfx_slice slice;
  gfx_texture_desc info, texture = {.width = 1, .height = 1, .format = GFX_R8};
  uint8_t pixels[64] = {0};
  CHECK(!gfx_frame_begin(gfx) && !gfx_window_attach(gfx, window, true));
  CHECK(!gfx_window_acquire(gfx, window, &w, &h).id);
  CHECK(!gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 4}).id && !gfx_texture_create(gfx, &texture).id);
  gfx_shader_desc shader = shader_desc();
  gfx_pipeline_desc pipeline = pipeline_desc(k->shader);
  CHECK(!gfx_shader_create(gfx, &shader).id && !gfx_pipeline_create(gfx, &pipeline).id);
  CHECK(!gfx_buffer_write(gfx, k->vertices, 0, pixels, 4));
  CHECK(!gfx_texture_write(gfx, k->image, NULL, pixels, 64) && !gfx_texture_info(gfx, k->image, &info));
  CHECK(!gfx_stream(gfx, false, 16, &slice) && !slice.buffer.id);
  begin_pass(k);
  bind_all(k);
  gfx_viewport(gfx, 0, 0, 1, 1);
  gfx_scissor(gfx, 0, 0, 1, 1);
  gfx_set_uniforms(gfx, 0, pixels, 16);
  gfx_draw(gfx, 0, 6, 1);
  gfx_pass_end(gfx);
  gfx_readback readback = gfx_readback_request(gfx, k->target);
  CHECK(!readback.id && !gfx_readback_poll(gfx, readback, &w, &h));
  gfx_readback_release(gfx, readback);
  gfx_texture_destroy(gfx, k->image);
  gfx_buffer_destroy(gfx, k->vertices);
  gfx_shader_destroy(gfx, k->shader);
  gfx_pipeline_destroy(gfx, k->pipeline);
  gfx_wait_idle(gfx);
  CHECK(!gfx_frame_end(gfx));
}

TEST(a_lost_device_does_nothing) {
  static const char *const moments[] = {"frame_begin", "frame_end"};
  for (int i = 0; i < 2; i++) {
    kit k;
    kit_open(&k);
    int storage;
    SDL_Window *window = (SDL_Window *)(void *)&storage; // Only its address matters.
    gfx_window_attach(k.gfx, window, true);
    CHECK(!gfx_lost(k.gfx));
    k.r.fail = moments[i];
    CHECK(gfx_frame_begin(k.gfx) == (i == 1));
    if (i == 1) {
      gfx_slice slice;
      uint32_t w, h;
      gfx_window_acquire(k.gfx, window, &w, &h);
      gfx_stream(k.gfx, false, 2u << 20, &slice);
      begin_pass(&k);
      gfx_texture_destroy(k.gfx, k.layers);
      gfx_pass_end(k.gfx);
      CHECK(!gfx_frame_end(k.gfx));
    }
    CHECK(gfx_lost(k.gfx));
    EXPECT_DIAG(&k.r, "gfx.device-lost", "made to fail");
    recording_clear(&k.r);
    call_everything(&k, window);
    CHECK_STR(k.r.log, "");
    CHECK_INT(k.r.diag_count, 0);
    gfx_window_detach(k.gfx, window); // The app still destroys its windows.
    CHECK_INT(recording_count(&k.r, "window_destroy"), 1);
    recording_close(&k.r);
  }
}

TEST(destroy_frees_everything_in_any_state) {
  kit k;
  kit_open(&k);
  gfx_slice slice;
  gfx_frame_begin(k.gfx);
  gfx_stream(k.gfx, false, 16, &slice);
  gfx_readback_request(k.gfx, k.target);
  begin_pass(&k);
  gfx_buffer_destroy(k.gfx, k.vertices);
  recording_close(&k.r); // In the middle of a pass.
  gfx_destroy(NULL);
}

TEST(long_names_are_cut_between_characters) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  char name[200] = "x";
  for (int i = 0; i < 60; i++) strcat(name, "\xC3\xA4"); // Two bytes each, starting at an odd place.
  CHECK(!gfx_buffer_create(gfx, &(gfx_buffer_desc){.name = name}).id);
  CHECK_INT(r.diag_count, 1);
  CHECK(bas_utf8_valid(bas_str(r.diag_message)));
  CHECK(strstr(r.diag_message, "\xC3\xA4\"") != NULL);
  recording_close(&r);
}
