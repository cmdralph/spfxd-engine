// Scripts can't use up the stack of the program they run in, whatever calls whatever.
#include "script_run/rig.h"
#include "script_run/small_stack.h"

static struct {
  rig r; // Too large for a small stack.
  spfx_entity entity;
  int calls, spawns;
} deep;

static bool call_go(spfx_entity entity) {
  return spfx_script_call(deep.r.scripts, entity, (spfx_id){1}, "go", NULL, 0, NULL);
}

static void call_again(spfx_world *world, const void *args, void *result) {
  (void)world, (void)args, (void)result;
  deep.calls++;
  call_go(deep.entity);
}

// A new object, whose `start` runs before its first call.
static void call_breed(spfx_world *world, const void *args, void *result) {
  (void)world, (void)args, (void)result;
  deep.spawns++;
  call_go(rig_spawn(&deep.r, "Child", 1));
}

// Reads and writes a field, as the deepest thing that happens.
static void call_touch(spfx_world *world, const void *args, void *result) {
  (void)world, (void)args, (void)result;
  spfx_script_value v;
  if (spfx_script_get(deep.r.scripts, deep.entity, (spfx_id){1}, "hp", &v))
    spfx_script_set(deep.r.scripts, deep.entity, (spfx_id){1}, "hp", &v);
}

typedef struct deep_case {
  const char *name, *start, *go; // The bodies of two functions.
  bool ends;                     // It comes to its end by itself, so nothing has to be reported.
  bool goes_on;                  // A chain without end: it goes on a tick at a time, and nothing is reported.
} deep_case;

static const deep_case cases[] = {
    // Scripts and C calling each other, on every way in.
    {"call", "", "touch() again()"},
    {"call twice", "", "again() again()"},
    {"call in pcall", "", "pcall(again) error('x')"},
    {"call in a sequence", "", "self:run(function() again() end)"},
    {"call in start", "breed()", ""},
    {"call in a comparison", "", "table.sort({1, 2, 3}, function() again() return false end)"},
    {"call in a replacement", "", "string.gsub('a', 'a', function() again() return 'a' end)"},
    {"call in a metamethod", "", "return setmetatable({}, {__index = function() again() end}).x"},
    {"call in coroutines", "",
     "local n = 0 local function f() n += 1 if n % 40 == 0 then again() else coroutine.wrap(f)() end end "
     "f()"},
    {"call in replacements", "",
     "local n = 0 local function f() n += 1 if n % 20 == 0 then again() else string.gsub('a', 'a', "
     "function() "
     "f() end) end end f()"},
    // Sequences that begin sequences.
    {"sequences", "", "local function f() self:run(f) end f()", .goes_on = true},
    {"sequences in coroutines", "",
     "local function f() coroutine.wrap(function() self:run(f) end)() end f()", .goes_on = true},
    // Luau calling itself through its own C code.
    {"replacement", "", "local function f() string.gsub('a', 'a', function() f() end) end f()"},
    {"comparison", "", "local function f() table.sort({1, 2}, function() f() return false end) end f()"},
    {"coroutines", "", "local function f() coroutine.wrap(f)() end f()"},
    {"coroutines, caught", "", "local function f() coroutine.resume(coroutine.create(f)) end f()", true},
    {"pcall", "", "local function f() pcall(f) end f()", true},
    {"xpcall", "", "local function f() xpcall(error, f) end f()", true},
    {"iterator", "",
     "local m = {} m.__iter = function(t) for _ in t do end end for _ in setmetatable({}, m) do end"},
    {"index", "", "local m = {} m.__index = function(t, k) return t[k] end return setmetatable({}, m).x"},
    {"join", "",
     "local m = {} m.__concat = function(a, b) return a .. b end return setmetatable({}, m) .. 'a'"},
    {"text", "",
     "local m = {} m.__tostring = function(t) return tostring(t) end return tostring(setmetatable({}, m))"},
    {"C alone", "", "local m = {__call = pcall} local t = setmetatable({}, m) table.sort({t, t, t}, pcall)",
     true},
    {"C alone at the end", "",
     "local m = {__call = pcall} local t = setmetatable({}, m) local function f() string.gsub('a', 'a', "
     "function() pcall(table.sort, {t, t, t}, pcall) f() end) end f()"},
    {"join at the end", "",
     "local m = {} m.__concat = function(a, b) return a .. b end local t = setmetatable({}, m) local "
     "function "
     "f() pcall(function() return t .. 'a' end) coroutine.wrap(f)() end f()"},
    {"pattern", "", "string.match(string.rep('a', 1000), string.rep('a?', 400) .. 'b')", true},
    {"nested tables", "", "local t = {} for i = 1, 100000 do t = {t} end t = nil", true},
};

static void run_case(void *user) {
  const deep_case *c = user;
  char source[2048];
  snprintf(source, sizeof(source),
           "local T = {}\nfunction T.start(self) %s end\nfunction T.go(self) %s\nend\n"
           "function T.fine(self) return 7 end return T",
           c->start, c->go);
  CHECK(rig_load(&deep.r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("hp", 3)}}, source, NULL));
  deep.entity = rig_spawn(&deep.r, "Deep", 1);
  call_go(deep.entity);
}

static void tick_on(void *user) {
  (void)user;
  rig_tick(&deep.r, 100);
}

static void run_after(void *user) {
  spfx_script_value v;
  (void)user;
  CHECK(spfx_script_call(deep.r.scripts, deep.entity, (spfx_id){1}, "fine", NULL, 0, &v) && v.as.number == 7);
}

TEST(stack_is_never_used_up) {
  static const spfx_function_info functions[] = {{.name = "again", .call = call_again},
                                                 {.name = "breed", .call = call_breed},
                                                 {.name = "touch", .call = call_touch}};
  static const spfx_schema schema = {.functions = functions, .function_count = 3};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
    CHECK(spfx_registry_add(registry, &schema));
    deep.calls = deep.spawns = 0;
    rig_open_with(&deep.r, registry, (spfx_scripts_desc){0});
    on_small_stack(run_case, (void *)&cases[i]);
    if (cases[i].goes_on) {
      on_small_stack(tick_on, NULL);
      spfx_scripts_stats stats;
      spfx_scripts_get_stats(deep.r.scripts, &stats);
      CHECK_INT(stats.sequences, 1); // The one link that waits for the next tick.
      CHECK_QUIET(&deep.r);
      CHECK(spfx_script_call(deep.r.scripts, deep.entity, (spfx_id){1}, "fine", NULL, 0, NULL));
      spfx_despawn(deep.r.world, deep.entity); // Which ends the chain.
      rig_tick(&deep.r, 1);
      deep.entity = rig_spawn(&deep.r, "Deep", 1);
    } else if (!cases[i].ends && !rig_reports(&deep.r, "script.recursion") &&
               !rig_reports(&deep.r, "script.too-long")) {
      test_fail(__FILE__, __LINE__, "%s: nothing said that it went too deep", cases[i].name);
    }
    spfx_scripts_resume(deep.r.scripts, (spfx_id){1}); // Some also ran too long.
    deep.r.count = 0;
    on_small_stack(run_after, NULL);
    CHECK_QUIET(&deep.r);
    rig_close(&deep.r);
    spfx_registry_destroy(registry);
  }
}
