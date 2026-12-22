#include "gfx/gfx.h"
#include "render/render_list.h"
#include "shader/cook.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stddef.h>

#define ALL_LANGUAGES 0x1Eu

typedef struct {
  char text[4096];
  int count;
} heard;
static void hear(void *user, const spfx_diag *d) {
  heard *h = user;
  size_t at = strlen(h->text);
  snprintf(h->text + at, sizeof(h->text) - at, "%s%s:%d %s", h->count++ ? "\n" : "", d->path ? d->path : "?",
           d->line, d->message);
}

// Loading the compiler takes about a second, so all tests here share one.
static shd_slang *compiler(void) {
  static shd_slang *slang;
  if (!slang) slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){0});
  return slang;
}

static char *load(const char *path, spfx_str *text) {
  size_t size = 0;
  char *data = SDL_LoadFile(path, &size);
  if (!data) test_fail(__FILE__, __LINE__, "can't read %s", path);
  *text = (spfx_str){data ? data : "", data ? size : 0};
  return data;
}

// The engine's module, wherever it's imported, and nothing else.
static bool read_module(void *user, const char *path, spfx_str *text) {
  const char *slash = strrchr(path, '/');
  if (strcmp(slash ? slash + 1 : path, "spfx.slang") != 0) return false;
  *text = *(const spfx_str *)user;
  return true;
}

static bool cook(const char *path, spfx_str source, int variant_count, heard *h, shd_cooked *out) {
  static const shd_variant variants[] = {
      {SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, 0},
      {SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, SPFX_SHADER_VARIANT_CUTOUT}};
  *h = (heard){0};
  *out = (shd_cooked){0};
  if (!compiler()) return false;
  spfx_str module;
  char *data = load("shaders/spfx.slang", &module);
  shd_cook_desc desc = {.path = path,
                        .source = source,
                        .variants = variants,
                        .variant_count = variant_count,
                        .targets = ALL_LANGUAGES,
                        .reader = {read_module, &module},
                        .diag = {hear, h}};
  bool ok = shd_cook(compiler(), (spfx_allocator){0}, &desc, out);
  SDL_free(data);
  return ok;
}

static bool open_variant(const shd_cooked *cooked, uint32_t flags, spfx_shader_target target,
                         gfx_shader_desc *d) {
  gfx_container c;
  return gfx_container_open(cooked->bytes, cooked->size, (spfx_diag_sink){0}, &c) &&
         gfx_container_variant(&c, SPFX_SHADER_GEOMETRY_SPRITE, SPFX_SHADER_PASS_COLOR, flags, target, d);
}

// Reads a cooked stage back, to see what a graphics system will see.
static bool reflect(bas_arena *arena, const gfx_stage_code *code, shd_stage stage, shd_unit *unit) {
  *unit = (shd_unit){.stage = stage, .words = code->bytes / 4};
  unit->code = memcpy(bas_arena_alloc(arena, code->bytes), code->code, code->bytes);
  return shd_reflect(arena, &(shd_sources){0}, unit);
}

static const shd_resource *resource(const shd_resource *items, int count, const char *name) {
  for (int i = 0; i < count; i++)
    if (!strcmp(items[i].name, name)) return &items[i];
  test_fail(__FILE__, __LINE__, "%s isn't in the shader", name);
  return NULL;
}

// Vulkan 1.0 takes SPIR-V 1.0 only, whose entry points list their inputs and outputs and nothing else.
static bool is_spirv_1_0(const gfx_stage_code *code) {
  const uint32_t *words = code->code;
  size_t count = code->bytes / 4;
  if (count < 5 || words[1] != 0x10000) return false;
  enum { ENTRY_POINT = 15, VARIABLE = 59, INPUT = 1, OUTPUT = 3, INTERFACE = 32 }; // As SPIR-V numbers them.
  uint32_t listed[INTERFACE];
  int listed_count = 0, found = 0;
  for (size_t at = 5; at < count && words[at] >> 16; at += words[at] >> 16) {
    const uint32_t *w = words + at;
    uint32_t op = w[0] & 0xFFFF, length = w[0] >> 16;
    if (op == ENTRY_POINT) {
      uint32_t i = 3;
      while (i < length && w[i] >> 24) i++; // The name ends in the word whose last byte is 0.
      for (i++; i < length && listed_count < INTERFACE; i++) listed[listed_count++] = w[i];
    }
    if (op != VARIABLE) continue;
    for (int i = 0; i < listed_count; i++)
      if (listed[i] == w[2]) found += w[3] == INPUT || w[3] == OUTPUT;
  }
  return listed_count > 0 && found == listed_count;
}

