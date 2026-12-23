// What the script tools do when the system has no thread for them. This program has its own
// tools/script/deep.c, which refuses the threads it is told to.
#include "import/import.h"
#include "script/deep.h"
#include "script/shim.h"
#include "test.h"

#include <spfx/reflect.h>

static SDL_AtomicInt asked;
static int first_refused, refused_count; // Which requests get no thread, counted from 0.

static bool refuse(void) {
  int n = SDL_AddAtomicInt(&asked, 1);
  return n >= first_refused && n < first_refused + refused_count;
}

static void expect(int first, int count) {
  SDL_SetAtomicInt(&asked, 0);
  first_refused = first;
  refused_count = count;
}

SDL_Thread *sct_deep_thread(int(SDLCALL *fn)(void *data), const char *name, void *data) {
  if (refuse()) return NULL;
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)fn);
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, data);
  SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, name);
  SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, (Sint64)8 << 20);
  SDL_Thread *thread = SDL_CreateThreadWithProperties(props);
  SDL_DestroyProperties(props);
  return thread;
}

typedef struct reading {
  void (*fn)(void *user);
  void *user;
} reading;

static int SDLCALL read_apart(void *data) {
  const reading *r = data;
  r->fn(r->user);
  return 0;
}

bool sct_on_deep_stack(void (*fn)(void *user), void *user) {
  reading r = {fn, user};
  SDL_Thread *thread = sct_deep_thread(read_apart, "reader", &r);
  if (thread) SDL_WaitThread(thread, NULL);
  return thread != NULL;
}

typedef struct heard {
  SDL_ThreadID home;
  int away, no_thread, others;
  char path[64];
} heard;

static void hear(void *user, const spfx_diag *diag) {
  heard *h = user;
  h->away += SDL_GetCurrentThreadID() != h->home;
  bool none = !strcmp(diag->code, "script.no-thread");
  h->no_thread += none;
  h->others += !none;
  if (none) SDL_strlcpy(h->path, diag->path ? diag->path : "", sizeof(h->path));
}

static spfx_id find(void *user, const char *path) {
  (void)path;
  heard *h = user;
  h->away += SDL_GetCurrentThreadID() != h->home;
  return (spfx_id){77};
}

static const char source[] = "local fields = spfx.fields({ art = spfx.image('art/hero.png') })\n"
                             "local wrong: number = 'one'\n"
                             "return { fields = fields }\n";

TEST(without_a_thread_a_script_is_refused_and_every_callback_stays_at_home) {
  static const spfx_id script = {1};
  heard opening = {.home = SDL_GetCurrentThreadID()};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){hear, &opening});
  for (int first = 0; first < 3; first++) {
    for (int count = 1; count < 100; count += 98) { // One is refused, or all from there on.
      heard h = {.home = SDL_GetCurrentThreadID()};
      spfx_script_env *env = spfx_script_env_create(
          &(spfx_script_env_desc){.diag = {hear, &h}, .registry = registry, .find = find, .user = &h});
      expect(first, count);
      CHECK(spfx_script_env_set_file(env, script, "scripts/a.luau", source, strlen(source)));
      expect(first, count);
      spfx_bytes payload = spfx_script_compile(env, script, false);
      bool hit = SDL_GetAtomicInt(&asked) > first;
      CHECK_INT(payload.len == 0, hit);
      CHECK_INT(h.no_thread, hit);
      if (hit) CHECK_STR(h.path, "scripts/a.luau");
      spfx_script_free(env, payload);
      h.no_thread = h.others = 0;
      expect(first, count);
      CHECK(spfx_script_check(env, script) > 0);
      hit = SDL_GetAtomicInt(&asked) > first;
      CHECK_INT(h.no_thread, hit); // Once, however many of its steps get none.
      if (!hit) CHECK(h.others > 0);
      CHECK_INT(h.away, 0);
      spfx_script_env_destroy(env);
    }
  }
  spfx_registry_destroy(registry);
}

TEST(without_a_thread_a_sheet_is_refused) {
  heard h = {.home = SDL_GetCurrentThreadID()};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){hear, &h});
  const spfx_doc_schema *schema = prj_engine_schema_create((spfx_allocator){0});
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.schema = schema, .diag = {hear, &h}});
  static const char text[] = "spfx = \"sheet 1\"\nid = \"5s9vfeb62khg\"\n";
  spfx_id sheet = spfx_store_load(store, "sheets/a.sheet.toml", (spfx_id){0}, text, strlen(text));
  spfx_script_env *env = spfx_script_env_create(
      &(spfx_script_env_desc){.diag = {hear, &h}, .registry = registry, .find = find, .user = &h});
  spfx_bytes luau = {"", 1}, payload = {"", 1};
  expect(0, 1);
  CHECK(!spfx_sheet_compile(env, store, sheet, false, &luau, &payload));
  CHECK(!luau.len && !payload.len);
  CHECK_INT(h.no_thread, 1);
  CHECK_STR(h.path, "sheets/a.sheet.toml");
  expect(0, 0);
  CHECK(spfx_sheet_compile(env, store, sheet, false, &luau, &payload));
  CHECK(luau.len && payload.len);
  spfx_script_free(env, luau);
  spfx_script_free(env, payload);
  CHECK_INT(h.no_thread + h.others, 1);
  CHECK_INT(h.away, 0);
  spfx_script_env_destroy(env);
  spfx_store_destroy(store);
  prj_engine_schema_destroy(schema);
  spfx_registry_destroy(registry);
}
