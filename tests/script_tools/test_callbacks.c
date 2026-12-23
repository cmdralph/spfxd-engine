// When and where the program's own functions are called, and what they may do.
#include "import/import.h"
#include "support.h"
#include <SDL3/SDL.h>

typedef struct at_home {
  SDL_ThreadID home;
  spfx_script_env *env;
  int reports, finds, away; // away: calls that came on another thread.
  bool again;               // The report function asks the environment something in turn.
} at_home;

static void note_thread(at_home *h) {
  h->away += SDL_GetCurrentThreadID() != h->home;
}

static void home_diag(void *user, const spfx_diag *diag) {
  at_home *h = user;
  (void)diag;
  note_thread(h);
  h->reports++;
  if (!h->again) return;
  h->again = false;
  static const char source[] = "local fields = spfx.fields({ art = spfx.image('art/hero.png') })\n"
                               "return { fields = fields }\n";
  CHECK(spfx_script_env_set_file(h->env, (spfx_id){2}, "scripts/other.luau", source, strlen(source)));
}

static spfx_id home_find(void *user, const char *path) {
  (void)path;
  at_home *h = user;
  note_thread(h);
  h->finds++;
  return (spfx_id){77};
}

// The header promises that the program's functions are called on the program's thread, though Luau is read on
// another.
TEST(callbacks_come_on_the_thread_that_called) {
  fixture *f = fixture_open();
  at_home h = {.home = SDL_GetCurrentThreadID()};
  h.env = spfx_script_env_create(&(spfx_script_env_desc){
      .diag = {home_diag, &h}, .registry = f->registry, .find = home_find, .user = &h});
  static const char source[] = "local fields = spfx.fields({ art = spfx.image('art/hero.png') })\n"
                               "local M = { fields = fields }\n"
                               "function M.update(self) local n: number = 'one' end\n"
                               "return M\n";
  CHECK(spfx_script_env_set_file(h.env, SCRIPT_ID, "scripts/test.luau", source, strlen(source)));
  CHECK(h.finds > 0);
  int finds = h.finds;
  spfx_bytes payload = spfx_script_compile(h.env, SCRIPT_ID, false);
  CHECK(payload.len > 0);
  CHECK(h.finds > finds);
  spfx_script_free(h.env, payload);
  h.again = true;
  CHECK_INT(spfx_script_check(h.env, SCRIPT_ID), 1);
  CHECK(h.reports >= 2); // The type error, and the warning about `update`.
  CHECK_INT(h.away, 0);
  spfx_script_env_destroy(h.env);
  fixture_close(f);
}

// A report function may ask for anything in turn, a sheet too, which reads Luau on a thread of its own.
typedef struct sheet_from_report {
  spfx_script_env *env;
  const spfx_store *store;
  int reports;
  bool compiled;
} sheet_from_report;

static void compile_a_sheet(void *user, const spfx_diag *diag) {
  sheet_from_report *s = user;
  (void)diag;
  if (s->reports++) return;
  spfx_bytes luau, payload;
  s->compiled = spfx_sheet_compile(s->env, s->store, spfx_id_parse("5s9vfeb62khg"), false, &luau, &payload);
}

// More arguments than Luau has registers for: only its compiler sees that, on the reading thread.
static const char *sheet_too_large_for_luau(void) {
  static char text[4096];
  int n = SDL_snprintf(text, sizeof(text),
                       "spfx = \"sheet 1\"\nid = \"5s9vfeb62khg\"\n[row.1111111111r1]\non = \"start\"\n"
                       "[if.222222222c01]\nparent = \"1111111111r1\"\nop = \"test\"\nvalue = \"math.max(1");
  for (int i = 0; i < 300; i++) n += SDL_snprintf(text + n, sizeof(text) - (size_t)n, ", 1");
  SDL_snprintf(text + n, sizeof(text) - (size_t)n, ") > 0\"\n");
  return text;
}

