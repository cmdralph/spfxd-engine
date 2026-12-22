// The type checker: good scripts are clean, and mistakes are named in plain words.
#include "support.h"

#include "import/import.h"

#include <SDL3/SDL.h>

#define SCRIPT(body)                                                                                         \
  "local fields = spfx.fields({ speed = 6, title = 'a', sprite = spfx.need.sprite })\n"                      \
  "type Self = typeof(fields)\n"                                                                             \
  "local M = { fields = fields }\n"                                                                          \
  "function M.tick(self: Self, dt: number)\n" body "\nend\nreturn M\n"

TEST(good_scripts_are_clean) {
  static const char *const files[] = {
      "script_tools/scripts/walker.luau",
      "data/projects/coin-cave/scripts/coin.luau",
      "data/projects/coin-cave/scripts/player.luau",
  };
  for (size_t file = 0; file < BAS_COUNT(files); file++) {
    fixture *f = fixture_open();
    char *source = load_file(files[file], NULL);
    size_t errors = fixture_check(f, source);
    for (int i = 0; i < f->count && i < BAS_COUNT(f->seen); i++)
      printf("  %s:%d:%d %s %s\n", files[file], f->seen[i].line, f->seen[i].column, f->seen[i].message,
             f->seen[i].hint);
    CHECK_INT(errors, 0);
    CHECK_INT(f->count, 0);
    SDL_free(source);
    fixture_close(f);
  }
}

TEST(mistakes_are_named_in_plain_words) {
  static const struct {
    const char *body, *message, *hint;
  } wrong[] = {
      {"self.sped = 3", "This script has no field \"sped\".", "Did you mean `speed`?"},
      {"print(self.sped)", "This script has no field \"sped\".", "Did you mean `speed`?"},
      {"self.elephant = 3", "This script has no field \"elephant\".", "Add it to spfx.fields to use it."},
      {"self.speed = 'fast'", "This has to be a number, but it's a text.", ""},
      {"self.speed = nil", "This has to be a number, but it's nothing (nil).", ""},
      {"self.sprite.colour = color.red", "A Sprite has no \"colour\".", "Did you mean `color`?"},
      {"self.sprite.color = 5", "This has to be a color, but it's a number.", ""},
      {"self.entity.positoin = vector.zero", "An entity has no \"positoin\".", "Did you mean `position`?"},
      {"self.entity.alive = true", "\"alive\" can only be read.", ""},
      {"self.entity.parent = nil", "\"parent\" can only be read.", ""},
      {"self.entity.position.x = 1", "\"x\" can only be read.", "A vector can't be changed in place."},
      {"self.entity.sprite.flip_x = true", "`self.entity.sprite` can be nothing (nil).",
       "Check it first: `if self.entity.sprite then`."},
      {"local e = self.entity:find('a')\ne:despawn()", "`e` can be nothing (nil).", "`if e then`"},
      {"self.entity.parent.parent.x = 1", "`self.entity.parent` can be nothing (nil).", ""},
      {"self:run_onec('a', function() end)", "This script has no field \"run_onec\".",
       "Did you mean `run_once`?"},
      {"self:stop()", "`self:stop` needs 1 value, but gets 0.", ""},
      {"wiat(1)", "There's nothing called \"wiat\".", "Did you mean `wait`?"},
      {"local target = 1\nprint(tarket)", "There's nothing called \"tarket\".", "Did you mean `target`?"},
      {"local x: Sprit = 1", "There's no type called \"Sprit\".", ""},
      {"for enemy in each('enemy') do enemy.xx = 1 end", "An entity has no \"xx\".", ""},
      {"self.speed()", "Only functions can be called, and this is a number.", ""},
      {"local M2 = require('./x')", "Scripts can't use require yet.", ""},
      {"getfenv()", "There's nothing called \"getfenv\".", ""},
      {"os.exit()", "There's nothing called \"os\".", ""},
      {"math.randomseed(1)", "no \"randomseed\"", ""},
      {"local r = nearest('robot', vector.zero)\nif r and r.robot_arm then r.robot_arm.mood = 'sad' end",
       "This has to be the text \"calm\" or the text \"angry\", but it's", ""},
  };
  fixture *f = fixture_open();
  for (int i = 0; i < BAS_COUNT(wrong); i++) {
    char source[1024];
    SDL_snprintf(source, sizeof(source), SCRIPT("%s"), wrong[i].body);
    int line = 5 + (strchr(wrong[i].body, '\n') != NULL);
    size_t errors = fixture_check(f, source);
    CHECK(errors > 0);
    CHECK_INT(f->count, errors);
    EXPECT_FIRST(f, source, line, wrong[i].message);
    if (!strstr(f->seen[0].hint, wrong[i].hint))
      test_fail(__FILE__, __LINE__, "the hint for %s is \"%s\"", wrong[i].body, f->seen[0].hint);
    CHECK_STR(f->seen[0].path, "scripts/test.luau");
  }
  fixture_close(f);
}

