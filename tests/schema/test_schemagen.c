#include "schemagen/schemagen.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <spfx/camera.h>
#include <spfx/environment.h>
#include <spfx/light.h>
#include <spfx/mesh.h>
#include <spfx/meta.h>
#include <spfx/script_component.h>
#include <spfx/sprite.h>
#include <stdlib.h>

// ---- Helpers ----

// Remembers the first diagnostic of a run.
typedef struct problems {
  int count, line, column;
  char message[512], hint[512], code[64], path[256];
} problems;

static void record(void *user, const spfx_diag *d) {
  problems *p = user;
  if (p->count++) return;
  p->line = d->line;
  p->column = d->column;
  snprintf(p->message, sizeof(p->message), "%s", d->message);
  snprintf(p->hint, sizeof(p->hint), "%s", d->hint ? d->hint : "");
  snprintf(p->code, sizeof(p->code), "%s", d->code ? d->code : "");
  snprintf(p->path, sizeof(p->path), "%s", d->path ? d->path : "");
}

static bas_arena new_arena(void) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  return arena;
}

static spfx_diag_sink sink_of(problems *p) {
  return (spfx_diag_sink){record, p};
}

static const char *out_folder(bas_arena *arena, const char *name) {
  const char *base = getenv("SPFX_TEST_OUTPUT");
  return gen_printf(arena, "%s/schema/%s", base ? base : "build/test-output", name);
}

// An empty tree with the folders the generator writes into.
static const char *fresh_tree(bas_arena *arena, const char *name, const gen_outputs *outputs) {
  const char *root = out_folder(arena, name);
  static const char *const folders[] = {"include/spfx", "src/world/gen", "tools/gen"};
  for (int i = 0; i < BAS_COUNT(folders); i++)
    CHECK(SDL_CreateDirectory(gen_printf(arena, "%s/%s", root, folders[i])));
  for (int i = 0; i < outputs->count; i++)
    SDL_RemovePath(gen_printf(arena, "%s/%s", root, outputs->items[i].path));
  return root;
}

// The engine's schemas, in whatever order the system lists them.
static int engine_inputs(bas_arena *arena, gen_input **inputs) {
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

static const char *find_output(const gen_outputs *outputs, const char *path) {
  for (int i = 0; i < outputs->count; i++)
    if (strcmp(outputs->items[i].path, path) == 0) return outputs->items[i].text;
  test_fail(__FILE__, __LINE__, "no output %s", path);
  return "";
}

static bool generate_text(bas_arena *arena, const char *file, const char *text, gen_outputs *outputs,
                          problems *p) {
  gen_input input = {file, text, strlen(text)};
  return gen_generate(arena, &input, 1, sink_of(p), outputs);
}

#define CHECK_HAS(text, part)                                                                                \
  do {                                                                                                       \
    if (!strstr((text), (part))) test_fail(__FILE__, __LINE__, "missing \"%s\"", (part));                    \
  } while (0)

// ---- The committed files ----

TEST(committed_outputs_are_up_to_date) {
  bas_arena arena = new_arena();
  gen_input *inputs;
  int count = engine_inputs(&arena, &inputs);
  problems p = {0};
  gen_outputs outputs;
  CHECK(gen_generate(&arena, inputs, count, sink_of(&p), &outputs));
  CHECK_INT(p.count, 0);
  CHECK_INT(outputs.count, count * 3 + 4);

  const char *root = fresh_tree(&arena, "engine", &outputs);
  int written = 0;
  CHECK(gen_write(&arena, root, &outputs, sink_of(&p), &written));
  CHECK_INT(written, outputs.count);
  for (int i = 0; i < outputs.count; i++) {
    const char *path = outputs.items[i].path;
    size_t fresh_size = 0, size = 0;
    void *fresh = SDL_LoadFile(gen_printf(&arena, "%s/%s", root, path), &fresh_size);
    void *committed = SDL_LoadFile(path, &size);
    if (!fresh || !committed || size != fresh_size || memcmp(fresh, committed, size) != 0)
      test_fail(__FILE__, __LINE__, "%s is out of date: run ./dev schema and commit the result", path);
    SDL_free(fresh);
    SDL_free(committed);
  }
  bas_arena_free(&arena);
}

TEST(output_ignores_the_order_of_the_files) {
  bas_arena arena = new_arena();
  gen_input *inputs;
  int count = engine_inputs(&arena, &inputs);
  problems p = {0};
  gen_outputs first, second;
  CHECK(gen_generate(&arena, inputs, count, sink_of(&p), &first));
  for (int i = 0; i < count / 2; i++) {
    gen_input swap = inputs[i];
    inputs[i] = inputs[count - 1 - i];
    inputs[count - 1 - i] = swap;
  }
  CHECK(gen_generate(&arena, inputs, count, sink_of(&p), &second));
  CHECK_INT(first.count, second.count);
  for (int i = 0; i < first.count && i < second.count; i++) {
    CHECK_STR(second.items[i].path, first.items[i].path);
    CHECK_STR(second.items[i].text, first.items[i].text);
  }
  bas_arena_free(&arena);
}

TEST(write_changes_only_what_differs_and_spares_other_files) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "one.toml",
                      "schema = 1\n[component.a]\nid = 1\nfields = { x = { type = \"f32\" } }\n", &outputs,
                      &p));
  const char *root = fresh_tree(&arena, "write", &outputs);
  int written = -1;
  CHECK(gen_write(&arena, root, &outputs, sink_of(&p), &written));
  CHECK_INT(written, outputs.count);
  CHECK(gen_write(&arena, root, &outputs, sink_of(&p), &written));
  CHECK_INT(written, 0);

  const char *header = gen_printf(&arena, "%s/include/spfx/one.h", root);
  const char *table = gen_printf(&arena, "%s/tools/gen/one_meta.c", root);
  const char *stale = gen_printf(&arena, "%sfrom an older version\n", GEN_MARK);
  CHECK(SDL_SaveFile(header, stale, strlen(stale)));
  CHECK(gen_write(&arena, root, &outputs, sink_of(&p), &written));
  CHECK_INT(written, 1);
  CHECK_INT(p.count, 0);

  // A file written by hand stops the whole run, before anything changes.
  CHECK(SDL_SaveFile(header, "// mine\n", 8));
  CHECK(SDL_RemovePath(table));
  CHECK(!gen_write(&arena, root, &outputs, sink_of(&p), &written));
  CHECK_INT(written, 0);
  CHECK_HAS(p.message, "did not write this file");
  CHECK_HAS(p.path, "one.h");
  CHECK(!SDL_GetPathInfo(table, NULL));
  size_t size = 0;
  char *kept = SDL_LoadFile(header, &size);
  CHECK_STR(kept, "// mine\n");
  SDL_free(kept);
  bas_arena_free(&arena);
}

