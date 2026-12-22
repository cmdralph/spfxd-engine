#include "shader/slang.h"
#include "test.h"

typedef struct {
  char text[2048];
  int count;
} heard;
static void hear(void *user, const spfx_diag *d) {
  heard *h = user;
  size_t at = strlen(h->text);
  snprintf(h->text + at, sizeof(h->text) - at, "%s%s:%d:%d %s", h->count++ ? "\n" : "",
           d->path ? d->path : "?", d->line, d->column, d->message);
}

static bool read_common(void *user, const char *path, spfx_str *text) {
  (void)user;
  if (strcmp(path, "shaders/shader.slang") == 0) {
    *text = SPFX_STR("module shader; public float half_of(float c) { return c * 0.5; }\n");
    return true;
  }
  if (strcmp(path, "shaders/broken.slang") == 0) {
    *text = SPFX_STR("module broken; public float f() { return nothing; }\n");
    return true;
  }
  if (strcmp(path, "shaders/common.slang") != 0) return false;
  *text = SPFX_STR("module common; public float3 tint(float3 c) { return c * 0.5; }\n");
  return true;
}

static bool compile(shd_slang *slang, const char *source, const char *vertex, const char *fragment,
                    shd_slang_result *r, heard *h) {
  *h = (heard){0};
  shd_macro macro = {"BRIGHT", "2.0"};
  shd_slang_desc desc = {.path = "shaders/main.slang",
                         .source = bas_str(source),
                         .entries = {vertex, fragment},
                         .macros = &macro,
                         .macro_count = 1,
                         .reader = {read_common, NULL},
                         .diag = {hear, h}};
  return shd_slang_compile(slang, &desc, r);
}

TEST(slang_compiles_and_names_what_it_read) {
  heard h = {0};
  shd_slang *slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){hear, &h});
  CHECK(slang != NULL);
  if (!slang) return;
  shd_slang_result r;
  CHECK(compile(
      slang,
      "import common;\n"
      "struct O { float4 p : SV_Position; float3 c : COLOR; };\n"
      "[shader(\"vertex\")] O vs(float3 p : POSITION) { O o; o.p = float4(p, 1); o.c = p; return o; }\n"
      "[shader(\"fragment\")] float4 fs(O i) : SV_Target { return float4(tint(i.c) * BRIGHT, 1); }\n",
      "vs", "fs", &r, &h));
  CHECK_STR(h.text, "");
  for (int i = 0; i < SHD_STAGE_COUNT; i++)
    CHECK(r.words[i] > 5 && r.code[i][0] == 0x07230203 && r.code[i][1] == 0x00010000);
  bool found = false;
  for (int i = 0; i < r.file_count; i++) found |= strstr(r.files[i], "common.slang") != NULL;
  CHECK(found);
  shd_slang_result_free(slang, &r);

  // Each mistake is told once, in place, and leaves nothing behind.
  CHECK(!compile(
      slang,
      "[shader(\"fragment\")] float4 fs() : SV_Target {\n  float3 c = colr * 2;\n  return float4(c, 1);\n}\n",
      NULL, "fs", &r, &h));
  CHECK_STR(h.text, "shaders/main.slang:2:14 Undefined identifier 'colr'.");
  CHECK(!r.code[SHD_FRAGMENT] && !r.files);
  CHECK(!compile(slang,
                 "import \"/etc/passwd\";\n[shader(\"fragment\")] float4 fs() : SV_Target { return 1; }\n",
                 NULL, "fs", &r, &h));
  CHECK(strstr(h.text, "shaders/main.slang:1:8 Cannot open file") == h.text);
  CHECK(!compile(slang, "float4 other() : SV_Target { return 1; }\n", NULL, "fs", &r, &h));
  CHECK(strstr(h.text, "No function found matching entry point name 'fs'.") != NULL);
  shd_slang_close(slang);
}

// Slang numbers these like its own repeats of an earlier message, so the number must not decide.
TEST(slang_tells_of_calls_that_fit_nothing) {
  heard h = {0};
  shd_slang *slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){hear, &h});
  CHECK(slang != NULL);
  if (!slang) return;
  shd_slang_result r;
  static const char *const calls[] = {
      "float twice(float a, int b) { return a * b; }\n"
      "[shader(\"fragment\")] float4 fs() : SV_Target {\n  return twice(1.0);\n}\n",
      "Sampler2D image;\n"
      "[shader(\"fragment\")] float4 fs() : SV_Target {\n  return image.Sample();\n}\n",
      "\n[shader(\"fragment\")] float4 fs() : SV_Target {\n  return float4(1, 2, 3, 4, 5, 6);\n}\n",
      "\n[shader(\"fragment\")] float4 fs() : SV_Target {\n  return float4(normalize(float2(1, 0), 1.0), 0, "
      "1);\n}\n"};
  for (int i = 0; i < BAS_COUNT(calls); i++) {
    CHECK(!compile(slang, calls[i], NULL, "fs", &r, &h));
    if (!strstr(h.text, "shaders/main.slang:3:"))
      test_fail(__FILE__, __LINE__, "call %d isn't told at its line: %s", i, h.text);
  }
  // A broken import is still told once, where its mistake is.
  CHECK(!compile(slang, "import broken;\n[shader(\"fragment\")] float4 fs() : SV_Target { return f(); }\n",
                 NULL, "fs", &r, &h));
  CHECK_STR(h.text, "shaders/broken.slang:1:42 Undefined identifier 'nothing'.");
  shd_slang_close(slang);
}

// The shader itself is loaded as a module too, under a name that no file of the project can have.
TEST(slang_imports_a_file_called_shader) {
  heard h = {0};
  shd_slang *slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){hear, &h});
  CHECK(slang != NULL);
  if (!slang) return;
  shd_slang_result r;
  CHECK(compile(slang,
                "import shader;\n[shader(\"fragment\")] float4 fs() : SV_Target { return half_of(1); }\n",
                NULL, "fs", &r, &h));
  CHECK_STR(h.text, "");
  shd_slang_result_free(slang, &r);
  shd_slang_close(slang);
}

TEST(slang_report_survives_odd_text) {
  static const char *const odd[] = {"error[E",
                                    "error[E12]",
                                    "error[E99999999999999]: x",
                                    " --> ::",
                                    "error[E1]: a\n --> x\n | ^",
                                    "error[E1]: a\n --> C:\\game\\water.slang:7:9\r\n"};
  for (int i = 0; i < 6; i++) {
    heard h = {0};
    shd_slang_report(bas_str(odd[i]), "p.slang", (spfx_diag_sink){hear, &h});
    CHECK_INT(h.count, 1);
    if (i == 5) CHECK_STR(h.text, "C:\\game\\water.slang:7:9 A.");
  }
}
