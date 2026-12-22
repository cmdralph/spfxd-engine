#include "gfx/gfx.h"
#include "test.h"

#include <stddef.h>
#include <stdlib.h>

// A container with one of everything: a plain variant, a depth-only one, two languages and three parameters.
typedef struct {
  spfx_shader_header header;
  spfx_shader_variant variants[2];
  spfx_shader_stage stages[4];
  spfx_shader_param params[3];
  char strings[24];
  uint32_t spirv[2][6];
  char metal[2][16];
} sample;
_Static_assert(sizeof(sample) == 56 + 16 + 128 + 96 + 24 + 48 + 32, "the sample has no padding");

static spfx_shader_stage stage(uint16_t id, spfx_shader_stage_kind kind, spfx_shader_target target,
                               size_t offset, uint32_t bytes) {
  spfx_shader_stage s = {.id = id,
                         .stage = (uint8_t)kind,
                         .target = (uint8_t)target,
                         .uniform_count = 2,
                         .code_offset = (uint32_t)offset,
                         .code_bytes = bytes};
  if (kind == SPFX_SHADER_STAGE_FRAGMENT) {
    s.texture_count = 3; // Slot 1 is unused.
    s.texture_kinds[0] = SPFX_SHADER_TEXTURE_2D_ARRAY;
    s.texture_kinds[2] = SPFX_SHADER_TEXTURE_2D;
  }
  return s;
}

static sample good(void) {
  sample s = {
      .header = {.magic = SPFX_SHADER_MAGIC,
                 .version = SPFX_SHADER_VERSION,
                 .total_bytes = sizeof(sample),
                 .kind = SPFX_SHADER_KIND_MATERIAL,
                 .variant_count = 2,
                 .variant_offset = offsetof(sample, variants),
                 .stage_count = 4,
                 .stage_offset = offsetof(sample, stages),
                 .param_count = 3,
                 .param_offset = offsetof(sample, params),
                 .string_bytes = sizeof(s.strings),
                 .string_offset = offsetof(sample, strings),
                 .params_block_bytes = 32},
      .variants = {{.geometry = SPFX_SHADER_GEOMETRY_SPRITE, .vertex = 0, .fragment = 7},
                   {.geometry = SPFX_SHADER_GEOMETRY_MESH,
                    .pass = SPFX_SHADER_PASS_SHADOW,
                    .flags = SPFX_SHADER_VARIANT_CUTOUT,
                    .vertex = 0,
                    .fragment = SPFX_SHADER_NO_STAGE}},
      .stages = {stage(0, SPFX_SHADER_STAGE_VERTEX, SPFX_SHADER_TARGET_SPIRV, offsetof(sample, spirv[0]), 24),
                 stage(0, SPFX_SHADER_STAGE_VERTEX, SPFX_SHADER_TARGET_MSL, offsetof(sample, metal[0]), 16),
                 stage(7, SPFX_SHADER_STAGE_FRAGMENT, SPFX_SHADER_TARGET_SPIRV, offsetof(sample, spirv[1]),
                       24),
                 stage(7, SPFX_SHADER_STAGE_FRAGMENT, SPFX_SHADER_TARGET_MSL, offsetof(sample, metal[1]),
                       13)},
      .params = {{.name = 0, .type = SPFX_SHADER_PARAM_FLOAT, .location = 12, .value = {1}, .maximum = 2},
                 {.name = 6, .type = SPFX_SHADER_PARAM_COLOR, .location = 16, .value = {1, 1, 1, 1}},
                 {.name = 11, .type = SPFX_SHADER_PARAM_IMAGE, .location = SPFX_TEX_USER}},
      .strings = "speed\0tint\0noise",
      .spirv = {{0x07230203, 0x00010000}, {0x07230203, 0x00010000}},
      .metal = {"vertex source..", "fragment src"},
  };
  return s;
}

