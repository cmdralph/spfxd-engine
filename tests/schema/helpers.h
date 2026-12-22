// What the tests of the generator share.
#ifndef SPFX_TEST_SCHEMA_HELPERS_H
#define SPFX_TEST_SCHEMA_HELPERS_H

#include "schemagen/schemagen.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

// ---- Helpers ----

// Remembers the first diagnostic of a run.
typedef struct problems {
  int count, line, column;
  char message[512], hint[512], code[64], path[256];
} problems;

static inline void record(void *user, const spfx_diag *d) {
  problems *p = user;
  if (p->count++) return;
  p->line = d->line;
  p->column = d->column;
  snprintf(p->message, sizeof(p->message), "%s", d->message);
  snprintf(p->hint, sizeof(p->hint), "%s", d->hint ? d->hint : "");
  snprintf(p->code, sizeof(p->code), "%s", d->code ? d->code : "");
  snprintf(p->path, sizeof(p->path), "%s", d->path ? d->path : "");
}

static inline bas_arena new_arena(void) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  return arena;
}

static inline spfx_diag_sink sink_of(problems *p) {
  return (spfx_diag_sink){record, p};
}

static inline const char *out_folder(bas_arena *arena, const char *name) {
  const char *base = getenv("SPFX_TEST_OUTPUT");
  return gen_printf(arena, "%s/schema/%s", base ? base : "build/test-output", name);
}

// An empty tree with the folders the generator writes into.
static inline const char *fresh_tree(bas_arena *arena, const char *name, const gen_outputs *outputs) {
  const char *root = out_folder(arena, name);
  static const char *const folders[] = {"include/spfx", "src/world/gen", "tools/gen"};
  for (int i = 0; i < BAS_COUNT(folders); i++)
    CHECK(SDL_CreateDirectory(gen_printf(arena, "%s/%s", root, folders[i])));
  for (int i = 0; i < outputs->count; i++)
    SDL_RemovePath(gen_printf(arena, "%s/%s", root, outputs->items[i].path));
  return root;
}

// The engine's schemas, in whatever order the system lists them.
static inline int engine_inputs(bas_arena *arena, gen_input **inputs) {
  int count = 0;
  char **names = SDL_GlobDirectory("schema", "*.toml", 0, &count);
  CHECK(names && count >= 8);
  *inputs = BAS_ARENA_ARRAY(arena, gen_input, count + 1);
  problems p = {0};
  for (int i = 0; i < count; i++)
    CHECK(gen_read_file(arena, gen_printf(arena, "schema/%s", names[i]), sink_of(&p), &(*inputs)[i]));
  SDL_free(names);
  return count;
}

static inline const char *find_output(const gen_outputs *outputs, const char *path) {
  for (int i = 0; i < outputs->count; i++)
    if (strcmp(outputs->items[i].path, path) == 0) return outputs->items[i].text;
  test_fail(__FILE__, __LINE__, "no output %s", path);
  return "";
}

static inline bool generate_text(bas_arena *arena, const char *file, const char *text, gen_outputs *outputs,
                                 problems *p) {
  gen_input input = {file, text, strlen(text)};
  return gen_generate(arena, &input, 1, sink_of(p), outputs);
}

#define CHECK_HAS(text, part)                                                                                \
  do {                                                                                                       \
    if (!strstr((text), (part))) test_fail(__FILE__, __LINE__, "missing \"%s\"", (part));                    \
  } while (0)

#endif