TEST(cook_gives_every_engine_shader_in_every_language) {
  int count = 0, cooked_count = 0;
  char **files = SDL_GlobDirectory("shaders", "*.slang", 0, &count);
  for (int i = 0; i < count; i++) {
    if (!strcmp(files[i], "spfx.slang")) continue;
    char path[256];
    snprintf(path, sizeof(path), "shaders/%s", files[i]);
    spfx_str source;
    char *data = load(path, &source);
    int variants = data && strstr(data, "SPFX_CUTOUT") ? 2 : 1;
    heard h;
    shd_cooked cooked;
    CHECK(cook(path, source, variants, &h, &cooked));
    CHECK_STR(h.text, "");
    for (uint32_t flags = 0; flags < (uint32_t)variants; flags++)
      for (int target = SPFX_SHADER_TARGET_SPIRV; target <= SPFX_SHADER_TARGET_ESSL300; target++) {
        gfx_shader_desc d;
        CHECK(open_variant(&cooked, flags, (spfx_shader_target)target, &d) && d.fragment.code);
        if (target != SPFX_SHADER_TARGET_SPIRV) continue;
        if (!is_spirv_1_0(&d.vertex) || !is_spirv_1_0(&d.fragment))
          test_fail(__FILE__, __LINE__, "%s isn't plain SPIR-V 1.0", path);
      }
    cooked_count++;
    shd_cooked_free((spfx_allocator){0}, &cooked);
    SDL_free(data);
  }
  SDL_free(files);
  CHECK(cooked_count >= 3);
}

static void check_input(const shd_unit *u, uint32_t location, shd_scalar scalar, uint32_t components) {
  for (int i = 0; i < u->input_count; i++) {
    if (u->inputs[i].location != location) continue;
    CHECK_INT(u->inputs[i].locations, 1);
    CHECK_INT(u->inputs[i].scalar, scalar);
    CHECK_INT(u->inputs[i].components, components);
    return;
  }
  test_fail(__FILE__, __LINE__, "there's no vertex input at location %u", location);
}