TEST(callbacks_nobody_calls_get_a_warning) {
  static const struct {
    const char *source;
    const char *message, *hint; // NULL: no warning at all.
  } cases[] = {
      {"function M.update(self: Self, dt: number) end", "Nothing calls `update`.", "Did you mean `tick`?"},
      {"function M._process(self: Self, dt: number) end", "Nothing calls `_process`.",
       "Did you mean `tick`?"},
      {"function M.FixedUpdate(self: Self) end", "Nothing calls `FixedUpdate`.", "Did you mean `tick`?"},
      {"function M.strat(self: Self) end", "Nothing calls `strat`.", "Did you mean `start`?"},
      {"function M.Tick(self: Self) end", "Nothing calls `Tick`.", "Did you mean `tick`?"},
      {"function M.on_start(self: Self) end", "Nothing calls `on_start`.", "Did you mean `start`?"},
      {"function M.on_touch(self: Self, event: any) end", "can't react to events yet",
       "start, tick and frame"},
      {"M.update = function(self: Self) end", "Nothing calls `update`.", "Did you mean `tick`?"},
      {"M.update = function(self: Self) end\nfunction M.tick(self: Self) M.update(self) end", NULL, NULL},
      {"function M.tick(self, dt) end", "`self` has no type here", "function M.tick(self: Self, dt: number)"},
      {"function M:start() end", "`self` has no type here", "function M.start(self: Self)"},
      {"function M.tick(dt: number) end", "is `self`, not `dt`", "function M.tick(self: Self, dt: number)"},
      {"function M.update(self: Self) end\nfunction M.tick(self: Self) M.update(self) end", NULL, NULL},
      {"function M.heal(self: Self, amount: number) end", NULL, NULL},
      {"function M.update(count: number) return count end", NULL, NULL},
      {"function M.start(self: Self) end", NULL, NULL},
  };
  fixture *f = fixture_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char source[1024];
    SDL_snprintf(source, sizeof(source),
                 "local fields = spfx.fields({})\ntype Self = typeof(fields)\n"
                 "local M = { fields = fields } :: any\n%s\nreturn M\n",
                 cases[i].source);
    CHECK_INT(fixture_check(f, source), 0);
    if (!cases[i].message) {
      if (f->count) test_fail(__FILE__, __LINE__, "%s\ngave \"%s\"", source, f->seen[0].message);
      continue;
    }
    EXPECT_FIRST(f, source, 4, cases[i].message);
    CHECK_INT(f->seen[0].severity, SPFX_WARNING);
    if (!strstr(f->seen[0].hint, cases[i].hint))
      test_fail(__FILE__, __LINE__, "the hint for %s is \"%s\"", cases[i].source, f->seen[0].hint);
  }
  fixture_close(f);
}

