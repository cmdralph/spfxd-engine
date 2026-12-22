#include "support.h"

#include <SDL3/SDL.h>
#include <spfx/reflect.h>

static void take(void *user, const spfx_diag *diag) {
  fixture *f = user;
  if (f->count < BAS_COUNT(f->seen)) {
    seen_diag *s = &f->seen[f->count];
    *s = (seen_diag){.severity = diag->severity,
                     .line = diag->line,
                     .column = diag->column,
                     .asset = diag->asset,
                     .object = diag->object};
    SDL_strlcpy(s->code, diag->code ? diag->code : "", sizeof(s->code));
    SDL_strlcpy(s->message, diag->message, sizeof(s->message));
    SDL_strlcpy(s->hint, diag->hint ? diag->hint : "", sizeof(s->hint));
    SDL_strlcpy(s->path, diag->path ? diag->path : "", sizeof(s->path));
  }
  f->count++;
}

spfx_diag_sink fixture_sink(fixture *f) {
  return (spfx_diag_sink){take, f};
}

static spfx_id find_asset(void *user, const char *path) {
  (void)user;
  return (spfx_id){strcmp(path, "art/hero.png") ? 0 : 77};
}

static void no_call(spfx_world *world, const void *args, void *result) {
  (void)world;
  (void)args;
  (void)result;
}

static const spfx_value_info moods[] = {{.name = "calm", .value = 0}, {.name = "angry", .value = 1}};
static const spfx_field_info robot_fields[] = {
    {.name = "speed", .kind = SPFX_KIND_F32},
    {.name = "velocity", .kind = SPFX_KIND_VEC2, .offset = 4},
    {.name = "area", .kind = SPFX_KIND_RECT, .offset = 12},
    {.name = "mood", .kind = SPFX_KIND_ENUM, .offset = 28, .size = 4, .values = moods, .value_count = 2},
    {.name = "label", .kind = SPFX_KIND_STRING, .offset = 32, .size = 16},
    {.name = "slots", .kind = SPFX_KIND_I32, .offset = 48, .count = 4},
    {.name = "owner", .kind = SPFX_KIND_ENTITY, .offset = 64},
    {.name = "voice", .kind = SPFX_KIND_ASSET, .offset = 72, .asset = "audio"},
    {.name = "end", .kind = SPFX_KIND_BOOL, .offset = 80}, // A word of the language: can't be reached.
};
static const spfx_type_info robot = {.id = 200,
                                     .name = "robot_arm",
                                     .version = 1,
                                     .size = 88,
                                     .align = 8,
                                     .field_count = BAS_COUNT(robot_fields),
                                     .fields = robot_fields};
static const spfx_field_info paint_params[] = {{.name = "entity", .kind = SPFX_KIND_ENTITY},
                                               {.name = "color", .kind = SPFX_KIND_COLOR, .offset = 8}};
static const spfx_field_info quake_params[] = {{.name = "strength", .kind = SPFX_KIND_F32},
                                               {.name = "repeat", .kind = SPFX_KIND_BOOL, .offset = 4}};
static const spfx_function_info functions[] = {
    {.name = "paint",
     .size = 24,
     .param_count = 2,
     .params = paint_params,
     .result = SPFX_KIND_BOOL,
     .call = no_call},
    {.name = "quake", .size = 8, .param_count = 2, .params = quake_params, .call = no_call},
    {.name = "wait", .size = 8, .param_count = 2, .params = quake_params, .call = no_call}, // Taken.
};
static const spfx_schema schema = {
    .types = &robot, .type_count = 1, .functions = functions, .function_count = BAS_COUNT(functions)};

static const spfx_field_meta robot_about[] = {
    {.doc = "How fast it turns.", .unit = "deg/s"},
    {.unit = "m/s"},
    {.doc = "Two\nlines."},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
};
static const spfx_item_meta robot_meta = {.name = "robot_arm",
                                          .doc = "An arm that lifts things.",
                                          .field_count = BAS_COUNT(robot_about),
                                          .fields = robot_about};
static const spfx_item_meta quake_meta = {.name = "quake", .doc = "Shakes everything."};
static const spfx_meta meta = {
    .types = &robot_meta, .type_count = 1, .functions = &quake_meta, .function_count = 1};
static const spfx_meta *const metas[] = {&meta};

fixture *fixture_open(void) {
  fixture *f = SDL_calloc(1, sizeof(*f));
  f->registry = spfx_registry_create((spfx_allocator){0}, fixture_sink(f));
  CHECK(spfx_registry_add(f->registry, &schema));
  f->env = spfx_script_env_create(&(spfx_script_env_desc){
      .diag = fixture_sink(f), .registry = f->registry, .metas = metas, .meta_count = 1, .find = find_asset});
  for (int i = 0; i < f->count; i++) printf("  opening: %s\n", f->seen[i].message);
  CHECK_INT(f->count, 0);
  return f;
}

void fixture_close(fixture *f) {
  spfx_script_env_destroy(f->env);
  spfx_registry_destroy(f->registry);
  SDL_free(f);
}

void fixture_forget(fixture *f) {
  f->count = 0;
  memset(f->seen, 0, sizeof(f->seen));
}

spfx_bytes fixture_compile(fixture *f, const char *source) {
  fixture_forget(f);
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, "scripts/test.luau", source, strlen(source)));
  return spfx_script_compile(f->env, SCRIPT_ID, false);
}

size_t fixture_check(fixture *f, const char *source) {
  fixture_forget(f);
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, "scripts/test.luau", source, strlen(source)));
  return spfx_script_check(f->env, SCRIPT_ID);
}

const spfx_script_declaration *fixture_declare(fixture *f, const char *source) {
  fixture_forget(f);
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, "scripts/test.luau", source, strlen(source)));
  CHECK_INT(f->count, 0); // Setting a file is silent.
  return spfx_script_declared(f->env, SCRIPT_ID);
}

void expect_first(const char *file, int line, const fixture *f, const char *source, int at,
                  const char *message) {
  if (f->count && f->seen[0].line == at && strstr(f->seen[0].message, message)) return;
  test_fail(file, line, "expected \"%s\" at line %d, got \"%s\" at line %d for\n%s", message, at,
            f->count ? f->seen[0].message : "(nothing)", f->count ? f->seen[0].line : 0, source);
}

char *load_file(const char *name, size_t *size) {
  char path[256];
  SDL_snprintf(path, sizeof(path), "tests/script_tools/%s", name);
  char *text = SDL_LoadFile(path, size);
  if (!text) test_fail(__FILE__, __LINE__, "can't read %s", path);
  return text;
}