#define CHECK_MEMBER(block, index, type, member)                                                             \
  do {                                                                                                       \
    CHECK((index) < (block)->member_count);                                                                  \
    if ((index) >= (block)->member_count) break;                                                             \
    CHECK_STR((block)->members[index].name, #member);                                                        \
    CHECK_INT((block)->members[index].offset, offsetof(type, member));                                       \
  } while (0)

TEST(cook_lays_data_out_like_the_renderer) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  spfx_str source;
  char *data = load("shaders/sprite.slang", &source);
  heard h;
  shd_cooked cooked;
  gfx_shader_desc d;
  shd_unit vertex, fragment;
  if (cook("shaders/sprite.slang", source, 2, &h, &cooked) &&
      open_variant(&cooked, SPFX_SHADER_VARIANT_CUTOUT, SPFX_SHADER_TARGET_SPIRV, &d) &&
      reflect(&arena, &d.vertex, SHD_VERTEX, &vertex) &&
      reflect(&arena, &d.fragment, SHD_FRAGMENT, &fragment)) {
    const shd_resource *frame = resource(fragment.blocks, fragment.block_count, "spfx_frame");
    const shd_resource *pass = resource(vertex.blocks, vertex.block_count, "spfx_pass");
    const shd_resource *material = resource(fragment.blocks, fragment.block_count, "spfx_material");
    if (frame && pass && material) {
      CHECK_INT(frame->bytes, sizeof(rnd_gpu_frame));
      CHECK_INT(frame->member_count, 7);
      CHECK_MEMBER(frame, 0, rnd_gpu_frame, ambient);
      CHECK_MEMBER(frame, 1, rnd_gpu_frame, ambient_2d);
      CHECK_MEMBER(frame, 2, rnd_gpu_frame, camera_position);
      CHECK_MEMBER(frame, 3, rnd_gpu_frame, view_depth);
      CHECK_MEMBER(frame, 4, rnd_gpu_frame, slice);
      CHECK_MEMBER(frame, 5, rnd_gpu_frame, sun_direction);
      CHECK_MEMBER(frame, 6, rnd_gpu_frame, sun_color);
      CHECK_INT(pass->bytes, sizeof(rnd_gpu_pass));
      CHECK_INT(pass->member_count, 3);
      CHECK_MEMBER(pass, 0, rnd_gpu_pass, view_proj);
      CHECK_MEMBER(pass, 1, rnd_gpu_pass, viewport);
      CHECK_MEMBER(pass, 2, rnd_gpu_pass, mode);
      CHECK_INT(material->bytes, sizeof(rnd_gpu_material));
      CHECK_INT(material->member_count, 3);
      CHECK_MEMBER(material, 0, rnd_gpu_material, base_color);
      CHECK_MEMBER(material, 1, rnd_gpu_material, emissive);
      CHECK_MEMBER(material, 2, rnd_gpu_material, surface);
    }
    // The quad corner, then rnd_gpu_sprite field by field. `custom` isn't read yet.
    CHECK_INT(vertex.input_count, 7);
    check_input(&vertex, 0, SHD_FLOAT, 2);
    check_input(&vertex, 1, SHD_FLOAT, 3);
    check_input(&vertex, 2, SHD_FLOAT, 3);
    check_input(&vertex, 3, SHD_FLOAT, 3);
    check_input(&vertex, 4, SHD_UINT, 4);
    check_input(&vertex, 5, SHD_FLOAT, 4);
    check_input(&vertex, 6, SHD_UINT, 2);
  } else {
    test_fail(__FILE__, __LINE__, "sprite.slang doesn't cook: %s", h.text);
  }
  // Both variants have the same vertex stage, so it's stored once: three stages in four languages.
  if (cooked.bytes) CHECK_INT(((const spfx_shader_header *)(const void *)cooked.bytes)->stage_count, 12);
  shd_cooked_free((spfx_allocator){0}, &cooked);
  SDL_free(data);

  data = load("shaders/mesh.slang", &source);
  if (cook("shaders/mesh.slang", source, 1, &h, &cooked) &&
      open_variant(&cooked, 0, SPFX_SHADER_TARGET_SPIRV, &d) &&
      reflect(&arena, &d.vertex, SHD_VERTEX, &vertex)) {
    CHECK_INT(vertex.input_count, 7);
    check_input(&vertex, 0, SHD_FLOAT, 3); // spfx_mesh_vertex: position, normal, uv.
    check_input(&vertex, 1, SHD_FLOAT, 4);
    check_input(&vertex, 2, SHD_FLOAT, 2);
    check_input(&vertex, 3, SHD_FLOAT, 4); // rnd_gpu_mesh: three rows, then the tint.
    check_input(&vertex, 4, SHD_FLOAT, 4);
    check_input(&vertex, 5, SHD_FLOAT, 4);
    check_input(&vertex, 6, SHD_FLOAT, 4);
  } else {
    test_fail(__FILE__, __LINE__, "mesh.slang doesn't cook: %s", h.text);
  }
  shd_cooked_free((spfx_allocator){0}, &cooked);
  SDL_free(data);
  bas_arena_free(&arena);
}

#define STAGES(vertex, fragment)                                                                             \
  "struct V { float4 p : SV_Position; float2 uv : UV; nointerpolation uint n : N; };\n"                      \
  "[shader(\"vertex\")] V vertex_main(float3 p : POSITION) {\n"                                              \
  "  V v; v.p = float4(p, 1); v.uv = p.xy; v.n = 1; " vertex " return v; }\n"                                \
  "[shader(\"fragment\")] float4 fragment_main(V v) : SV_Target {\n"                                         \
  "  float4 c = float4(v.uv, float(v.n), 1); " fragment " return c; }\n"