TEST(checking_runs_no_code_and_leaves_nothing_behind) {
  fixture *f = fixture_open();
  const char *evil = "type function forever()\n  while true do end\nend\nlocal x: forever<> = 1\nreturn {}\n";
  CHECK_INT(fixture_check(f, evil), 1);
  EXPECT_FIRST(f, evil, 1, "can't define type functions");
  // A file can't change what the next one sees.
  fixture_check(f, "export type Sprite = number\nwait = nil :: any\nreturn {}\n");
  CHECK_INT(fixture_check(f, SCRIPT("wait(1)\nself.sprite.flip_x = true")), 0);
  CHECK_INT(f->count, 0);
  CHECK_INT(fixture_check(f, "local x = \n"), 1);
  CHECK_STR(f->seen[0].code, "script.syntax");
  CHECK_INT(fixture_check(f, "--!nocheck\nlocal x: number = 'a'\nreturn {}\n"), 0);
  fixture_close(f);
}

TEST(a_new_component_is_known_at_once) {
  fixture *f = fixture_open();
  const char *source = SCRIPT("local e = self.entity.wheel\nif e then e.size = 2 end");
  CHECK(fixture_check(f, source) > 0);
  static const spfx_field_info size = {.name = "size", .kind = SPFX_KIND_F64};
  CHECK(spfx_registry_declare(f->registry,
                              &(spfx_type_info){.name = "wheel", .field_count = 1, .fields = &size}));
  CHECK_INT(fixture_check(f, source), 0);
  fixture_close(f);
}

TEST(names_are_suggested_only_when_close) {
  const char *const names[] = {"tick", "position", "x"};
  CHECK_STR(sct_nearest("tcik", names, 3), "tick");
  CHECK_STR(sct_nearest("Position", names, 3), "position");
  CHECK_STR(sct_nearest("postion", names, 3), "position");
  CHECK(!sct_nearest("elephant", names, 3));
  CHECK(!sct_nearest("", names, 3));
  CHECK(!sct_nearest("a_name_much_longer_than_anybody_would_ever_type_by_hand", names, 3));
}

TEST(problems_in_a_sheet_name_the_row) {
  fixture *f = fixture_open();
  const char *source = "local M = {}\nwiat(1)\nprint(nme)\nprint(oops)\nreturn M\nlocal";
  const char *good_until_the_end = "local M = {}\nwiat(1)\nprint(nme)\nprint(oops)\nreturn M\n";
  char label[] = "when it starts: wait";
  const sct_line lines[] = {{{0}, {0}, NULL}, {{11}, {12}, label}, {{11}, {0}, NULL}};
  CHECK_INT(fixture_check(f, good_until_the_end), 3);
  CHECK_INT(f->seen[0].line, 2);
  sct_env_set_lines(f->env, SCRIPT_ID, lines, 3);
  label[0] = '?'; // It has its own copy.
  fixture_forget(f);
  CHECK_INT(spfx_script_check(f->env, SCRIPT_ID), 3);
  CHECK_STR(f->seen[0].message, "when it starts: wait: There's nothing called \"wiat\".");
  CHECK_STR(f->seen[0].hint, "Did you mean `wait`?");
  CHECK_INT(f->seen[0].object.value, 12);
  CHECK_INT(f->seen[0].asset.value, SCRIPT_ID.value);
  CHECK(!f->seen[0].line && !f->seen[0].column);
  CHECK_INT(f->seen[1].object.value, 11); // No block, no label.
  CHECK_STR(f->seen[1].message, "There's nothing called \"nme\".");
  CHECK_INT(f->seen[2].object.value, 0); // Past the last entry.
  CHECK_INT(f->seen[2].line, 0);
  // New text is a plain script until it gets lines of its own.
  CHECK_INT(fixture_check(f, source), 1);
  CHECK_INT(f->seen[0].line, 6);
  sct_env_set_lines(f->env, (spfx_id){99}, lines, 3);
  fixture_close(f);
}

// The approved example of the documented `nearest` pattern must not be told to do what would break it.
TEST(a_compiled_sheet_is_not_warned_about_its_own_variables) {
  fixture *f = fixture_open();
  size_t size;
  char *source = load_file("sheet/golden/collect.luau", &size);
  CHECK_INT(fixture_check(f, source), 0);
  for (int i = 0; i < f->count; i++) test_fail(__FILE__, __LINE__, "%s", f->seen[i].message);
  SDL_free(source);
  fixture_close(f);
}

