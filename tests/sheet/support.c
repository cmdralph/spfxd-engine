#include "support.h"

#include "import/import.h"

#include <SDL3/SDL.h>

static void take(void *user, const spfx_diag *diag) {
  bench *b = user;
  if (b->count < BAS_COUNT(b->seen)) {
    seen_diag *s = &b->seen[b->count];
    *s = (seen_diag){.severity = diag->severity, .asset = diag->asset, .object = diag->object};
    SDL_strlcpy(s->code, diag->code ? diag->code : "", sizeof(s->code));
    SDL_strlcpy(s->message, diag->message, sizeof(s->message));
    SDL_strlcpy(s->hint, diag->hint ? diag->hint : "", sizeof(s->hint));
  }
  b->count++;
}

static void no_call(spfx_world *world, const void *args, void *result) {
  (void)world;
  (void)args;
  (void)result;
}

static const spfx_value_info moods[] = {{.name = "calm", .value = 0}, {.name = "angry", .value = 1}};
static const spfx_field_info shake[] = {
    {.name = "strength", .kind = SPFX_KIND_F32},
    {.name = "mood", .kind = SPFX_KIND_ENUM, .offset = 4, .size = 4, .values = moods, .value_count = 2}};
static const spfx_field_info say[] = {{.name = "entity", .kind = SPFX_KIND_ENTITY},
                                      {.name = "words", .kind = SPFX_KIND_STRING, .offset = 8, .size = 64}};
static const spfx_field_info stamp[] = {
    {.name = "picture", .kind = SPFX_KIND_ASSET, .size = 8, .asset = "image"}};
static const spfx_field_info play[] = {
    {.name = "sound", .kind = SPFX_KIND_ASSET, .size = 8, .asset = "audio"}};
static const spfx_field_info near[] = {{.name = "entity", .kind = SPFX_KIND_ENTITY},
                                       {.name = "other", .kind = SPFX_KIND_ENTITY, .offset = 8}};
#define FUNCTION(called, bytes, list, gives)                                                                 \
  {.name = called,                                                                                           \
   .size = bytes,                                                                                            \
   .param_count = BAS_COUNT(list),                                                                           \
   .params = list,                                                                                           \
   .result = gives,                                                                                          \
   .call = no_call}
static const spfx_function_info functions[] = {
    FUNCTION("shake_screen", 8, shake, SPFX_KIND_NONE),
    FUNCTION("say", 72, say, SPFX_KIND_NONE),
    FUNCTION("stamp", 8, stamp, SPFX_KIND_NONE),
    FUNCTION("play_now", 8, play, SPFX_KIND_NONE), // Sounds can't be named in a sheet yet.
    FUNCTION("is_near", 16, near, SPFX_KIND_BOOL),
    FUNCTION("log", 8, shake, SPFX_KIND_NONE), // The sheet's own word wins.
};
static const spfx_schema schema = {.functions = functions, .function_count = BAS_COUNT(functions)};
static const spfx_item_meta about[] = {{.name = "say", .sheet = "Let {entity} say {words}"},
                                       {.name = "is_near", .sheet = "{entity} is near {other}"},
                                       {.name = "was_said", .sheet = "{words} was said"}};
static const spfx_meta meta = {.functions = about, .function_count = BAS_COUNT(about)};

static uint64_t count_up(void *user) {
  return ++*(uint64_t *)user;
}

bench *bench_open(void) {
  bench *b = SDL_calloc(1, sizeof(*b));
  spfx_diag_sink sink = {take, b};
  b->registry = spfx_registry_create((spfx_allocator){0}, sink);
  CHECK(spfx_registry_add(b->registry, &schema));
  b->metas[0] = &meta;
  CHECK(spfx_engine_meta_count < 32);
  for (uint32_t i = 0; i < spfx_engine_meta_count; i++) b->metas[i + 1] = spfx_engine_meta[i];
  b->env = spfx_script_env_create(&(spfx_script_env_desc){
      .diag = sink, .registry = b->registry, .metas = b->metas, .meta_count = spfx_engine_meta_count + 1});
  b->schema = prj_engine_schema_create((spfx_allocator){0});
  b->store = spfx_store_create(
      &(spfx_store_desc){.schema = b->schema, .diag = sink, .random = count_up, .random_user = &b->next_id});
  CHECK_INT(b->count, 0);
  return b;
}