// Resources of the engine beside others, declared in an order that differs from the slots.
static const char slots_source[] =
    "import spfx;\n"
    "struct Color { float4 value; };\n"
    "struct Nested { Color two[2]; };\n"
    "Sampler2D second;\n"
    "ConstantBuffer<Nested> both;\n"
    "ConstantBuffer<Color> last;\n"
    "Sampler2D first;\n"
    "Sampler2D unused;\n"
    "Sampler2DShadow shadow;\n"
    "Sampler2D in_vertex;\n" STAGES(
        "v.p = mul(spfx_pass.view_proj, v.p) + both.two[1].value + in_vertex.Load(int3(0, 0, 0));",
        "c += both.two[0].value * last.value * second.Sample(v.uv) + first.Sample(v.uv) + "
        "spfx_albedo.Sample(float3(v.uv, 0)) + spfx_lights.Load(int3(0, 0, 0)) * shadow.SampleCmp(v.uv, "
        "0.5);");

static void check_place(const shd_resource *items, int count, const char *name, uint32_t set,
                        uint32_t binding) {
  const shd_resource *r = resource(items, count, name);
  if (!r) return;
  if (r->declared_set != set || r->declared_binding != binding)
    test_fail(__FILE__, __LINE__, "%s is at set %u, binding %u", name, r->declared_set, r->declared_binding);
}

static void check_text(const char *text, const char *const *wanted, size_t count) {
  for (size_t i = 0; i < count; i++)
    if (!strstr(text, wanted[i])) test_fail(__FILE__, __LINE__, "\"%s\" isn't in:\n%s", wanted[i], text);
}
#define CHECK_TEXT(text, ...)                                                                                \
  check_text(text, (const char *const[]){__VA_ARGS__}, sizeof((const char *[]){__VA_ARGS__}) / sizeof(char *))

