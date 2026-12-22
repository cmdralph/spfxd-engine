// Feeds arbitrary text to the reader of declared fields and to the compiler. What it accepts must be a
// payload the runtime accepts; what it refuses must come with an explanation.
#include "script/shim.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

typedef struct counts {
  int errors, empty;
} counts;

static void count(void *user, const spfx_diag *diag) {
  counts *c = user;
  if (!diag->code || !diag->message || !diag->message[0]) c->empty++;
  if (diag->severity == SPFX_ERROR) c->errors++;
}

static spfx_id find(void *user, const char *path) {
  (void)user;
  return (spfx_id){strlen(path) % 3};
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  counts seen = {0};
  spfx_allocator allocator = bas_allocator_or_default((spfx_allocator){0});
  sct_build build = {.source = {{7}, "fuzz.luau", {(const char *)data, size}},
                     .names = {.find = find},
                     .allocator = allocator,
                     .diag = {count, &seen}};
  spfx_bytes payload = sct_build_payload(&build);
  if (seen.empty || (payload.len == 0) != (seen.errors > 0)) __builtin_trap();
  if (payload.len && !spfx_script_blob_check(payload, build.diag)) __builtin_trap();
  bool compiled = payload.len > 0;
  bas_free(allocator, (void *)payload.ptr, payload.len);

  bas_arena arena;
  bas_arena_init(&arena, allocator, 0);
  spfx_script_declaration declaration;
  bool ok = sct_declare(&build.source, &build.names, &arena, build.diag, &declaration);
  if (compiled && !ok) __builtin_trap(); // Reading alone may be more forgiving, never stricter.
  sct_check_callbacks(&build.source, build.diag);
  if (seen.empty) __builtin_trap();
  bas_arena_free(&arena);
  return 0;
}