TEST(a_sheet_is_reported_on_the_thread_that_called) {
  fixture *f = fixture_open();
  const char *text = sheet_too_large_for_luau();
  const spfx_doc_schema *schema = prj_engine_schema_create((spfx_allocator){0});
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.schema = schema, .diag = fixture_sink(f)});
  spfx_id sheet = spfx_store_load(store, "sheets/a.sheet.toml", (spfx_id){0}, text, strlen(text));
  at_home h = {.home = SDL_GetCurrentThreadID()};
  h.env = spfx_script_env_create(&(spfx_script_env_desc){
      .diag = {home_diag, &h}, .registry = f->registry, .find = home_find, .user = &h});
  spfx_bytes luau, payload;
  CHECK(!spfx_sheet_compile(h.env, store, sheet, false, &luau, &payload));
  CHECK(h.reports > 0);
  CHECK_INT(h.away, 0);
  spfx_script_env_destroy(h.env);
  spfx_store_destroy(store);
  prj_engine_schema_destroy(schema);
  fixture_close(f);
}

TEST(a_report_function_may_compile_a_sheet) {
  fixture *f = fixture_open();
  const char *text = sheet_too_large_for_luau();
  sheet_from_report s = {0};
  const spfx_doc_schema *schema = prj_engine_schema_create((spfx_allocator){0});
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.schema = schema, .diag = fixture_sink(f)});
  spfx_store_load(store, "sheets/a.sheet.toml", (spfx_id){0}, text, strlen(text));
  s.store = store;
  s.env =
      spfx_script_env_create(&(spfx_script_env_desc){.diag = {compile_a_sheet, &s}, .registry = f->registry});
  static const char source[] = "local x: number = 'a'\nreturn {}\n";
  CHECK(spfx_script_env_set_file(s.env, SCRIPT_ID, "scripts/test.luau", source, strlen(source)));
  CHECK_INT(spfx_script_check(s.env, SCRIPT_ID), 1);
  CHECK(!s.compiled);
  CHECK(s.reports >= 2); // The type error, and what is wrong with the sheet.
  spfx_script_env_destroy(s.env);
  spfx_store_destroy(store);
  prj_engine_schema_destroy(schema);
  fixture_close(f);
}

// ---- What they may do ----

typedef struct busy {
  spfx_script_env *env;
  bool replace, remove; // The script being checked. Neither: checks another one.
  int first, second;    // Reports about each.
  int calls;
  size_t errors; // The nested check's answer.
  bool refused;
} busy;

#define OTHER_ID ((spfx_id){2})

static const char three_errors[] =
    "local a: number = 'a'\nlocal b: number = 'b'\nlocal c: number = 'c'\nreturn {}\n";
static const char two_errors[] = "local d: string = 1\nlocal e: string = 2\nreturn {}\n";

static void act_when_told(void *user, const spfx_diag *diag) {
  busy *b = user;
  b->first += diag->asset.value == SCRIPT_ID.value;
  b->second += diag->asset.value == OTHER_ID.value;
  if (b->calls++) return;
  if (b->remove) {
    CHECK(spfx_script_env_set_file(b->env, SCRIPT_ID, NULL, NULL, 0));
  } else if (b->replace) {
    CHECK(spfx_script_env_set_file(b->env, SCRIPT_ID, "scripts/a.luau", two_errors, strlen(two_errors)));
    b->errors = spfx_script_check(b->env, SCRIPT_ID);
  } else {
    b->errors = spfx_script_check(b->env, OTHER_ID);
  }
}

static void busy_open(busy *b, const fixture *f) {
  b->env =
      spfx_script_env_create(&(spfx_script_env_desc){.diag = {act_when_told, b}, .registry = f->registry});
  CHECK(spfx_script_env_set_file(b->env, SCRIPT_ID, "scripts/a.luau", three_errors, strlen(three_errors)));
  CHECK(spfx_script_env_set_file(b->env, OTHER_ID, "scripts/b.luau", two_errors, strlen(two_errors)));
}

TEST(a_report_function_may_check_another_script) {
  fixture *f = fixture_open();
  busy b = {0};
  busy_open(&b, f);
  CHECK_INT(spfx_script_check(b.env, SCRIPT_ID), 3);
  CHECK_INT(b.errors, 2);
  CHECK_INT(b.first, 3);
  CHECK_INT(b.second, 2);
  spfx_script_env_destroy(b.env);
  fixture_close(f);
}