TEST(cook_gives_resources_their_slots) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  heard h;
  shd_cooked cooked;
  gfx_shader_desc d;
  CHECK(cook("slots.slang", bas_str(slots_source), 1, &h, &cooked));
  CHECK_STR(h.text, "");

  // SDL wants vertex images in set 0, vertex buffers in 1, fragment images in 2 and fragment buffers in 3.
  shd_unit v, f;
  if (open_variant(&cooked, 0, SPFX_SHADER_TARGET_SPIRV, &d) && reflect(&arena, &d.vertex, SHD_VERTEX, &v) &&
      reflect(&arena, &d.fragment, SHD_FRAGMENT, &f)) {
    CHECK_INT(v.block_count, 2);
    check_place(v.blocks, v.block_count, "spfx_pass", 1, SPFX_SLOT_PASS);
    check_place(v.blocks, v.block_count, "both", 1, 0);
    CHECK_INT(v.image_count, 1);
    check_place(v.images, v.image_count, "in_vertex", 0, 0);
    CHECK_INT(f.block_count, 2);
    check_place(f.blocks, f.block_count, "both", 3, 0);
    check_place(f.blocks, f.block_count, "last", 3, 2);
    CHECK_INT(f.image_count, 5);
    check_place(f.images, f.image_count, "spfx_albedo", 2, SPFX_TEX_ALBEDO);
    check_place(f.images, f.image_count, "spfx_lights", 2, SPFX_TEX_LIGHTS);
    check_place(f.images, f.image_count, "second", 2, 1);
    check_place(f.images, f.image_count, "first", 2, 3);
    check_place(f.images, f.image_count, "shadow", 2, 4);
    CHECK_INT(d.vertex.uniform_count, 2);
    CHECK_INT(d.vertex.texture_count, 1);
    CHECK_INT(d.fragment.uniform_count, 3);
    CHECK_INT(d.fragment.texture_count, 5);
    CHECK_INT(d.fragment.texture_kinds[0], SPFX_SHADER_TEXTURE_2D_ARRAY);
    CHECK_INT(d.fragment.texture_kinds[1], SPFX_SHADER_TEXTURE_2D);
    CHECK_INT(d.fragment.texture_kinds[4], SPFX_SHADER_TEXTURE_2D_SHADOW);
  } else {
    test_fail(__FILE__, __LINE__, "the SPIR-V can't be read back");
  }

  if (open_variant(&cooked, 0, SPFX_SHADER_TARGET_MSL, &d)) {
    CHECK_TEXT(d.vertex.code, "vertex main0_out main0(", "both [[buffer(0)]]", "spfx_pass [[buffer(1)]]",
               "in_vertex [[texture(0)]]");
    CHECK_TEXT(d.fragment.code, "fragment main0_out main0(", "both [[buffer(0)]]", "last [[buffer(2)]]",
               "spfx_albedo [[texture(0)]]", "second [[texture(1)]]", "spfx_lights [[texture(2)]]",
               "first [[texture(3)]]", "shadow [[texture(4)]]", "shadowSmplr [[sampler(4)]]");
  }
  // OpenGL finds everything by name, and the names of the two stages must meet.
  for (int es = 0; es < 2; es++) {
    if (!open_variant(&cooked, 0, es ? SPFX_SHADER_TARGET_ESSL300 : SPFX_SHADER_TARGET_GLSL410, &d)) continue;
    const char *version = es ? "#version 300 es\n" : "#version 410\n";
    CHECK(!strncmp(d.vertex.code, version, strlen(version)) &&
          !strncmp(d.fragment.code, version, strlen(version)));
    CHECK_TEXT(d.vertex.code, "uniform spfx_u0\n", "uniform spfx_u1\n", "sampler2D spfx_v0;",
               "out vec2 spfx_io0;", "flat out uint spfx_io1;",
               "gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;", "gl_Position.y = -gl_Position.y;");
    CHECK_TEXT(d.fragment.code, "uniform spfx_u0\n", "uniform spfx_u2\n", "sampler2DArray spfx_f0;",
               "sampler2D spfx_f1;", "sampler2D spfx_f2;", "sampler2D spfx_f3;", "sampler2DShadow spfx_f4;",
               "in vec2 spfx_io0;", "flat in uint spfx_io1;");
    CHECK(!strstr(d.vertex.code, "binding") && !strstr(d.fragment.code, "binding"));
  }
  shd_cooked_free((spfx_allocator){0}, &cooked);
  bas_arena_free(&arena);
}

TEST(cook_names_every_buffer_of_a_shared_type) {
  static const char source[] =
      "struct Color { float4 value; };\n"
      "ConstantBuffer<Color> a;\nConstantBuffer<Color> b;\nConstantBuffer<Color> d;\n" //
      STAGES("v.p += b.value;", "c = a.value * 2 + b.value * 3 + d.value * 4;");
  heard h;
  shd_cooked cooked;
  CHECK(cook("shared.slang", bas_str(source), 1, &h, &cooked));
  CHECK_STR(h.text, "");
  for (int target = SPFX_SHADER_TARGET_GLSL410; target <= SPFX_SHADER_TARGET_ESSL300; target++) {
    gfx_shader_desc d;
    if (!open_variant(&cooked, 0, (spfx_shader_target)target, &d)) {
      test_fail(__FILE__, __LINE__, "language %d is missing", target);
      continue;
    }
    CHECK_TEXT(d.vertex.code, "uniform spfx_u1\n", "spfx_u1_1.value");
    // The factors tell the buffers apart: each block must be read through its own name.
    CHECK_TEXT(d.fragment.code, "uniform spfx_u0\n", "uniform spfx_u1\n", "uniform spfx_u2\n", "} spfx_u0_1;",
               "} spfx_u1_1;", "} spfx_u2_1;", "spfx_u0_1.value * 2.0", "spfx_u1_1.value * 3.0",
               "spfx_u2_1.value * 4.0");
  }
  shd_cooked_free((spfx_allocator){0}, &cooked);
}