// A module may already have a public header with the name a schema would give its own.
TEST(a_schema_never_replaces_a_header_written_by_hand) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "script.toml",
                      "schema = 1\n[component.script]\nid = 6\nfields = { x = { type = \"f32\" } }\n",
                      &outputs, &p));
  const char *root = fresh_tree(&arena, "taken", &outputs);
  const char *header = gen_printf(&arena, "%s/include/spfx/script.h", root);
  static const char *const contents[] = {"// The script module.\n", ""};
  for (int i = 0; i < BAS_COUNT(contents); i++) {
    CHECK(SDL_SaveFile(header, contents[i], strlen(contents[i])));
    p = (problems){0};
    int written = -1;
    CHECK(!gen_write(&arena, root, &outputs, sink_of(&p), &written));
    CHECK_INT(written, 0);
    CHECK_HAS(p.path, "include/spfx/script.h");
    CHECK_HAS(p.hint, "Rename the schema file");
    size_t size = 0;
    char *kept = SDL_LoadFile(header, &size);
    CHECK_STR(kept, contents[i]);
    SDL_free(kept);
  }
  bas_arena_free(&arena);
}

TEST(write_reports_a_folder_that_is_not_there) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "one.toml", "schema = 1\n", &outputs, &p));
  int written = -1;
  CHECK(!gen_write(&arena, out_folder(&arena, "nowhere/at/all"), &outputs, sink_of(&p), &written));
  CHECK_INT(written, 0);
  CHECK_HAS(p.message, "cannot be written");
  bas_arena_free(&arena);
}

TEST(unreadable_and_huge_files_are_refused) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_input input;
  CHECK(!gen_read_file(&arena, "tests/data/schema/no_such_file.toml", sink_of(&p), &input));
  CHECK_HAS(p.message, "cannot be read");

  CHECK(SDL_CreateDirectory(out_folder(&arena, "huge")));
  size_t size = GEN_MAX_FILE + 1;
  char *text = bas_arena_alloc(&arena, size + 1);
  memset(text, '#', size);
  text[size] = '\0';
  const char *path = out_folder(&arena, "huge/big.toml");
  CHECK(SDL_SaveFile(path, text, size));
  p = (problems){0};
  CHECK(!gen_read_file(&arena, path, sink_of(&p), &input));
  CHECK_HAS(p.message, "larger than");

  p = (problems){0};
  gen_outputs outputs;
  CHECK(!generate_text(&arena, "big.toml", text, &outputs, &p));
  CHECK_HAS(p.message, "larger than");
  CHECK_INT(outputs.count, 0);

  p = (problems){0};
  CHECK(!gen_generate(&arena, NULL, 0, sink_of(&p), &outputs));
  CHECK_HAS(p.message, "No schema files");
  bas_arena_free(&arena);
}

// ---- One bad input per rule ----

typedef struct bad {
  const char *toml; // Follows "schema = 1\n", so its first line is line 2.
  int line;
  const char *message, *hint; // Parts of each; hint may be NULL.
} bad;

#define COMPONENT   "[component.a]\nid = 1\n[component.a.fields]\n" // Lines 2 to 4; fields from line 5.
#define FIELD(text) COMPONENT text "\n"

