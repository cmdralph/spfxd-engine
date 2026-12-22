// Slots are handed out by name. Two resources of one stage that share a name must not share a slot unseen.
#include "shader/cook.h"
#include "test.h"

typedef struct {
  char text[2048];
  int count;
} heard;

static void hear(void *user, const spfx_diag *d) {
  heard *h = user;
  size_t at = strlen(h->text);
  snprintf(h->text + at, sizeof(h->text) - at, "%s%s:%d %s", h->count++ ? "\n" : "", d->path ? d->path : "?",
           d->line, d->message);
}

// na and nb each declare `member`; `user` points at the two declarations.
static bool read_twins(void *user, const char *path, spfx_str *text) {
  static char files[2][256];
  const char *member = user, *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path;
  for (int i = 0; i < 2; i++) {
    const char *module = i ? "nb" : "na";
    if (strncmp(name, module, 2) != 0 || strcmp(name + 2, ".slang") != 0) continue;
    snprintf(files[i], sizeof(files[i]), "module %s;\npublic struct S%s { public float4 value; };\n%s\n",
             module, module, member);
    for (char *mark = strchr(files[i], '$'); mark; mark = strchr(mark, '$')) *mark = module[1];
    *text = bas_str(files[i]);
    return true;
  }
  return false;
}

static void check_refused(const char *member, const char *body, const char *name, const char *where) {
  static const shd_variant variant = {SPFX_SHADER_GEOMETRY_CUSTOM, SPFX_SHADER_PASS_COLOR, 0};
  char source[1024];
  snprintf(source, sizeof(source),
           "import na;\nimport nb;\n"
           "[shader(\"vertex\")] float4 vertex_main(float4 p : POSITION) : SV_Position { return p; }\n"
           "[shader(\"fragment\")] float4 fragment_main() : SV_Target { return %s; }\n",
           body);
  heard h = {0};
  shd_slang *slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){hear, &h});
  CHECK(slang != NULL);
  if (!slang) return;
  shd_cook_desc desc = {.path = "twins.slang",
                        .source = bas_str(source),
                        .variants = &variant,
                        .variant_count = 1,
                        .targets = 0x1Eu,
                        .reader = {read_twins, (void *)member},
                        .diag = {hear, &h}};
  shd_cooked cooked = {0};
  CHECK(!shd_cook(slang, (spfx_allocator){0}, &desc, &cooked));
  char wanted[64];
  snprintf(wanted, sizeof(wanted), "\"%s\"", name);
  CHECK_INT(h.count, 1);
  if (!strstr(h.text, where) || !strstr(h.text, wanted))
    test_fail(__FILE__, __LINE__, "not refused at the declaration: %s", h.text);
  shd_cooked_free((spfx_allocator){0}, &cooked);
  shd_slang_close(slang);
}

TEST(bind_refuses_two_images_of_one_name) {
  check_refused("Sampler2D<float4> noise;\npublic float4 read_n$() { return noise.Sample(float2(0)); }",
                "read_na() + read_nb()", "noise", "na.slang:3 ");
  // Inside a namespace there is no declaration outside all braces, so the first use of the name is shown.
  check_refused("namespace n$ { public Sampler2D<float4> noise; }",
                "na::noise.Sample(float2(0)) + nb::noise.Sample(float2(0))", "noise", "twins.slang:4 ");
}

TEST(bind_refuses_two_constant_buffers_of_one_name) {
  check_refused("ConstantBuffer<Sn$> params;\npublic float4 read_n$() { return params.value; }",
                "read_na() + read_nb()", "params", "na.slang:3 ");
}

static void hear_hint(void *user, const spfx_diag *d) {
  snprintf(user, 256, "%s", d->hint ? d->hint : "");
}

// One per stage is no clash of names, but the two share a slot, so their layouts have to agree.
TEST(bind_says_to_rename_two_buffers_of_one_name_in_two_stages) {
  static const shd_variant variant = {SPFX_SHADER_GEOMETRY_CUSTOM, SPFX_SHADER_PASS_COLOR, 0};
  const char *source =
      "struct A { float4 tint; };\nstruct B { float4 other; float4 more; };\n"
      "namespace v { ConstantBuffer<A> params; }\nnamespace f { ConstantBuffer<B> params; }\n"
      "[shader(\"vertex\")] float4 vertex_main(float4 p : POSITION) : SV_Position { return p + "
      "v::params.tint; }\n"
      "[shader(\"fragment\")] float4 fragment_main() : SV_Target { return f::params.other; }\n";
  char hint[256] = "";
  shd_slang *slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){hear_hint, hint});
  CHECK(slang != NULL);
  if (!slang) return;
  shd_cook_desc desc = {.path = "stages.slang",
                        .source = bas_str(source),
                        .variants = &variant,
                        .variant_count = 1,
                        .targets = 0x1Eu,
                        .diag = {hear_hint, hint}};
  shd_cooked cooked = {0};
  CHECK(!shd_cook(slang, (spfx_allocator){0}, &desc, &cooked));
  CHECK(strstr(hint, "Rename one if they are two buffers") != NULL);
  shd_cooked_free((spfx_allocator){0}, &cooked);
  shd_slang_close(slang);
}