// Entities count as true in Luau, whether they are there or not.
TEST(entities_as_conditions_are_pointed_out) {
#define TARGET(body)                                                                                         \
  "local fields = spfx.fields({ target = spfx.entity(), on = true })\n"                                      \
  "type Self = typeof(fields)\n"                                                                             \
  "local M = { fields = fields }\n"                                                                          \
  "function M.tick(self: Self, dt: number)\n" body "\nend\nreturn M\n"
  static const struct {
    const char *source, *value;
    int line;
  } wrong[] = {
      {TARGET("if self.target then print(1) end"), "self.target", 5},
      {TARGET("if self.on then print(1)\nelseif self.target then print(1) end"), "self.target", 6},
      {TARGET("if not self.target then return end"), "self.target", 5},
      {TARGET("if self.on and (self.target) then print(1) end"), "self.target", 5},
      {TARGET("if self.target and self.on then print(1) end"), "self.target", 5},
      {TARGET("while self.target do self.target.x += 1 end"), "self.target", 5},
      {TARGET("repeat self.on = false until self.target"), "self.target", 5},
      {TARGET("print(if self.target then 1 else 2)"), "self.target", 5},
      {TARGET("local goal = self.target\nif goal then print(1) end"), "goal", 6},
      {TARGET("local goal = self.target or self.entity\nprint(goal)"), "self.target", 5},
  };
  for (int i = 0; i < BAS_COUNT(wrong); i++) {
    fixture *f = fixture_open();
    CHECK_INT(fixture_check(f, wrong[i].source), 0); // A warning, not an error.
    CHECK_INT(f->count, 1);
    CHECK_STR(f->seen[0].code, "script.always-true");
    CHECK_INT(f->seen[0].severity, SPFX_WARNING);
    CHECK_INT(f->seen[0].line, wrong[i].line);
    char text[128];
    snprintf(text, sizeof(text), "`%s` counts as true even if there is no entity.", wrong[i].value);
    CHECK_STR(f->seen[0].message, text);
    snprintf(text, sizeof(text), "Write `%s.alive`.", wrong[i].value);
    CHECK_STR(f->seen[0].hint, text);
    fixture_close(f);
  }
  static const char *const right[] = {
      TARGET("if self.target.alive then print(1) end"),
      TARGET("if self.target == self.entity then print(1) end"),
      TARGET("local near = nearest('enemy', self.entity.position)\nif near and near.alive then print(1) end"),
      TARGET("local up = self.entity.parent\nif not up then return end\nprint(up.x)"),
      TARGET("if self.entity.sprite then print(1) end"),
      TARGET("local all = { self.target }\nif all[1].alive or self.on then print(1) end"),
      // A local that begins as nothing can really be nothing: this is how a sheet's row holds what it found,
      // and asking such a local for its `alive` would stop the script.
      TARGET("local coin: Entity = nil :: any\ncoin = nearest('coin', self.entity.position) :: Entity\n"
             "if coin and self.on then coin:despawn() end"),
      TARGET("local coin: Entity\nif self.on then coin = self.target end\nif coin then print(1) end"),
      TARGET("local a: Entity, b: Entity = (nil) :: any, nil :: any\nif a or not b then print(1) end"),
  };
  for (int i = 0; i < BAS_COUNT(right); i++) {
    fixture *f = fixture_open();
    CHECK_INT(fixture_check(f, right[i]), 0);
    if (f->count) test_fail(__FILE__, __LINE__, "%s\n%s", f->seen[0].message, right[i]);
    fixture_close(f);
  }
}

// ---- The program's own thread ----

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
  // The one the project uses says nothing, but it may have to look for a path.
  int reports = h.reports;
  sct_sheet_give(h.env, store, sheet);
  CHECK_INT(h.reports, reports);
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