static const bad bad_keys[] = {
    {"[componet.a]\n", 2, "A schema has no key 'componet'", "Did you mean 'component'?"},
    {"[component.a]\nid = 1\ndocs = \"x\"\n", 4, "A component has no key 'docs'", "Did you mean 'doc'?"},
    {FIELD("x = { type = \"f32\", defualt = 1 }"), 5, "A field has no key 'defualt'",
     "Did you mean 'default'?"},
    {"[enum.e]\nvalues = [{ name = \"a\" }]\nextra = 1\n", 4, "An enum has no key 'extra'", NULL},
    {"[enum.e]\nvalues = [{ name = \"a\", lable = \"A\" }]\n", 3, "An enum value has no key", "'label'"},
    {"[event.e]\nid = 1\nshet = \"x\"\n", 4, "An event has no key 'shet'", "'sheet'"},
    {"[event.e]\nid = 1\n[event.e.fields]\nx = { type = \"f32\", net = true }\n", 5,
     "An event field has no key 'net'", NULL},
    {"[function.f]\nc = \"x\"\nparms = []\n", 4, "A function has no key 'parms'", "'params'"},
    {"[function.f]\nc = \"x\"\nparams = [{ name = \"a\", type = \"f32\", count = 2 }]\n", 4,
     "A parameter has no key 'count'", NULL},
    {"[flags.f]\nvalues = []\n", 2, "Flags are not supported yet", NULL},
};

static const bad bad_values[] = {
    {"[component]\na = 3\n", 3, "a must be a table", NULL},
    {"[component.a]\nid = \"1\"\n", 3, "id must be a whole number", NULL},
    {"[component.a]\nid = 1\nintrinsic = 1\n", 4, "intrinsic must be true or false", NULL},
    {"[component.a]\nid = 1\nversion = 0\n", 4, "version must be 1 or more", NULL},
    {"[component.a]\nid = 1\ndoc = 5\n", 4, "doc must be text", NULL},
    {"[component.a]\nid = 1\ndoc = \"a\\u0000b\"\n", 4, "NUL character", NULL},
    {"[component.a]\nid = 1\nwas = \"b\"\n", 4, "was must be a list", "was = [\"old_name\"]"},
    {FIELD("x = 3"), 5, "A field must be a table", NULL},
    {FIELD("x = { doc = \"d\" }"), 5, "'x' has no type", NULL},
    {FIELD("x = { type = \"f23\" }"), 5, "There is no type 'f23'", "Did you mean 'f32'?"},
    {FIELD("x = { type = \"elsewhere_declared\" }"), 5, "There is no type", "same file"},
    {FIELD("x = { type = \"asset<audio>\" }"), 5, "Audio references are not available", NULL},
    {FIELD("x = { type = \"f32\", unit = \"dg\" }"), 5, "There is no unit 'dg'", "Did you mean 'deg'?"},
    {FIELD("x = { type = \"string\" }"), 5, "A string needs max", "max = 64"},
    {FIELD("x = { type = \"f32\", max = 4 }"), 5, "Only a string has max", NULL},
    {FIELD("x = { type = \"string\", max = 1 }"), 5, "max must be from 2 to 4096", NULL},
    {FIELD("x = { type = \"f32\", count = 0 }"), 5, "count must be from 1", NULL},
    {FIELD("x = { type = \"bool\", net = \"smooth\" }"), 5, "can be blended", "net = true"},
    {FIELD("x = { type = \"f32\", net = \"yes\" }"), 5, "net must be true, false", NULL},
    {"[enum.e]\nvalues = []\n", 3, "An enum needs a list", NULL},
    {"[enum.e]\nvalues = [{ label = \"A\" }]\n", 3, "An enum value needs a name", NULL},
    {"[component.a]\nid = 1\n", 2, "has no fields", "tag"},
    {"[function.f]\n", 2, "needs the C function", NULL},
    {"[function.f]\nc = \"x\"\nreturns = \"string\"\n", 4, "cannot return a string", NULL},
    {"[function.f]\nc = \"x\"\nparams = 3\n", 4, "params must be a list", NULL},
    {"[function.f]\nc = \"x\"\nparams = [{ type = \"f32\" }]\n", 4, "A parameter needs a name", NULL},
    {"[component.a\n", 2, "not valid TOML", NULL},
    {"[component.a]\nid = 1\nid = 2\n", 4, "not valid TOML", NULL},
    {"x = \"\xff\"\n", 0, "not UTF-8", "UTF-8"},
};