TEST(cook_gives_the_same_bytes_for_the_same_shader) {
  heard h;
  shd_cooked a, b, other;
  CHECK(cook("slots.slang", bas_str(slots_source), 1, &h, &a));
  CHECK(cook("other.slang", bas_str(STAGES("", "")), 1, &h, &other));
  CHECK(cook("/somewhere/else/entirely.slang", bas_str(slots_source), 1, &h, &b));
  CHECK(a.size == b.size && a.bytes && b.bytes && !memcmp(a.bytes, b.bytes, a.size));
  // Hot reload watches what the shader read, not what it looked for.
  CHECK_INT(b.file_count, 2);
  if (b.file_count == 2) {
    CHECK_STR(b.files[0], "/somewhere/else/entirely.slang");
    CHECK_STR(b.files[1], "/somewhere/else/spfx.slang");
  }
  shd_cooked_free((spfx_allocator){0}, &a);
  shd_cooked_free((spfx_allocator){0}, &b);
  shd_cooked_free((spfx_allocator){0}, &other);
}

TEST(cook_refuses_what_not_every_system_can_do) {
  static const struct {
    const char *source, *report;
  } cases[] = {
      {"StructuredBuffer<float4> list;\n" STAGES("", "c += list[1];"),
       "w.slang:1 \"list\" is a storage buffer"},
      {"\nRWTexture2D<float4> target;\n" STAGES("", "c += target[uint2(0, 0)];"),
       "w.slang:2 \"target\" is an image that shaders write to"},
      {"// tex\nTexture2D tex; SamplerState s;\n" STAGES("", "c += tex.Sample(s, v.uv);"),
       "w.slang:2 \"tex\" is an image without its sampler"},
      {"struct S { float4 pushed; };\n/* pushed\n */ [[vk::push_constant]] ConstantBuffer<S> "
       "pushed;\n" STAGES("", "c += pushed.pushed;"),
       "w.slang:3 \"pushed\" is a push constant"},
      {"uniform float loose;\n" STAGES("", "c *= loose;"), "w.slang:1 \"loose\" is a uniform outside"},
      {"struct S { float4 v[257]; };\nConstantBuffer<S> big;\n" STAGES("", "c += big.v[256];"),
       "w.slang:2 The constant buffer \"big\" has 4112 bytes. The most is 4096."},
      {"struct S { float4 v; };\nConstantBuffer<S> many[2];\n" STAGES("", "c += many[1].v;"),
       "w.slang:2 \"many\" is an array of constant buffers"},
      {"struct S { float4 v; };\nConstantBuffer<S> a, b, c0, d;\nConstantBuffer<S> e;\n" STAGES(
           "v.p += a.v + b.v;", "c += c0.v + d.v + e.v;"),
       "w.slang:3 \"e\" is one too many: a shader has at most 4 constant buffers"},
      {"Sampler2D many[2];\n" STAGES("", "c += many[1].Sample(v.uv);"),
       "w.slang:1 \"many\" is an array of images"},
      {"Sampler2D<uint4> whole;\n" STAGES("", "c += float4(whole.Load(int3(0, 0, 0)));"),
       "w.slang:1 The image \"whole\" holds whole numbers"},
      {"SamplerCube sky;\n" STAGES("", "c += sky.Sample(float3(v.uv, 1));"),
       "w.slang:1 The image \"sky\" has a shape"},
      {"Sampler2DArrayShadow deep;\n" STAGES("", "c *= deep.SampleCmp(float3(v.uv, 0), 0.5);"),
       "w.slang:1 The image \"deep\" has a shape"},
      {"Sampler2DShadow deep;\n" STAGES("", "\nc *= deep.SampleCmpLevelZero(v.uv, 0.5);"),
       "w.slang:7 Comparing at a chosen mip level"},
      {STAGES("", "\n\nhalf h = half(v.uv.x); c *= h * h;"), "w.slang:7 Shaders can't use 16-bit numbers"},
      {STAGES("", "\nc *= float(double(v.uv.x) * 2.0L);"), "w.slang:6 Shaders can't use 64-bit numbers"},
      {STAGES("", "\nc.xy *= ddx_fine(v.uv);"), "w.slang:6 Fine and coarse derivatives"},
      {"[shader(\"vertex\")] float4 vertex_main(\n  uint id : SV_VertexID) : SV_Position { return float(id); "
       "}\n"
       "[shader(\"fragment\")] float4 fragment_main() : SV_Target { return 1; }\n",
       "w.slang:2 Shaders can't read the vertex number"},
      {"[shader(\"vertex\")] float4 vertex_main(\n  uint id : SV_InstanceID) : SV_Position { return "
       "float(id); }\n"
       "[shader(\"fragment\")] float4 fragment_main() : SV_Target { return 1; }\n",
       "w.slang:2 Shaders can't read the instance number"},
      {"[shader(\"vertex\")] float4 vertex_main(float3 p : P) : SV_Position { return float4(p, 1); }\n"
       "[shader(\"fragment\")] float4 fragment_main(\n  uniform float amount) : SV_Target { return amount; "
       "}\n",
       "w.slang:3 \"amount\" is a uniform parameter of the entry point"},
      {"[shader(\"vertex\")] float4 vertex_main(float3 p : P) : SV_Position { return float4(p, 1); }\n"
       "[shader(\"fragment\")] float4 fragment_main(\n  float2 uv : UV) : SV_Target { return uv.x; }\n",
       "w.slang:3 The vertex stage doesn't provide \"uv\""},
      {"struct O { float4 a : SV_Target0;\n  float4 extra : SV_Target1; };\n"
       "[shader(\"vertex\")] float4 vertex_main(float3 p : P) : SV_Position { return float4(p, 1); }\n"
       "[shader(\"fragment\")] O fragment_main() { O o; o.a = 1; o.extra = 1; return o; }\n",
       "w.slang:2 \"extra\" is one too many: a shader has at most 1 colour output"},
      {"[shader(\"vertex\")] float4 vertex_main(float3 p : P) : SV_Position { return float4(p, 1); }\n"
       "[shader(\"fragment\")] float4 fragment_main(uint n : SV_PrimitiveID) : SV_Target { return float(n); "
       "}\n",
       "w.slang:0 The shader uses a feature that isn't available everywhere (SPIR-V capability 2)."},
      {"struct S { float4 v; };\nstruct T { S inner; };\nConstantBuffer<S> one;\nConstantBuffer<T> "
       "two;\n" STAGES("v.p += one.v + two.inner.v;", "c += one.v;"),
       "w.slang:3 OpenGL would see the constant buffer \"one\" differently in the two stages."},
      {"#include \"../secret.slang\"\n" STAGES("", ""), "w.slang:1 "},
      {"float x = ;\n" STAGES("", ""), "w.slang:1 "},
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    heard h;
    shd_cooked cooked;
    CHECK(!cook("w.slang", bas_str(cases[i].source), 1, &h, &cooked));
    CHECK(!cooked.bytes && !cooked.files);
    const char *at = strstr(h.text, cases[i].report);
    if (!at || (at != h.text && at[-1] != '\n'))
      test_fail(__FILE__, __LINE__, "case %d expected \"%s\", got \"%s\"", (int)i, cases[i].report, h.text);
  }
}

