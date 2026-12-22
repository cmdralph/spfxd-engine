// spfx_schemagen: writes the C code that comes from schema files.
//
//   schemagen --root <folder> <schema.toml>...
#include "schemagen/schemagen.h"

#include <stdio.h>

static void print_problem(void *user, const spfx_diag *d) {
  (void)user;
  if (d->path && d->line)
    fprintf(stderr, "%s:%d:%d: ", d->path, d->line, d->column);
  else if (d->path)
    fprintf(stderr, "%s: ", d->path);
  fprintf(stderr, "error: %s\n", d->message);
  if (d->hint) fprintf(stderr, "  %s\n", d->hint);
}

static bool run(bas_arena *arena, const char *root, char **files, int count) {
  spfx_diag_sink sink = {.fn = print_problem};
  gen_input *inputs = BAS_ARENA_ARRAY(arena, gen_input, count);
  bool read = true;
  for (int i = 0; i < count; i++) read &= gen_read_file(arena, files[i], sink, &inputs[i]);
  gen_outputs outputs;
  int written = 0;
  if (!read || !gen_generate(arena, inputs, count, sink, &outputs) ||
      !gen_write(arena, root, &outputs, sink, &written))
    return false;
  printf("%d of %d generated files changed\n", written, outputs.count);
  return true;
}

int main(int argc, char **argv) {
  if (argc < 4 || strcmp(argv[1], "--root") != 0) {
    fprintf(stderr, "Usage: schemagen --root <folder> <schema.toml>...\n");
    return 2;
  }
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  bool good = run(&arena, argv[2], argv + 3, argc - 3);
  bas_arena_free(&arena);
  return good ? 0 : 1;
}