static const bad bad_names[] = {
    {"[component.Big]\nid = 1\nfields = { x = { type = \"f32\" } }\n", 2, "'Big' is not a valid name", NULL},
    {"[component.\"a b\"]\nid = 1\nfields = { x = { type = \"f32\" } }\n", 2, "is not a valid name", NULL},
    {"[component.class]\nid = 1\nfields = { x = { type = \"f32\" } }\n", 2, "already use", NULL},
    {FIELD("while = { type = \"f32\" }"), 5, "'while' is a word", NULL},
    {FIELD("local = { type = \"f32\" }"), 5, "'local' is a word", NULL},
    {FIELD("entity = { type = \"f32\" }"), 5, "'entity' is reserved", NULL},
    {FIELD("row = { type = \"f32\" }"), 5, "'row' is reserved", NULL},
    {FIELD("reserved_ = { type = \"f32\" }"), 5, "reserved for padding", NULL},
    {FIELD("reserved2_ = { type = \"f32\" }"), 5, "reserved for padding", NULL},
    {FIELD("size_t = { type = \"f32\" }"), 5, "ends in _t", NULL},
    {"[component.world]\nid = 1\nfields = { x = { type = \"f32\" } }\n", 2, "already used by the engine",
     NULL},
    {"[enum.type]\nvalues = [{ name = \"a\" }]\n", 2, "already used by the engine", NULL},
    {"[enum.e]\nvalues = [{ name = \"A\" }]\n", 3, "'A' is not a valid name", NULL},
    {FIELD("a234567890123456789012345678901234567890123456789012345678901234 = { type = \"f32\" }"), 5,
     "longer than 63", NULL},
    {"[function.f]\nc = \"x(); system\"\n", 3, "not the name of a C function", NULL},
    {"[function.f]\nc = \"return\"\n", 3, "not the name of a C function", NULL},
    {"[function.f]\nc = \"x\"\nparams = [{ name = \"int\", type = \"f32\" }]\n", 4, "'int' is a word", NULL},
    {"[function.f]\nc = \"x\"\nparams = [{ name = \"a\", type = \"f32\" }, { name = \"a\", type = \"f32\" "
     "}]\n",
     4, "'a' is used twice", NULL},
    {"[enum.e]\nvalues = [{ name = \"a\" },\n{ name = \"a\" }]\n", 4, "'a' is listed twice", NULL},
    // Two things that would get one C name.
    {"[component.a]\nid = 1\nfields = { x = { type = \"f32\" } }\n[event.a]\nid = 1\n", 5, "C name spfx_a",
     "Rename"},
    {"[component.a]\nid = 1\nfields = { x = { type = \"f32\" } }\n"
     "[component.a_row]\nid = 2\nfields = { x = { type = \"f32\" } }\n",
     5, "C name spfx_a_row", NULL},
    {"[enum.a]\nvalues = [{ name = \"b_c\" }]\n[enum.a_b]\nvalues = [{ name = \"c\" }]\n", 5,
     "C name SPFX_A_B_C", NULL},
};

static const bad bad_history[] = {
    {FIELD("x = { type = \"f32\", was = [\"y\"] }\ny = { type = \"f32\" }"), 5, "was lists 'y'", NULL},
    {FIELD("x = { type = \"f32\", was = [\"z\"] }\ny = { type = \"f32\", was = [\"z\"] }"), 6,
     "was lists 'z'", NULL},
    {FIELD("x = { type = \"f32\", was = [\"x\"] }"), 5, "was lists 'x'", NULL},
    {FIELD("x = { type = \"f32\", was = [\"Bad\"] }"), 5, "'Bad' is not a valid name", NULL},
    {"[enum.e]\nvalues = [{ name = \"a\", was = [\"b\"] }, { name = \"b\" }]\n", 3, "was lists 'b'", NULL},
    {"[component.a]\nid = 1\nwas = [\"b\"]\nfields = { x = { type = \"f32\" } }\n"
     "[component.b]\nid = 2\nfields = { x = { type = \"f32\" } }\n",
     4, "was lists 'b'", NULL},
};

