// Compiles Slang source to SPIR-V inside this process. The compiler library is large, so it's loaded on first
// use.
#ifndef SHD_SLANG_H
#define SHD_SLANG_H

#include "tools.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum shd_stage { SHD_VERTEX = 0, SHD_FRAGMENT, SHD_STAGE_COUNT } shd_stage;

// Finds the text of an imported or included file. Slang never touches the disk itself: a path this function
// refuses doesn't exist, so a shader can't read files outside its project. The text must stay valid until the
// compile ends.
typedef struct shd_reader {
  bool (*read)(void *user, const char *path, spfx_str *text);
  void *user;
} shd_reader;

typedef struct shd_macro {
  const char *name, *value;
} shd_macro;

typedef struct shd_slang_desc {
  const char *path; // Shown in messages; imports are looked up beside it.
  spfx_str source;
  const char *entries[SHD_STAGE_COUNT]; // Entry point per stage, or NULL to skip it.
  const shd_macro *macros;
  int macro_count;
  shd_reader reader;
  spfx_diag_sink diag;
} shd_slang_desc;

typedef struct shd_slang_result {
  uint32_t *code[SHD_STAGE_COUNT]; // SPIR-V 1.0 words, or NULL for a stage that wasn't asked for.
  size_t words[SHD_STAGE_COUNT];
  char **files; // Every file the result depends on, for hot reload.
  int file_count;
} shd_slang_result;

typedef struct shd_slang shd_slang;

// Loads the compiler from the folder of the running program. Returns NULL and reports why if it isn't there.
// One compiler may be used by one thread at a time.
shd_slang *shd_slang_open(spfx_allocator a, spfx_diag_sink diag);
void shd_slang_close(shd_slang *slang);

// Compiles one shader. On failure, reports each error with its file and line and leaves the result empty.
bool shd_slang_compile(shd_slang *slang, const shd_slang_desc *desc, shd_slang_result *result);
void shd_slang_result_free(shd_slang *slang, shd_slang_result *result);

// Turns the compiler's own report into diagnostics. Separate from compiling so that it can be tested alone.
void shd_slang_report(spfx_str text, const char *path, spfx_diag_sink diag);

#ifdef __cplusplus
}
#endif
#endif