static void drop_results(bench *b) {
  SDL_free(b->luau);
  b->luau = NULL;
  spfx_script_free(b->env, b->payload);
  b->payload = (spfx_bytes){0};
}

void bench_close(bench *b) {
  drop_results(b);
  spfx_store_destroy(b->store);
  prj_engine_schema_destroy(b->schema);
  spfx_script_env_destroy(b->env);
  spfx_registry_destroy(b->registry);
  SDL_free(b);
}

void bench_forget(bench *b) {
  b->count = 0;
  memset(b->seen, 0, sizeof(b->seen));
}

void bench_show(const bench *b) {
  for (int i = 0; i < b->count && i < BAS_COUNT(b->seen); i++)
    printf("  %s: %s (%s)\n", b->seen[i].code, b->seen[i].message, b->seen[i].hint);
}

bool bench_load(bench *b, const char *body) {
  bench_forget(b);
  drop_results(b);
  spfx_store_removed(b->store, spfx_id_parse(SHEET_ID));
  char *text;
  SDL_asprintf(&text, "%s\n%s", HEAD, body);
  spfx_id id = spfx_store_load(b->store, "sheets/test.sheet.toml", (spfx_id){0}, text, strlen(text));
  SDL_free(text);
  return id.value == spfx_id_parse(SHEET_ID).value;
}

bool bench_compile(bench *b, const char *body) {
  if (!bench_load(b, body)) return false;
  spfx_bytes luau;
  if (!spfx_sheet_compile(b->env, b->store, spfx_id_parse(SHEET_ID), false, &luau, &b->payload)) {
    CHECK(!luau.len && !b->payload.len);
    return false;
  }
  b->luau = SDL_strndup(luau.ptr, luau.len);
  spfx_script_free(b->env, luau);
  return true;
}

const char *bench_sentence(const bench *b, const char *object) {
  static char kept[8][512];
  static int next;
  char *out = kept[next++ % 8];
  spfx_at at = {spfx_id_parse(SHEET_ID), object ? spfx_id_parse(object) : (spfx_id){0}};
  size_t length = spfx_sheet_sentence(b->env, b->store, at, out, sizeof(kept[0]));
  CHECK(length < sizeof(kept[0]));
  return out;
}

void expect_code(const char *file, int line, bench *b, const char *body, const char *part) {
  bool ok = bench_compile(b, body);
  if (!ok || b->count) {
    test_fail(file, line, "the sheet has %d problems\n%s", b->count, body);
    bench_show(b);
  }
  if (!ok) return;
  if (!strstr(b->luau, part)) test_fail(file, line, "expected\n%s\nin\n%s", part, b->luau);
  // A warning of the type checker is a fault of the generated code too.
  if (spfx_script_check(b->env, spfx_id_parse(SHEET_ID)) || b->count) {
    test_fail(file, line, "the type checker refuses or warns\n%s", b->luau);
    bench_show(b);
  }
}

void expect_error(const char *file, int line, bench *b, const char *body, const char *object,
                  const char *message, const char *hint) {
  bool ok = bench_compile(b, body);
  const seen_diag *d = &b->seen[0];
  while (strncmp(d->code, "sheet.", 6) && d + 1 < b->seen + BAS_MIN(b->count, BAS_COUNT(b->seen))) d++;
  if (ok || !b->count || d->severity != SPFX_ERROR || !strstr(d->message, message) ||
      (hint && !strstr(d->hint, hint)) || (object && d->object.value != spfx_id_parse(object).value)) {
    char id[SPFX_ID_TEXT_SIZE];
    spfx_id_format(d->object, id);
    test_fail(file, line, "expected \"%s\" (%s) at %s, and got \"%s\" (%s) at %s for\n%s", message,
              hint ? hint : "", object ? object : "any", b->count ? d->message : "nothing", d->hint, id,
              body);
  }
}

char *load_file(const char *name) {
  char path[256];
  SDL_snprintf(path, sizeof(path), "tests/sheet/%s", name);
  char *text = SDL_LoadFile(path, NULL);
  if (!text) test_fail(__FILE__, __LINE__, "can't read %s", path);
  return text;
}