static const bad bad_numbers[] = {
    {"[enum.e]\nvalues = [{ name = \"a\" }]\n[component.a]\nid = 1\nfields = { x = { type = \"e\", default = "
     "\"a\" } }\n",
     6, "always its first value", NULL},
    {FIELD("x = { type = \"bool\", default = true }"), 5, "cannot default to true", "hidden"},
    {FIELD("x = { type = \"bool\", default = 1 }"), 5, "must be false", NULL},
    {FIELD("x = { type = \"string\", max = 8, default = \"a\" }"), 5, "Only numbers, vectors", NULL},
    {FIELD("x = { type = \"asset<image>\", default = 1 }"), 5, "Only numbers, vectors", NULL},
    {FIELD("x = { type = \"f32\", count = 2, default = 1 }"), 5, "An array cannot have a default", NULL},
    {FIELD("x = { type = \"f32\", default = \"1\" }"), 5, "must be a number", NULL},
    {FIELD("x = { type = \"i32\", default = 1.5 }"), 5, "must be a whole number", NULL},
    {FIELD("x = { type = \"vec3\", default = [1, 1] }"), 5, "list of 3 numbers", NULL},
    {FIELD("x = { type = \"f32\", default = 1 }"), 5, "only if its range excludes zero",
     "range without zero"},
    {FIELD("x = { type = \"f32\", default = 1, range = [0, 2] }"), 5, "only if its range excludes zero",
     NULL},
    {FIELD("x = { type = \"f32\", default = 3, range = [1, 2] }"), 5, "is outside range", NULL},
    {FIELD("x = { type = \"f32\", range = [1, 2] }"), 5, "0, is outside range", "Add a default"},
    {FIELD("x = { type = \"u32\", default = -1 }"), 5, "does not fit a u32", NULL},
    {FIELD("x = { type = \"i32\", default = 3000000000 }"), 5, "does not fit an i32", NULL},
    {FIELD("x = { type = \"f32\", default = 1e39 }"), 5, "does not fit an f32", NULL},
    {FIELD("x = { type = \"color\", default = [inf, 0, 0, 1] }"), 5, "must be a finite number", NULL},
    {FIELD("x = { type = \"bool\", range = [0, 1] }"), 5, "have a range", NULL},
    {FIELD("x = { type = \"f32\", range = [1] }"), 5, "list of two numbers", NULL},
    {FIELD("x = { type = \"f32\", range = [2, 2] }"), 5, "must be below the highest", NULL},
    {FIELD("x = { type = \"i32\", range = [-1.5, 2] }"), 5, "must be a whole number", NULL},
    {FIELD("x = { type = \"f32\", step = -1 }"), 5, "step must be a positive number", NULL},
    {FIELD("x = { type = \"f32\", step = \"1\" }"), 5, "step must be a number", NULL},
};

#define SAYS(text) FIELD("x = { type = \"f32\", says = " text " }")

static const bad bad_sentences[] = {
    {SAYS("\"Jumps high\""), 5, "exactly one {}", "Jumps {} high"},
    {SAYS("\"\""), 5, "exactly one {}", NULL},
    {SAYS("\"From {} to {}\""), 5, "exactly one {}", NULL},
    {SAYS("\"{}{}\""), 5, "exactly one {}", NULL},
    {SAYS("3"), 5, "says must be text", NULL},
    // 81 bytes.
    {SAYS("\"{} 234567890123456789012345678901234567890123456789012345678901234567890123456789\""), 5,
     "longer than 80 bytes", "Shorten"},
    {FIELD("x = { type = \"f32\", says = \"{} m\", hidden = true }"), 5, "cannot have says", "Remove says"},
    {FIELD("x = { type = \"f32\", says = \"{} m\", transient = true }"), 5, "cannot have says", NULL},
    {"[event.e]\nid = 1\n[event.e.fields]\nx = { type = \"f32\", says = \"{}\" }\n", 5,
     "An event field has no key 'says'", NULL},
    {"[function.f]\nc = \"x\"\nparams = [{ name = \"a\", type = \"f32\", says = \"{}\" }]\n", 4,
     "A parameter has no key 'says'", NULL},
};

static const bad bad_items[] = {
    {"[component.a]\nfields = { x = { type = \"f32\" } }\n", 2, "has no id", "1 to 127"},
    {"[component.a]\nid = 128\nfields = { x = { type = \"f32\" } }\n", 3, "from 1 to 127", NULL},
    {"[event.e]\nid = 0\n", 3, "from 1 to 127", NULL},
    {"[component.a]\nid = 1\nfields = { x = { type = \"f32\" } }\n"
     "[component.b]\nid = 1\nfields = { x = { type = \"f32\" } }\n",
     6, "already belongs to the component 'a'", "2 is free"},
    {"[event.a]\nid = 7\n[event.b]\nid = 7\n", 5, "already belongs to the event 'a'", NULL},
    {"[component.a]\nid = 1\nintrinsic = true\nbase = true\nfields = { x = { type = \"f32\" } }\n", 2,
     "both intrinsic and base", NULL},
    {"[component.a]\nid = 1\nintrinsic = true\nfields = { x = { type = \"f32\" } }\n[event.e]\nid = 1\n", 6,
     "cannot hold events", NULL},
    {"[component.a]\nid = 1\nintrinsic = true\nfields = { x = { type = \"f32\" } }\n"
     "[component.b]\nid = 2\nfields = { x = { type = \"f32\" } }\n",
     6, "cannot hold other components", NULL},
    {"[component.a]\nid = 1\nintrinsic = true\nfields = { x = { type = \"asset<mesh>\" } }\n", 5,
     "cannot refer to assets", NULL},
    {FIELD("x = { type = \"string\", max = 4096 }\ny = { type = \"bool\" }"), 2, "larger than 4096", "asset"},
    {FIELD("x = { type = \"color\", count = 4096 }"), 2, "larger than 4096", NULL},
    {"[function.f]\nc = \"x\"\nparams = [{ name = \"a\", type = \"string\", max = 4096 }, "
     "{ name = \"b\", type = \"f32\" }]\n",
     2, "larger than 4096", NULL},
};