TEST(cook_refuses_a_seventeenth_image) {
  char source[4096];
  size_t at = 0;
  for (int i = 0; i < 17; i++)
    at += (size_t)snprintf(source + at, sizeof(source) - at, "Sampler2D image%d;\n", i);
  at += (size_t)snprintf(
      source + at, sizeof(source) - at,
      "[shader(\"vertex\")] float4 vertex_main(float3 p : P) : SV_Position { return float4(p, 1); }\n"
      "[shader(\"fragment\")] float4 fragment_main() : SV_Target { float4 c = 0;\n");
  for (int i = 0; i < 17; i++)
    at += (size_t)snprintf(source + at, sizeof(source) - at, "c += image%d.Sample(float2(0.5));\n", i);
  snprintf(source + at, sizeof(source) - at, "return c; }\n");
  heard h;
  shd_cooked cooked;
  CHECK(!cook("w.slang", bas_str(source), 1, &h, &cooked));
  CHECK_STR(h.text, "w.slang:17 \"image16\" is one too many: a shader has at most 16 images per stage.");
}

// ---- The program ----

// Runs shaderc, which lies beside this test, and gives its exit code and what it said.
static int run(const char *out, const char *languages, const char *file, char *said, size_t size) {
  char program[1024];
#ifdef _WIN32
  static const char name[] = "shaderc.exe";
#else
  static const char name[] = "shaderc";
#endif
  snprintf(program, sizeof(program), "%s%s", SDL_GetBasePath(), name);
  const char *args[] = {program, "--languages", languages, "--modules", "shaders", "--out", out, file, NULL};
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process *process = SDL_CreateProcessWithProperties(props);
  SDL_DestroyProperties(props);
  int code = -1;
  size_t length = 0;
  char *text = process ? SDL_ReadProcess(process, &length, &code) : NULL;
  if (!text) test_fail(__FILE__, __LINE__, "%s doesn't run: %s", program, SDL_GetError());
  snprintf(said, size, "%.*s", (int)length, text ? text : "");
  SDL_free(text);
  SDL_DestroyProcess(process);
  return code;
}