TEST(a_report_function_may_replace_the_script_it_hears_about) {
  fixture *f = fixture_open();
  for (int remove = 0; remove < 2; remove++) {
    busy b = {.remove = remove, .replace = !remove};
    busy_open(&b, f);
    CHECK_INT(spfx_script_check(b.env, SCRIPT_ID), 3); // Of the text there was when it was called.
    CHECK_INT(b.first, remove ? 3 : 5);
    CHECK_INT(b.errors, remove ? 0 : 2);
    CHECK((spfx_script_declared(b.env, SCRIPT_ID) == NULL) == remove);
    spfx_script_env_destroy(b.env);
  }
  fixture_close(f);
}

static void note_refusal(void *user, const spfx_diag *diag) {
  busy *b = user;
  b->refused |= !strcmp(diag->code, "script.unreadable");
}

static spfx_id find_and_replace(void *user, const char *path) {
  (void)path;
  busy *b = user;
  b->calls++;
  CHECK(!spfx_script_env_set_file(b->env, SCRIPT_ID, NULL, NULL, 0));
  return (spfx_id){77};
}

TEST(a_script_stays_while_a_path_in_it_is_looked_up) {
  fixture *f = fixture_open();
  busy b = {0};
  b.env = spfx_script_env_create(&(spfx_script_env_desc){
      .diag = {note_refusal, &b}, .registry = f->registry, .find = find_and_replace, .user = &b});
  static const char source[] = "local fields = spfx.fields({ art = spfx.image('art/hero.png') })\n"
                               "return { fields = fields }\n";
  CHECK(spfx_script_env_set_file(b.env, SCRIPT_ID, "scripts/a.luau", source, strlen(source)));
  CHECK(b.calls > 0);
  CHECK(b.refused);
  const spfx_script_declaration *declared = spfx_script_declared(b.env, SCRIPT_ID);
  CHECK(declared && declared->field_count == 1 && declared->fields[0].asset.value == 77);
  spfx_script_env_destroy(b.env);
  fixture_close(f);
}

// Reads another script, whose path is then looked up in the middle of the first look, before it asks.
static spfx_id find_by_compiling(void *user, const char *path) {
  busy *b = user;
  if (!strcmp(path, "art/other.png")) return (spfx_id){78};
  b->calls++;
  spfx_bytes other = spfx_script_compile(b->env, OTHER_ID, false);
  CHECK(other.len > 0);
  spfx_script_free(b->env, other);
  b->refused = false;
  CHECK(!spfx_script_env_set_file(b->env, SCRIPT_ID, NULL, NULL, 0));
  return (spfx_id){77};
}

TEST(a_script_stays_though_another_was_read_during_the_look) {
  fixture *f = fixture_open();
  busy b = {0};
  b.env = spfx_script_env_create(&(spfx_script_env_desc){
      .diag = {note_refusal, &b}, .registry = f->registry, .find = find_by_compiling, .user = &b});
  static const char other[] = "local fields = spfx.fields({ art = spfx.image('art/other.png') })\n"
                              "return { fields = fields }\n";
  static const char source[] = "local fields = spfx.fields({ art = spfx.image('art/hero.png') })\n"
                               "return { fields = fields }\n";
  CHECK(spfx_script_env_set_file(b.env, OTHER_ID, "scripts/b.luau", other, strlen(other)));
  CHECK(spfx_script_env_set_file(b.env, SCRIPT_ID, "scripts/a.luau", source, strlen(source)));
  CHECK(b.calls > 0);
  spfx_bytes payload = spfx_script_compile(b.env, SCRIPT_ID, false);
  CHECK(payload.len > 0);
  spfx_script_free(b.env, payload);
  CHECK(b.refused);
  // Afterwards it may go.
  CHECK(spfx_script_env_set_file(b.env, SCRIPT_ID, NULL, NULL, 0));
  spfx_script_env_destroy(b.env);
  fixture_close(f);
}