static void check_bad(const bad *cases, int count) {
  for (int i = 0; i < count; i++) {
    bas_arena arena = new_arena();
    problems p = {0};
    gen_outputs outputs;
    const char *text = gen_printf(&arena, "schema = 1\n%s", cases[i].toml);
    bool good = generate_text(&arena, "schema/case.toml", text, &outputs, &p);
    if (good || !p.count || p.line != cases[i].line || !strstr(p.message, cases[i].message) ||
        (cases[i].hint && !strstr(p.hint, cases[i].hint)) || strcmp(p.path, "schema/case.toml") != 0 ||
        strncmp(p.code, "schema.", 7) != 0 || outputs.count)
      test_fail(__FILE__, __LINE__, "case \"%s\": %d problem(s), line %d: \"%s\" (%s)", cases[i].toml,
                p.count, p.line, p.message, p.hint);
    bas_arena_free(&arena);
  }
}

TEST(unknown_keys_are_reported) {
  check_bad(bad_keys, BAS_COUNT(bad_keys));
}

TEST(wrong_values_are_reported) {
  check_bad(bad_values, BAS_COUNT(bad_values));
}

TEST(bad_names_are_reported) {
  check_bad(bad_names, BAS_COUNT(bad_names));
}

TEST(bad_old_names_are_reported) {
  check_bad(bad_history, BAS_COUNT(bad_history));
}

TEST(bad_defaults_and_ranges_are_reported) {
  check_bad(bad_numbers, BAS_COUNT(bad_numbers));
}

TEST(bad_sentences_are_reported) {
  check_bad(bad_sentences, BAS_COUNT(bad_sentences));
}

TEST(a_sentence_of_80_bytes_is_accepted) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(
      generate_text(&arena, "case.toml",
                    "schema = 1\n" FIELD(
                        "x = { type = \"f32\", says = \"{} "
                        "23456789012345678901234567890123456789012345678901234567890123456789012345678\" }"),
                    &outputs, &p));
  CHECK_INT(p.count, 0);
  bas_arena_free(&arena);
}

TEST(bad_ids_intrinsics_and_sizes_are_reported) {
  check_bad(bad_items, BAS_COUNT(bad_items));
}

TEST(errors_point_at_the_column_and_all_are_listed) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(!generate_text(&arena, "case.toml",
                       "schema = 1\n[component.a]\nid = 1\n[component.a.fields]\n"
                       "  hidden = { type = \"bool\", default = true }\nother = { type = \"f33\" }\n",
                       &outputs, &p));
  CHECK_INT(p.count, 2);
  CHECK_INT(p.line, 5);
  CHECK_INT(p.column, 39);
  p = (problems){0};
  CHECK(!generate_text(&arena, "case.toml", "schema = 1\n[component.a]\nid = 1\n  dco = \"x\"\n", &outputs,
                       &p));
  CHECK_INT(p.line, 4);
  CHECK_INT(p.column, 3);
  bas_arena_free(&arena);
}

TEST(a_missing_schema_version_is_reported) {
  bas_arena arena = new_arena();
  static const char *const cases[] = {"", "schema = 2\n", "schema = \"1\"\n"};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    problems p = {0};
    gen_outputs outputs;
    CHECK(!generate_text(&arena, "case.toml", cases[i], &outputs, &p));
    CHECK_INT(p.line, 1);
    CHECK_HAS(p.message, "schema format 1");
  }
  bas_arena_free(&arena);
}

TEST(file_names_cannot_take_over_other_files) {
  bas_arena arena = new_arena();
  static const char *const names[] = {"world.toml", "engine.toml", "reflect.toml", "Bad.toml", "../x y.toml"};
  for (int i = 0; i < BAS_COUNT(names); i++) {
    problems p = {0};
    gen_outputs outputs;
    CHECK(!generate_text(&arena, names[i], "schema = 1\n", &outputs, &p));
    CHECK_HAS(p.message, "cannot be the name of a schema file");
  }
  // One name twice, from two folders.
  gen_input inputs[] = {{"a/one.toml", "schema = 1\n", 11}, {"b/one.toml", "schema = 1\n", 11}};
  problems p = {0};
  gen_outputs outputs;
  CHECK(!gen_generate(&arena, inputs, 2, sink_of(&p), &outputs));
  CHECK_HAS(p.message, "C name");
  bas_arena_free(&arena);
}

TEST(names_are_checked_across_files) {
  bas_arena arena = new_arena();
  const char *first = "schema = 1\n[component.a]\nid = 1\nfields = { x = { type = \"f32\" } }\n";
  const char *second =
      "schema = 1\n[component.b]\nid = 1\nwas = [\"a\"]\nfields = { x = { type = \"f32\" } }\n";
  gen_input inputs[] = {{"two.toml", second, strlen(second)}, {"one.toml", first, strlen(first)}};
  problems p = {0};
  gen_outputs outputs;
  CHECK(!gen_generate(&arena, inputs, 2, sink_of(&p), &outputs));
  CHECK_INT(p.count, 2);
  CHECK_HAS(p.path, "two.toml");
  CHECK_HAS(p.message, "already belongs to the component 'a' in one.toml");
  bas_arena_free(&arena);
}