typedef struct {
  int count;
  char text[512];
} heard;
static void hear(void *user, const spfx_diag *d) {
  heard *h = user;
  h->count++;
  snprintf(h->text, sizeof(h->text), "%s: %s", d->code, d->message);
}

// Opens an exact-size copy, so that the address sanitizer sees a read past the end.
static bool opens(const void *bytes, size_t size, heard *h) {
  void *copy = malloc(size ? size : 1);
  if (!copy) return false;
  memcpy(copy, bytes, size);
  *h = (heard){0};
  gfx_container c;
  bool ok = gfx_container_open(copy, size, (spfx_diag_sink){hear, h}, &c);
  CHECK_INT(h->count, ok ? 0 : 1);
  CHECK(ok ? c.size == size : !c.bytes);
  free(copy);
  return ok;
}

TEST(container_gives_the_stages_of_a_variant) {
  sample s = good();
  heard h = {0};
  gfx_container c;
  CHECK(gfx_container_open(&s, sizeof(s), (spfx_diag_sink){hear, &h}, &c));
  CHECK_STR(h.text, "");

  gfx_shader_desc d;
  CHECK(gfx_container_variant(&c, SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 0,
                              SPFX_SHADER_TARGET_MSL, &d));
  CHECK_STR(d.vertex.code, "vertex source..");
  CHECK_INT(d.vertex.bytes, 16);
  CHECK_INT(d.vertex.uniform_count, 2);
  CHECK_INT(d.vertex.texture_count, 0);
  CHECK_STR(d.fragment.code, "fragment src");
  CHECK_INT(d.fragment.bytes, 13);
  CHECK_INT(d.fragment.texture_count, 3);
  CHECK_INT(d.fragment.texture_kinds[0], SPFX_SHADER_TEXTURE_2D_ARRAY);
  CHECK_INT(d.fragment.texture_kinds[1], SPFX_SHADER_TEXTURE_UNUSED);
  CHECK_INT(d.fragment.texture_kinds[2], SPFX_SHADER_TEXTURE_2D);

  CHECK(gfx_container_variant(&c, SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 0,
                              SPFX_SHADER_TARGET_SPIRV, &d));
  CHECK(d.vertex.code == s.spirv[0] && d.fragment.code == s.spirv[1]);
  CHECK(gfx_container_variant(&c, SPFX_SHADER_GEOMETRY_MESH, SPFX_SHADER_PASS_SHADOW,
                              SPFX_SHADER_VARIANT_CUTOUT, SPFX_SHADER_TARGET_MSL, &d));
  CHECK(d.vertex.code && !d.fragment.code && !d.fragment.bytes);
}

TEST(container_says_no_to_a_variant_or_language_it_lacks) {
  sample s = good();
  heard h = {0};
  gfx_container c;
  CHECK(gfx_container_open(&s, sizeof(s), (spfx_diag_sink){hear, &h}, &c));
  static const struct {
    spfx_shader_geometry geometry;
    spfx_shader_pass pass;
    uint32_t flags;
    spfx_shader_target target;
  } missing[] = {
      {SPFX_SHADER_GEOMETRY_SKINNED, SPFX_SHADER_PASS_COLOR, 0, SPFX_SHADER_TARGET_MSL},
      {SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_SHADOW, 0, SPFX_SHADER_TARGET_MSL},
      {SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 1, SPFX_SHADER_TARGET_MSL},
      {SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 256, SPFX_SHADER_TARGET_MSL},
      {SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 0, SPFX_SHADER_TARGET_GLSL410},
  };
  for (size_t i = 0; i < sizeof(missing) / sizeof(missing[0]); i++) {
    gfx_shader_desc d;
    memset(&d, 0xFF, sizeof(d));
    CHECK(!gfx_container_variant(&c, missing[i].geometry, missing[i].pass, missing[i].flags,
                                 missing[i].target, &d));
    CHECK(!d.vertex.code && !d.fragment.code);
  }

  // One stage of the two is missing in this language: half a shader is none.
  s.stages[3].target = SPFX_SHADER_TARGET_ESSL300;
  CHECK(gfx_container_open(&s, sizeof(s), (spfx_diag_sink){hear, &h}, &c));
  gfx_shader_desc d;
  CHECK(!gfx_container_variant(&c, SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 0,
                               SPFX_SHADER_TARGET_MSL, &d));
  CHECK(!d.vertex.code);

  // A container that never opened holds nothing.
  CHECK(!gfx_container_variant(&(gfx_container){0}, SPFX_SHADER_GEOMETRY_CUSTOM, SPFX_SHADER_PASS_COLOR, 0,
                               SPFX_SHADER_TARGET_MSL, &d));
}

