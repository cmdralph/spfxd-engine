// Several samples per pixel: what gfx refuses, and what reaches a backend.
#include "gfx/recording.h"
#include "test.h"

static gfx_texture texture(gfx_device *gfx, const char *name, gfx_format format, uint32_t samples) {
  return gfx_texture_create(
      gfx,
      &(gfx_texture_desc){
          .width = 64, .height = 32, .format = format, .target = true, .samples = samples, .name = name});
}

static gfx_shader shader(gfx_device *gfx) {
  gfx_shader_desc desc = {
      .vertex = {.code = "v", .bytes = 2}, .fragment = {.code = "f", .bytes = 2}, .name = "plain"};
  desc.fragment.texture_count = 1;
  desc.fragment.texture_kinds[0] = SPFX_SHADER_TEXTURE_2D;
  return gfx_shader_create(gfx, &desc);
}

static gfx_pipeline_desc pipeline(gfx_shader shader, uint32_t samples) {
  return (gfx_pipeline_desc){.shader = shader,
                             .attributes = {{GFX_FLOAT2, 0, 0}},
                             .stride = {8},
                             .color_format = GFX_RGBA8,
                             .samples = samples,
                             .name = "smooth"};
}

// Checks that exactly one diagnostic was filed, with this code and these words, and forgets it.
static void expect_at(int line, recording *r, const char *code, const char *words) {
  if (r->diag_count != 1 || strcmp(r->diag_code, code) != 0 || !strstr(r->diag_message, words))
    test_fail(__FILE__, line, "expected one %s with \"%s\", got %d, the last being %s: %s", code, words,
              r->diag_count, r->diag_code, r->diag_message);
  r->diag_count = 0;
}
#define EXPECT(code, words) expect_at(__LINE__, &r, code, words)

TEST(samples_are_refused_where_they_make_no_sense) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  const struct {
    gfx_texture_desc desc;
    const char *code, *words;
  } bad[] = {
      {{.format = GFX_RGBA8, .target = true, .samples = 2, .name = "two"}, "gfx.samples", "draws with 4"},
      {{.format = GFX_RGBA8, .target = true, .samples = 8, .name = "eight"}, "gfx.samples", "8 samples"},
      {{.format = GFX_RGBA8, .samples = 4, .name = "plain"}, "gfx.texture-target", "\"plain\""},
      {{.format = GFX_RGBA8, .layers = 2, .target = true, .samples = 4, .name = "pages"},
       "gfx.texture-target",
       "\"pages\""},
      {{.format = GFX_RGBA8_SRGB, .target = true, .samples = 4, .name = "encoded"}, "gfx.samples", "format"},
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    gfx_texture_desc desc = bad[i].desc;
    desc.width = desc.height = 4;
    CHECK(!gfx_texture_create(gfx, &desc).id);
    EXPECT(bad[i].code, bad[i].words);
  }

  gfx_shader plain = shader(gfx);
  gfx_pipeline_desc p = pipeline(plain, 3);
  CHECK(!gfx_pipeline_create(gfx, &p).id);
  EXPECT("gfx.samples", "\"smooth\"");
  p.samples = 4;
  p.name = "window";
  p.color_format = GFX_BGRA8;
  CHECK(!gfx_pipeline_create(gfx, &p).id); // Only a window has it, and a window has one sample.
  EXPECT("gfx.samples", "format");
  p = pipeline(plain, 1);
  p.alpha_to_coverage = true;
  CHECK(!gfx_pipeline_create(gfx, &p).id);
  EXPECT("gfx.pipeline-coverage", "\"smooth\"");
  p.samples = 4;
  p.blend = true;
  p.name = "blended";
  CHECK(!gfx_pipeline_create(gfx, &p).id);
  EXPECT("gfx.pipeline-coverage", "\"blended\"");
  p.blend = false;
  CHECK(gfx_pipeline_create(gfx, &p).id);
  CHECK_INT(r.diag_count, 0);
  recording_close(&r);
}

TEST(a_card_with_one_sample_refuses_more) {
  recording r;
  recording_init(&r);
  r.caps.samples = 1;
  gfx_device *gfx = recording_start(&r);
  CHECK_INT(gfx_get_caps(gfx)->samples, 1);
  CHECK(texture(gfx, "one", GFX_RGBA8, 1).id);
  CHECK(texture(gfx, "none given", GFX_RGBA8, 0).id);
  CHECK_INT(r.diag_count, 0);
  CHECK(!texture(gfx, "four", GFX_RGBA8, 4).id);
  EXPECT("gfx.samples", "draws with 1");
  recording_close(&r);
}