TEST(shaderc_writes_whole_files_or_none) {
  const char *output = SDL_getenv("SPFX_TEST_OUTPUT");
  char folder[1024], path[1100], said[4096];
  snprintf(folder, sizeof(folder), "%s/shaderc/new", output ? output : SDL_GetBasePath());
  static const char *const names[] = {"good.c", "good.h", "broken.c", "broken.h", "outside.c"};
  for (int i = 0; i < 5; i++) {
    snprintf(path, sizeof(path), "%s/%s", folder, names[i]);
    SDL_RemovePath(path);
  }
  SDL_RemovePath(folder);

  snprintf(path, sizeof(path), "%s/good", folder);
  int code = run(path, "msl,glsl410", "tests/data/shader/plain.slang", said, sizeof(said));
  CHECK_INT(code, 0);
  CHECK_STR(said, "");
  spfx_str text;
  snprintf(path, sizeof(path), "%s/good.h", folder);
  char *data = load(path, &text);
  if (data) CHECK_TEXT(data, "extern const unsigned char spfx_shader_plain[];", "spfx_shader_plain_size;");
  SDL_free(data);
  snprintf(path, sizeof(path), "%s/good.c", folder);
  data = load(path, &text);
  // The bytes 'S', 'P', 'X', 'S' and version 1.
  if (data) CHECK_TEXT(data, "#include \"good.h\"", "spfx_shader_plain[] = {\n83,80,88,83,1,0,0,0,");
  SDL_free(data);

  snprintf(path, sizeof(path), "%s/broken", folder);
  code = run(path, "msl", "tests/data/shader/broken.slang", said, sizeof(said));
  CHECK_INT(code, 1);
  CHECK(strstr(said, "tests/data/shader/broken.slang:8: ") != NULL);
  snprintf(path, sizeof(path), "%s/outside", folder);
  code = run(path, "msl", "tests/data/shader/outside.slang", said, sizeof(said));
  CHECK_INT(code, 1);
  CHECK(strstr(said, "tests/data/shader/outside.slang:2: ") != NULL);
  for (int i = 2; i < 5; i++) {
    snprintf(path, sizeof(path), "%s/%s", folder, names[i]);
    CHECK(!SDL_GetPathInfo(path, NULL));
  }

  code = run(path, "msl,hlsl", "tests/data/shader/plain.slang", said, sizeof(said));
  CHECK_INT(code, 2);
  CHECK(strstr(said, "\"hlsl\" isn't a shader language.") != NULL);
  code = run(path, "msl", "tests/data/shader/none.slang", said, sizeof(said));
  CHECK_INT(code, 1);
  CHECK(strstr(said, "tests/data/shader/none.slang: ") != NULL);
}
