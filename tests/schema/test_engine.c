// What a schema must not do to the engine it becomes part of: take a name that is taken, or leave its files
// behind when it goes.
#include "schema/helpers.h"

// ---- Function names and ranges ----

TEST(a_function_name_is_taken_once_across_files) {
  bas_arena arena = new_arena();
  const char *first = "schema = 1\n[function.shake]\nc = \"spfx_one\"\n";
  const char *second = "schema = 1\n[function.shake]\nc = \"spfx_two\"\n";
  gen_input inputs[] = {{"two.toml", second, strlen(second)}, {"one.toml", first, strlen(first)}};
  problems p = {0};
  gen_outputs outputs;
  CHECK(!gen_generate(&arena, inputs, 2, sink_of(&p), &outputs));
  CHECK_INT(p.count, 1);
  CHECK_STR(p.code, "schema.duplicate");
  CHECK_STR(p.path, "two.toml");
  CHECK_INT(p.line, 2);
  CHECK_HAS(p.message, "'shake'");
  CHECK_HAS(p.message, "one.toml line 2");
  bas_arena_free(&arena);
}

// A parameter is never left out, so it has no default that its range would have to hold.
TEST(a_parameter_may_have_a_range_without_zero) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "one.toml",
                      "schema = 1\n[function.shake]\nc = \"spfx_shake\"\nparams = [{ name = \"strength\", "
                      "type = \"f32\", range = [0.1, 1] }]\n",
                      &outputs, &p));
  CHECK_INT(p.count, 0);
  bas_arena_free(&arena);
}

// ---- Names the engine's own headers take ----

static bool refused(bas_arena *arena, const char *kind, const char *name) {
  const char *text =
      gen_printf(arena, "schema = 1\n[%s.%s]\nid = 1\nfields = { x = { type = \"f32\" } }\n", kind, name);
  problems p = {0};
  gen_outputs outputs;
  return !generate_text(arena, "one.toml", text, &outputs, &p);
}

// Every spfx_ name of a header written by hand must be one that schemagen refuses, or the header it generates
// would not compile. The engine's own schemas make some of them, which only a run over all of them sees.
TEST(names_of_the_hand_written_headers_are_refused) {
  bas_arena arena = new_arena();
  bas_map done;
  bas_map_init(&done, bas_allocator_or_default((spfx_allocator){0}));
  gen_input *inputs;
  int schemas = engine_inputs(&arena, &inputs), headers = 0, names = 0;
  char **files = SDL_GlobDirectory("include/spfx", NULL, 0, &headers);
  CHECK(headers > 20);
  for (int i = 0; i < headers; i++) {
    size_t size = 0;
    char *text = SDL_LoadFile(gen_printf(&arena, "include/spfx/%s", files[i]), &size);
    size_t length = strlen(files[i]);
    if (!text || length < 2 || strcmp(files[i] + length - 2, ".h") != 0 ||
        strncmp(text, GEN_MARK, strlen(GEN_MARK)) == 0) {
      SDL_free(text);
      continue;
    }
    for (const char *p = text; *p;) {
      if (p[0] == '/' && p[1] == '/') {
        while (*p && *p != '\n') p++;
        continue;
      }
      size_t word = 0;
      while (SDL_isalnum((unsigned char)p[word]) || p[word] == '_') word++;
      if (word > 5 && strncmp(p, "spfx_", 5) == 0) {
        const char *name = bas_arena_strdup(&arena, (spfx_str){p + 5, word - 5});
        uint64_t key = bas_hash_str(bas_str(name)) | 1;
        bool mine = false; // A component, event or enum of the engine itself.
        for (int k = 0; k < schemas; k++) {
          static const char *const kinds[] = {"[component.%s]", "[event.%s]", "[enum.%s]", "[component.%s.",
                                              "[event.%s."};
          for (int m = 0; m < BAS_COUNT(kinds); m++) {
            char head[128];
            snprintf(head, sizeof(head), kinds[m], name);
            mine |= strstr(inputs[k].text, head) != NULL;
          }
        }
        if (!mine && !bas_map_get(&done, key, NULL)) {
          bas_map_set(&done, key, 1);
          names++;
          if (!refused(&arena, "component", name))
            test_fail(__FILE__, __LINE__, "add \"%s\" to tools/schemagen/names.c (%s uses spfx_%s)", name,
                      files[i], name);
        }
      }
      p += word ? word : 1;
    }
    SDL_free(text);
  }
  CHECK(names > 400);
  // A name can also collide through what is made from it: spfx_doc_add.
  CHECK(refused(&arena, "component", "doc"));
  CHECK(refused(&arena, "component", "ui"));
  CHECK(!refused(&arena, "component", "health"));
  SDL_free(files);
  bas_map_free(&done);
  bas_arena_free(&arena);
}

// Looks for one name in all that a run says, not only in the first diagnostic.
typedef struct search {
  const char *wanted, *value;
  bool found;
} search;

static void look_for(void *user, const spfx_diag *d) {
  search *s = user;
  // A value that no schema can spell, such as a C keyword, can't make the constant either.
  s->found |= strstr(d->message, s->wanted) != NULL || strstr(d->message, s->value) != NULL;
}

