// The dispatcher is shipped as bytes, so that building for another platform needs no compiler of the host's.
#include "script/dispatch_code.h"
#include "test.h"

#include "luacode.h"

#include <stdlib.h>

static char *read_text(const char *path, size_t *size) {
  static char text[4096];
  FILE *file = fopen(path, "rb");
  *size = file ? fread(text, 1, sizeof(text), file) : 0;
  if (file) fclose(file);
  // A checkout on Windows may have other line ends. Line numbers are left out of the code, so they don't
  // count.
  return *size ? text : NULL;
}

static void write_header(const unsigned char *code, size_t size) {
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  char path[1024];
  snprintf(path, sizeof(path), "%s/dispatch_code.h", folder ? folder : ".");
  FILE *file = fopen(path, "wb");
  if (!file) return;
  fputs("// Generated from dispatch.luau by the test dispatch_is_current. Do not edit.\n// clang-format off\n"
        "static const unsigned char scr_dispatch_code[] = {",
        file);
  for (size_t i = 0; i < size; i++) fprintf(file, "%s%u,", i % 24 ? "" : "\n  ", code[i]);
  fputs("\n};\n", file);
  fclose(file);
  test_fail(__FILE__, __LINE__, "src/script/dispatch_code.h is out of date. Replace it with %s", path);
}

TEST(dispatch_is_current) {
  size_t source_size, size;
  const char *source = read_text("src/script/dispatch.luau", &source_size);
  CHECK(source != NULL);
  if (!source) return;
  lua_CompileOptions options = {.optimizationLevel = 1}; // No line numbers: it is no part of a traceback.
  unsigned char *code = (unsigned char *)luau_compile(source, source_size, &options, &size);
  CHECK(code && size && code[0]);
  if (size != sizeof(scr_dispatch_code) || memcmp(code, scr_dispatch_code, size) != 0)
    write_header(code, size);
  free(code);
}