// ---- Hostile text ----

// What a C compiler would see outside comments and string literals. False if a comment is continued by a
// backslash or a literal does not end on its line.
static bool code_of(const char *text, char *code) {
  for (const char *p = text; *p;) {
    if (p[0] == '/' && p[1] == '/') {
      while (*p && *p != '\n') p++;
      if (p[-1] == '\\') return false;
    } else if (*p == '"') {
      for (p++; *p != '"'; p++) {
        if (*p == '\\') p++;
        if (!*p || *p == '\n') return false;
      }
      p++;
    } else {
      *code++ = *p++;
    }
  }
  *code = '\0';
  return true;
}

// Each string tries to end its comment or literal and leave PWN behind as code.
#define ATTACK                                                                                               \
  "\"one\\nint PWN1;\\r\\nPWN2 */ int PWN3; /* \\\" ; int PWN4; \\\" \\\\\\nint PWN5; ?\?/\\nPWN6 ?\\\\?/ "  \
  "\\u0001\\u007f\\u0085\\u2028\\u202e *\\\\/ PWN7 \\\\\""

TEST(hostile_text_stays_inside_comments_and_literals) {
  bas_arena arena = new_arena();
  const char *text =
      "schema = 1\n"
      "[enum.e]\ndoc = " ATTACK "\nvalues = [{ name = \"a\", label = " ATTACK ", doc = " ATTACK " }]\n"
      "[component.a]\nid = 1\nlabel = " ATTACK "\ndoc = " ATTACK "\n"
      "[component.a.fields]\n"
      "x = { type = \"f32\", doc = " ATTACK ", label = " ATTACK ", sheet = " ATTACK " }\n"
      "after = { type = \"e\" }\n"
      "y = { type = \"f32\", says = \"{}\\nint PWN8; \\\" ?\?/ \\\\\" }\n"
      "[event.hit]\nid = 1\ndoc = " ATTACK "\nsheet = " ATTACK "\n"
      "[function.f]\nc = \"spfx_f\"\ndoc = " ATTACK "\nsheet = " ATTACK "\n";
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "hostile.toml", text, &outputs, &p));
  CHECK_INT(p.count, 0);
  for (int i = 0; i < outputs.count; i++) {
    const char *out = outputs.items[i].text;
    char *code = bas_arena_alloc(&arena, outputs.items[i].size + 1);
    CHECK(code_of(out, code));
    CHECK(!strstr(code, "PWN"));
    CHECK(!strstr(out, "??"));
    for (const unsigned char *c = (const unsigned char *)out; *c; c++)
      CHECK(*c == '\n' || (*c >= 0x20 && *c != 0x7f));
  }
  const char *header = find_output(&outputs, "include/spfx/hostile.h");
  CHECK_HAS(header, "// one int PWN1;");
  CHECK(!strstr(header, "*/"));
  CHECK_HAS(header, "  spfx_e after;\n");
  CHECK(!strstr(header, "\xe2\x80\xae")); // No direction override.
  CHECK(!strstr(header, "\xe2\x80\xa8")); // No line separator.
  CHECK_HAS(find_output(&outputs, "tools/gen/hostile_meta.c"), ".doc = \"one\\nint PWN1;");
  CHECK_HAS(find_output(&outputs, "tools/gen/hostile_meta.c"), ".says = \"{}\\nint PWN8;");
  bas_arena_free(&arena);
}

// ---- The rest of the format ----

TEST(every_kind_of_field_and_function_is_generated) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_input input;
  CHECK(gen_read_file(&arena, "tests/data/schema/features.toml", sink_of(&p), &input));
  gen_outputs outputs;
  CHECK(gen_generate(&arena, &input, 1, sink_of(&p), &outputs));
  CHECK_INT(p.count, 0);

  const char *header = find_output(&outputs, "include/spfx/features.h");
  CHECK_HAS(header, "SPFX_SHAPE_SQUARE_BOX = 1,");
  CHECK_HAS(header, "  char tags[3][8];\n");
  CHECK_HAS(header, "  spfx_font_ref face;\n");
  CHECK_HAS(header, "uint8_t reserved2_[");
  CHECK_HAS(header, "a zero distance means 2.5");
  CHECK_HAS(header, "zero offset means -5,");
  CHECK_HAS(header, "an all-zero area means (0, 0, 1, 1)");
  CHECK_HAS(header, "  spfx_vec3 points[2];\n");

  const char *reflect = find_output(&outputs, "src/world/gen/features_reflect.c");
  CHECK_HAS(reflect, "{\"square_box\", gen_was_0, 1},");
  CHECK_HAS(reflect, "static const char *const gen_was_0[] = {\"box\", NULL};");
  CHECK_HAS(reflect, ".was = gen_was_1");
  CHECK_HAS(reflect, ".version = 3u");
  CHECK_HAS(reflect, "SPFX_FIELD_NO_SAVE");
  CHECK_HAS(reflect, ".count = 3u");
  CHECK_HAS(reflect, ".offset = -5");
  CHECK_HAS(reflect, ".distance = 2.5,");
  CHECK_HAS(reflect, ".aim = {0.5f, 1.0f}");
  CHECK_HAS(reflect, ".size = 16}");
  // Functions that return something call C directly; actions pass no site.
  CHECK_HAS(reflect, "a.label[31] = '\\0';");
  CHECK_HAS(reflect, "const float value = spfx_probe_range(world, a.entity, a.label);");
  CHECK_HAS(reflect, "const spfx_shape value = spfx_probe_shape(world);");
  CHECK_HAS(reflect, "spfx_probe_reset_at(world, NULL, 0);");
  CHECK_HAS(reflect, ".result = SPFX_KIND_ENUM");

  const char *meta = find_output(&outputs, "tools/gen/features_meta.c");
  CHECK_HAS(meta, "{\"Round\", \"Square box\"}");
  CHECK_HAS(meta, ".min = 0.5, .max = 1000.0, .step = 0.5");
  CHECK_HAS(meta, ".says = \"Reaches {} far\"");
  bas_arena_free(&arena);
}