// SPFX_EVENT_A_B comes from an event a_b, and SPFX_A_B_C from the enum a with b_c or the enum a_b with c.
static void check_constant(bas_arena *arena, const char *file, const char *constant) {
  char lower[128];
  snprintf(lower, sizeof(lower), "%s", constant);
  SDL_strlwr(lower);
  bool event = strncmp(lower, "event_", 6) == 0;
  for (char *cut = strchr(lower, '_'); cut; cut = event ? NULL : strchr(cut + 1, '_')) {
    *cut = 0;
    const char *text =
        event ? gen_printf(arena, "schema = 1\n[event.%s]\nid = 1\n", cut + 1)
              : gen_printf(arena, "schema = 1\n[enum.%s]\nvalues = [{ name = \"%s\" }]\n", lower, cut + 1);
    search s = {gen_printf(arena, "SPFX_%s", constant), gen_printf(arena, "'%s'", cut + 1), false};
    gen_input input = {"one.toml", text, strlen(text)};
    gen_outputs outputs;
    gen_generate(arena, &input, 1, (spfx_diag_sink){look_for, &s}, &outputs);
    if (!s.found)
      test_fail(__FILE__, __LINE__, "add \"%s\" to tools/schemagen/names.c (%s uses SPFX_%s)", constant, file,
                constant);
    *cut = '_';
  }
}

// An enum value becomes SPFX_<ENUM>_<VALUE> and an event SPFX_EVENT_<NAME>, so those are names as well.
TEST(constants_of_the_hand_written_headers_are_refused) {
  bas_arena arena = new_arena();
  int headers = 0, constants = 0;
  char **files = SDL_GlobDirectory("include/spfx", "*.h", 0, &headers);
  for (int i = 0; i < headers; i++) {
    size_t size = 0;
    char *text = SDL_LoadFile(gen_printf(&arena, "include/spfx/%s", files[i]), &size);
    if (!text || strncmp(text, GEN_MARK, strlen(GEN_MARK)) == 0) {
      SDL_free(text);
      continue;
    }
    for (const char *p = text; *p;) {
      if (p[0] == '/' && p[1] == '/') {
        while (*p && *p != '\n') p++;
        continue;
      }
      size_t word = 0;
      while (SDL_isalnum((unsigned char)p[word]) || p[word] == '_') word++;
      if (word > 5 && strncmp(p, "SPFX_", 5) == 0 && p[word - 1] != '_') {
        const char *name = bas_arena_strdup(&arena, (spfx_str){p + 5, word - 5});
        size_t n = strlen(name);
        // Include guards are not listed: a header written by hand is never replaced anyway.
        if (strchr(name, '_') && strcmp(name + n - 2, "_H") != 0) {
          constants++;
          check_constant(&arena, files[i], name);
        }
      }
      p += word ? word : 1;
    }
    SDL_free(text);
  }
  CHECK(constants > 400);
  SDL_free(files);
  bas_arena_free(&arena);
}

// ---- Files of a schema that is gone ----

TEST(files_of_a_removed_schema_are_reported) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_input inputs[] = {{"one.toml", "schema = 1\n", 11}, {"two.toml", "schema = 1\n", 11}};
  gen_outputs both, one;
  CHECK(gen_generate(&arena, inputs, 2, sink_of(&p), &both));
  const char *root = fresh_tree(&arena, "removed", &both);
  int written = 0;
  CHECK(gen_write(&arena, root, &both, sink_of(&p), &written));
  CHECK(gen_generate(&arena, inputs, 1, sink_of(&p), &one));
  CHECK(!gen_write(&arena, root, &one, sink_of(&p), &written));
  CHECK_INT(written, 0);
  CHECK_INT(p.count, 3);
  CHECK_STR(p.code, "schema.stale");
  CHECK_HAS(p.path, "include/spfx/two.h");
  CHECK_HAS(p.hint, "Delete");
  // Once they are gone, the run goes through.
  static const char *const left[] = {"include/spfx/two.h", "src/world/gen/two_reflect.c",
                                     "tools/gen/two_meta.c"};
  for (int i = 0; i < BAS_COUNT(left); i++) CHECK(SDL_RemovePath(gen_printf(&arena, "%s/%s", root, left[i])));
  p = (problems){0};
  CHECK(gen_write(&arena, root, &one, sink_of(&p), &written));
  CHECK_INT(p.count, 0);
  bas_arena_free(&arena);
}

// A schema that was removed or renamed must take its files with it.
TEST(no_generated_file_is_left_over) {
  bas_arena arena = new_arena();
  gen_input *inputs;
  int count = engine_inputs(&arena, &inputs);
  problems p = {0};
  gen_outputs outputs;
  CHECK(gen_generate(&arena, inputs, count, sink_of(&p), &outputs));
  static const char *const folders[] = {"include/spfx", "src/world/gen", "tools/gen"};
  for (int i = 0; i < BAS_COUNT(folders); i++) {
    int found = 0;
    char **files = SDL_GlobDirectory(folders[i], NULL, 0, &found);
    for (int k = 0; k < found; k++) {
      const char *path = gen_printf(&arena, "%s/%s", folders[i], files[k]);
      size_t size = 0;
      char *text = SDL_LoadFile(path, &size); // NULL for a folder.
      bool generated = text && strncmp(text, GEN_MARK, strlen(GEN_MARK)) == 0, made = false;
      for (int m = 0; m < outputs.count; m++) made |= strcmp(outputs.items[m].path, path) == 0;
      if (generated && !made) test_fail(__FILE__, __LINE__, "no schema makes %s any more: delete it", path);
      SDL_free(text);
    }
    SDL_free(files);
  }
  bas_arena_free(&arena);
}