TEST(samples_are_only_drawn_into) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  gfx_texture smooth = texture(gfx, "smooth", GFX_RGBA8, 4), result = texture(gfx, "result", GFX_RGBA8, 1);
  uint8_t pixels[64 * 32 * 4] = {0};
  CHECK(!gfx_texture_write(gfx, smooth, NULL, pixels, sizeof pixels));
  EXPECT("gfx.write-target", "\"smooth\"");
  CHECK(gfx_frame_begin(gfx));
  CHECK(!gfx_readback_request(gfx, smooth).id);
  EXPECT("gfx.readback-format", "\"smooth\"");
  gfx_texture other = texture(gfx, "other", GFX_RGBA8, 1);
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = other, .name = "read"});
  gfx_set_texture(gfx, GFX_FRAGMENT, 0, smooth, (gfx_sampler){0});
  EXPECT("gfx.texture-unreadable", "\"smooth\"");
  gfx_pass_end(gfx);
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = smooth, .resolve = result, .name = "feedback"});
  gfx_set_texture(gfx, GFX_FRAGMENT, 0, result, (gfx_sampler){0});
  EXPECT("gfx.texture-feedback", "\"result\"");
  gfx_pass_end(gfx);
  CHECK(gfx_frame_end(gfx));
  recording_close(&r);
}

TEST(passes_with_samples_need_a_fitting_result) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  gfx_texture smooth = texture(gfx, "smooth", GFX_RGBA8, 4), result = texture(gfx, "result", GFX_RGBA8, 1);
  gfx_texture depth = texture(gfx, "depth", GFX_DEPTH, 4), flat = texture(gfx, "flat", GFX_DEPTH, 1);
  gfx_texture srgb = texture(gfx, "encoded", GFX_RGBA8_SRGB, 1), more = texture(gfx, "more", GFX_RGBA8, 4);
  gfx_texture small = gfx_texture_create(
      gfx,
      &(gfx_texture_desc){.width = 8, .height = 32, .format = GFX_RGBA8, .target = true, .name = "small"});
  gfx_shader plain = shader(gfx);
  gfx_pipeline_desc p = pipeline(plain, 1);
  gfx_pipeline one = gfx_pipeline_create(gfx, &p);
  p = pipeline(plain, 4);
  gfx_pipeline four = gfx_pipeline_create(gfx, &p);
  CHECK_INT(r.diag_count, 0);
  CHECK(gfx_frame_begin(gfx));
  recording_clear(&r);
  const struct {
    gfx_pass_desc desc;
    const char *code, *words;
  } bad[] = {
      {{.color = smooth, .name = "lost"}, "gfx.pass-resolve", "nothing to resolve"},
      {{.color = result, .resolve = result, .name = "flat"}, "gfx.pass-resolve", "no samples"},
      {{.depth = depth, .resolve = result, .name = "no colour"}, "gfx.pass-resolve", "no samples"},
      {{.color = smooth, .resolve = more, .name = "a"}, "gfx.pass-resolve", "\"more\""},
      {{.color = smooth, .resolve = srgb, .name = "b"}, "gfx.pass-resolve", "\"encoded\""},
      {{.color = smooth, .resolve = small, .name = "c"}, "gfx.pass-resolve", "\"small\""},
      {{.color = smooth, .resolve = result, .color_load = GFX_LOAD_KEEP, .name = "d"},
       "gfx.pass-resolve",
       "keep samples"},
      {{.color = smooth, .depth = flat, .resolve = result, .name = "e"}, "gfx.pass-samples", "1 for depth"},
      {{.color = result, .depth = depth, .name = "f"}, "gfx.pass-samples", "4 for depth"},
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    gfx_pass_begin(gfx, &bad[i].desc);
    EXPECT(bad[i].code, bad[i].words);
    gfx_pass_end(gfx);
  }
  CHECK_STR(r.log, "");

  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = smooth, .resolve = result, .name = "good"});
  CHECK_INT(recording_count(&r, " resolve #"), 1);
  gfx_set_pipeline(gfx, four);
  CHECK_INT(r.diag_count, 0);
  gfx_set_pipeline(gfx, one);
  EXPECT("gfx.pipeline-target", "\"smooth\"");
  gfx_pass_end(gfx);
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = result, .name = "plain"});
  CHECK_INT(recording_count(&r, " resolve #"), 1);
  gfx_set_pipeline(gfx, one);
  CHECK_INT(r.diag_count, 0);
  gfx_set_pipeline(gfx, four);
  EXPECT("gfx.pipeline-target", "\"smooth\"");
  gfx_pass_end(gfx);
  CHECK(gfx_frame_end(gfx));
  recording_close(&r);
}