TEST(container_refuses_every_truncation) {
  sample s = good();
  heard h;
  CHECK(opens(&s, sizeof(s), &h));
  for (size_t size = 0; size < sizeof(s); size++) CHECK(!opens(&s, size, &h));
  // The same with a header that agrees with the shorter size.
  for (uint32_t size = sizeof(s.header); size < sizeof(s) - 3; size++) {
    s.header.total_bytes = size;
    CHECK(!opens(&s, size, &h));
  }
  CHECK(!gfx_container_open(NULL, 0, (spfx_diag_sink){hear, &h}, &(gfx_container){0}));
}

// Changes one field of a good container and expects the refusal that names it.
#define REFUSED(change, words)                                                                               \
  do {                                                                                                       \
    sample s = good();                                                                                       \
    s.change;                                                                                                \
    heard h;                                                                                                 \
    CHECK(!opens(&s, sizeof(s), &h));                                                                        \
    if (!strstr(h.text, words)) test_fail(__FILE__, __LINE__, "%s: \"%s\"", #change, h.text);                \
  } while (0)

TEST(container_refuses_a_wrong_header) {
  REFUSED(header.magic ^= 1, "isn't a compiled shader");
  REFUSED(header.version = 2, "shader.version: A compiled shader has format version 2");
  REFUSED(header.total_bytes += 4, "its size");
  REFUSED(header.kind = 2, "header holds an unknown value");
  REFUSED(header.reserved = 1, "header holds an unknown value");
  REFUSED(header.variant_count = 0, "too many or too few");
  REFUSED(header.variant_count = 17, "too many or too few");
  REFUSED(header.stage_count = 0, "too many or too few");
  REFUSED(header.stage_count = 129, "too many or too few");
  REFUSED(header.param_count = 65, "too many or too few");
  REFUSED(header.params_block_bytes = 4112, "impossible size");
  REFUSED(header.params_block_bytes = 20, "impossible size");
  REFUSED(header.variant_offset = 52, "table lies outside");
  REFUSED(header.variant_offset += 2, "table lies outside");
  REFUSED(header.variant_offset = sizeof(sample) - 8, "table lies outside");
  REFUSED(header.stage_offset = 0xFFFFFFFC, "table lies outside");
  REFUSED(header.stage_offset += 1, "table lies outside");
  REFUSED(header.param_offset = sizeof(sample) - 92, "table lies outside");
  REFUSED(header.param_offset += 2, "table lies outside");
  REFUSED(header.string_offset = sizeof(sample), "table lies outside");
  REFUSED(header.string_offset += 1, "table lies outside");
  REFUSED(header.string_bytes = 0xFFFFFFFF, "table lies outside");
  REFUSED(strings[23] = 'x', "names have no end");
}

TEST(container_refuses_a_wrong_stage) {
  REFUSED(stages[0].id = SPFX_SHADER_NO_STAGE, "stage holds an unknown value");
  REFUSED(stages[0].stage = 0, "stage holds an unknown value");
  REFUSED(stages[0].stage = 3, "stage holds an unknown value");
  REFUSED(stages[0].target = 0, "stage holds an unknown value");
  REFUSED(stages[0].target = 5, "stage holds an unknown value");
  REFUSED(stages[0].reserved = 1, "stage holds an unknown value");
  REFUSED(stages[0].uniform_count = 5, "too many slots");
  REFUSED(stages[0].texture_count = 17, "too many slots");
  REFUSED(stages[2].texture_kinds[0] = 4, "unknown kind of image");
  REFUSED(stages[2].texture_kinds[3] = 1, "unknown kind of image");
  REFUSED(stages[2].texture_kinds[2] = 0, "counts its images wrongly");
  REFUSED(stages[1].target = SPFX_SHADER_TARGET_SPIRV, "contradict");
  REFUSED(stages[1].stage = SPFX_SHADER_STAGE_FRAGMENT, "contradict");
  REFUSED(stages[0].code_offset = 0, "code lies outside");
  REFUSED(stages[0].code_offset += 2, "code lies outside");
  REFUSED(stages[0].code_offset = 0xFFFFFFFC, "code lies outside");
  REFUSED(stages[0].code_bytes = 0, "code lies outside");
  REFUSED(stages[0].code_bytes = 0xFFFFFFFC, "code lies outside");
  REFUSED(stages[0].code_bytes = 23, "cut off");
  REFUSED(metal[0][15] = 'x', "no proper end");
  REFUSED(metal[0][4] = 0, "no proper end");
}

TEST(container_refuses_a_wrong_variant) {
  REFUSED(variants[0].geometry = 4, "variant holds an unknown value");
  REFUSED(variants[0].pass = 2, "variant holds an unknown value");
  REFUSED(variants[0].flags = 2, "variant holds an unknown value");
  REFUSED(variants[0].reserved = 1, "variant holds an unknown value");
  REFUSED(variants[0].vertex = 3, "isn't there");
  REFUSED(variants[0].vertex = 7, "isn't there"); // A fragment stage.
  REFUSED(variants[0].vertex = SPFX_SHADER_NO_STAGE, "isn't there");
  REFUSED(variants[0].fragment = 3, "isn't there");
  REFUSED(variants[0].fragment = 0, "isn't there"); // A vertex stage.
  REFUSED(variants[1] = s.variants[0], "same variant twice");
}

TEST(container_refuses_a_wrong_parameter) {
  REFUSED(params[0].type = 0, "no known type");
  REFUSED(params[0].type = 8, "no known type");
  REFUSED(params[0].location = 32, "outside its block");
  REFUSED(params[0].location = 13, "outside its block");
  REFUSED(params[1].location = 20, "outside its block");
  REFUSED(params[2].location = SPFX_TEX_USER - 1, "outside its block");
  REFUSED(params[2].location = 16, "outside its block");
  REFUSED(params[0].value[3] = NAN, "impossible number");
  REFUSED(params[0].minimum = -INFINITY, "impossible number");
  REFUSED(params[0].minimum = 3, "impossible number");
  REFUSED(params[0].name = 24, "no proper name");
  REFUSED(params[0].name = 5, "no proper name"); // Empty.
  REFUSED(strings[1] = (char)0xC0, "no proper name");
  REFUSED(params[1].name = 0, "the same name");
}

TEST(container_refuses_misaligned_and_oversized_bytes) {
  _Alignas(16) uint8_t bytes[sizeof(sample) + 1];
  sample s = good();
  memcpy(bytes + 1, &s, sizeof(s));
  heard h = {0};
  gfx_container c;
  CHECK(!gfx_container_open(bytes + 1, sizeof(s), (spfx_diag_sink){hear, &h}, &c));
  CHECK(strstr(h.text, "isn't aligned") != NULL);
  // The size alone is enough to refuse, before anything is read.
  CHECK(!gfx_container_open(&s, (size_t)SPFX_SHADER_MAX_BYTES + 1, (spfx_diag_sink){hear, &h}, &c));
  CHECK(strstr(h.text, "too large") != NULL);
}