TEST(wide_enums_use_four_bytes) {
  bas_arena arena = new_arena();
  const char *text = "schema = 1\n[enum.big]\nvalues = [";
  for (int i = 0; i < 257; i++) text = gen_printf(&arena, "%s{ name = \"v%d\" },", text, i);
  text = gen_printf(&arena, "%s]\n[component.a]\nid = 1\nfields = { x = { type = \"big\" } }\n", text);
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "wide.toml", text, &outputs, &p));
  const char *header = find_output(&outputs, "include/spfx/wide.h");
  CHECK_HAS(header, "typedef uint32_t spfx_big;");
  CHECK_HAS(header, "sizeof(spfx_a) == 4,");
  bas_arena_free(&arena);
}

TEST(tables_match_the_structs) {
  CHECK_INT(spfx_light_schema.type_count, 1);
  const spfx_type_info *light = &spfx_light_schema.types[0];
  CHECK_INT(light->id, SPFX_TYPE_LIGHT);
  CHECK_INT(light->size, sizeof(spfx_light));
  CHECK_INT(light->field_count, 6);
  CHECK_STR(light->fields[2].name, "energy");
  CHECK_STR(light->fields[2].was[0], "intensity");
  CHECK(!light->fields[2].was[1]);
  CHECK_INT(light->fields[2].offset, offsetof(spfx_light, energy));
  CHECK_INT(light->fields[2].flags, SPFX_FIELD_NET | SPFX_FIELD_NET_SMOOTH);
  CHECK_INT(light->fields[0].value_count, 3);
  CHECK_STR(light->fields[0].values[SPFX_LIGHT_KIND_SUN].name, "sun");
  const spfx_light *defaults = light->defaults;
  CHECK_NEAR(defaults->color.a, 1, 0);
  CHECK_NEAR(defaults->energy, 1, 0);
  CHECK_NEAR(defaults->angle, 45, 0);
  CHECK_INT(defaults->kind, SPFX_LIGHT_KIND_POINT);
  CHECK(!spfx_script_component_schema.types[0].defaults);
  CHECK_INT(spfx_mesh_schema.types[0].fields[1].count, 8);
  CHECK_INT(spfx_mesh_schema.types[0].fields[1].size, sizeof(spfx_material_ref));
  CHECK_STR(spfx_mesh_schema.types[0].fields[1].asset, "material");
  CHECK_INT(spfx_script_component_schema.events[0].fields[0].kind, SPFX_KIND_ENTITY);
  CHECK_INT(spfx_script_component_schema.events[0].fields[3].size, 192);
}

TEST(labels_line_up_with_the_tables) {
  // The schemas whose tables need nothing from the world module.
  static const spfx_schema *const schemas[] = {
      &spfx_camera_schema, &spfx_environment_schema,      &spfx_light_schema,
      &spfx_mesh_schema,   &spfx_script_component_schema, &spfx_sprite_schema};
  CHECK(spfx_engine_meta_count >= 8);
  for (int i = 0; i < BAS_COUNT(schemas); i++) {
    const spfx_type_info *type = &schemas[i]->types[0];
    const spfx_item_meta *found = NULL;
    for (uint32_t m = 0; m < spfx_engine_meta_count; m++)
      for (uint32_t t = 0; t < spfx_engine_meta[m]->type_count; t++)
        if (strcmp(spfx_engine_meta[m]->types[t].name, type->name) == 0)
          found = &spfx_engine_meta[m]->types[t];
    CHECK(found);
    if (!found) continue;
    CHECK_INT(found->field_count, type->field_count);
    for (uint32_t f = 0; f < type->field_count && f < found->field_count; f++) {
      CHECK(!found->fields[f].value_labels == (type->fields[f].kind != SPFX_KIND_ENUM));
      for (uint32_t v = 0; v < type->fields[f].value_count; v++) CHECK(found->fields[f].value_labels[v]);
    }
  }
}
