// Calls from C into scripts, also from inside a script that is calling C.
#include "script_run/rig.h"

typedef struct late_call {
  rig r;
  spfx_entity made, by;
  bool ok;
} late_call;

// What a program does that spawns a thing and lets its script set it up, all in one call from a script.
static bool spawn_and_call(void *user, const char *name, spfx_script_press press) {
  (void)press;
  late_call *c = user;
  if (c->made.id) return false;
  c->made = rig_spawn(&c->r, "New", strtoull(name, NULL, 10));
  c->ok = spfx_script_call(c->r.scripts, c->made, (spfx_id){strtoull(name, NULL, 10)}, "init", NULL, 0, NULL);
  return true;
}

static void open_late(late_call *c) {
  *c = (late_call){0};
  rig_open_with(&c->r, NULL, (spfx_scripts_desc){.host = {.user = c, .action = spawn_and_call}});
  static const char thing[] = "local T = {} function T.init(self) print('init', self.entity) end\n"
                              "function T.start(self) print('start', self.entity) end\n"
                              "function T.tick(self) print('tick', self.entity) end\n"
                              "function T.frame(self) print('frame', self.entity) end return T";
  CHECK(rig_load(&c->r, (payload_desc){.id = 2, .order = 1, .path = "scripts/thing.luau"}, thing, NULL));
}

TEST(call_on_an_entity_made_in_this_tick) {
  // The caller runs before the called script, or is it itself; from `tick` or from `start`.
  static const char *const callers[] = {
      "local T = {} function T.tick(self) if not self.done then self.done = true input.pressed('2') end end "
      "return T",
      "local T = {} function T.start(self) input.pressed('2') end return T",
      "local T = {} function T.frame(self) if not self.done then self.done = true input.pressed('2') end end "
      "return T"};
  for (int i = 0; i < BAS_COUNT(callers); i++) {
    late_call c;
    open_late(&c);
    CHECK(rig_load(&c.r, (payload_desc){.id = 1, .fields = {{.name = "done", .kind = SPFX_KIND_BOOL}}},
                   callers[i], NULL));
    rig_spawn(&c.r, "Old", 2);
    c.by = rig_spawn(&c.r, "Caller", 1);
    rig_tick(&c.r, 1);
    if (i == 2) {
      c.r.count = 0;
      rig_frame(&c.r);
    }
    CHECK(c.ok);
    // It runs at once and joins the others at the next tick or frame.
    CHECK_PRINTED(&c.r, i == 0   ? "start Old start New init New tick Old"
                        : i == 1 ? "start New init New start Old tick Old"
                                 : "start New init New frame Old frame New");
    rig_tick(&c.r, 1);
    CHECK_PRINTED(&c.r, "tick Old tick New");
    rig_close(&c.r);
  }
}

TEST(call_on_a_new_entity_of_the_script_that_runs) {
  late_call c;
  open_late(&c);
  CHECK(rig_load(&c.r, (payload_desc){.id = 3, .order = 2, .path = "scripts/self.luau"},
                 "local T = {} function T.init(self) print('init', self.entity) end\n"
                 "function T.tick(self) print('tick', self.entity) input.pressed('3') end return T",
                 NULL));
  rig_spawn(&c.r, "Old", 3);
  rig_tick(&c.r, 1);
  CHECK(c.ok);
  CHECK_PRINTED(&c.r, "tick Old init New");
  rig_tick(&c.r, 1);
  CHECK_PRINTED(&c.r, "tick Old tick New");
  rig_close(&c.r);
}

// ---- Values ----

static spfx_script_value number(double n) {
  return (spfx_script_value){.kind = SPFX_KIND_F64, .as.number = n};
}

static spfx_script_value text(const char *t) {
  return (spfx_script_value){.kind = SPFX_KIND_STRING, .as.string = {t, strlen(t)}};
}

static bool is_text(const spfx_script_value *v, const char *t) {
  return v->kind == SPFX_KIND_STRING && v->as.string.len == strlen(t) &&
         !memcmp(v->as.string.ptr, t, v->as.string.len);
}

TEST(call_passes_and_returns_every_kind) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(
      &r, (payload_desc){.id = 1},
      "local T = {} function T.same(self, v) return v end function T.none(self) end\n"
      "function T.table(self) return {} end function T.count(self, ...) return select('#', ...) end\n"
      "function T.sum(self, a, b, c, d, e, f, g, h) return a + b + c + d + e + f + g + h end return T",
      NULL));
  spfx_entity e = rig_spawn(&r, "A", 1);
  spfx_id id = {1};
  spfx_script_value v, given[9];
  given[0] = number(1.5);
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_F64 &&
        v.as.number == 1.5);
  given[0] = (spfx_script_value){.kind = SPFX_KIND_BOOL, .as.boolean = true};
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_BOOL && v.as.boolean);
  given[0] = text("h\xc3\xa9llo");
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && is_text(&v, "h\xc3\xa9llo"));
  given[0] = (spfx_script_value){.kind = SPFX_KIND_ENTITY, .as.entity = e};
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_ENTITY);
  CHECK(v.as.entity.id == e.id);
  given[0] = (spfx_script_value){.kind = SPFX_KIND_VEC3, .as.vector = {1, 2, 3}};
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_VEC3);
  CHECK(v.as.vector.x == 1 && v.as.vector.y == 2 && v.as.vector.z == 3);
  given[0] = (spfx_script_value){.kind = SPFX_KIND_COLOR, .as.color = {1, 0, 0, 1}};
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_COLOR);
  CHECK(v.as.color.r == 1 && v.as.color.g == 0 && v.as.color.a == 1);
  given[0] = (spfx_script_value){.kind = SPFX_KIND_ASSET, .as.asset = {77}};
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_ASSET);
  CHECK(v.as.asset.value == 77);
  given[0] = (spfx_script_value){.kind = SPFX_KIND_NONE};
  CHECK(spfx_script_call(r.scripts, e, id, "same", given, 1, &v) && v.kind == SPFX_KIND_NONE);
  CHECK(spfx_script_call(r.scripts, e, id, "none", NULL, 0, &v) && v.kind == SPFX_KIND_NONE);
  CHECK(spfx_script_call(r.scripts, e, id, "table", NULL, 0, &v) && v.kind == SPFX_KIND_NONE);
  for (int i = 0; i < 9; i++) given[i] = number(i + 1);
  CHECK(spfx_script_call(r.scripts, e, id, "sum", given, 8, &v) && v.as.number == 36);
  CHECK(spfx_script_call(r.scripts, e, id, "count", given, 3, &v) && v.as.number == 3);
  CHECK_QUIET(&r);
  CHECK(!spfx_script_call(r.scripts, e, id, "sum", given, 9, &v) && v.kind == SPFX_KIND_NONE);
  CHECK_INT(r.count, 1);
  rig_close(&r);
}

TEST(call_that_cannot_be_made_says_why) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {number = 5} function T.fail(self)\n error('no') end return T", NULL));
  spfx_entity e = rig_spawn(&r, "A", 1), bare = rig_spawn(&r, "Bare", 0), gone = rig_spawn(&r, "Gone", 1);
  spfx_despawn(r.world, gone);
  rig_tick(&r, 1);
  const struct {
    spfx_entity entity;
    uint64_t script;
    const char *method, *why;
  } cases[] = {{e, 1, "missing", "no such function"},    {e, 1, "number", "no such function"},
               {bare, 1, "fail", "does not have"},       {gone, 1, "fail", "is gone"},
               {(spfx_entity){0}, 1, "fail", "is gone"}, {e, 9, "fail", "no script with this id"}};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    r.count = 0;
    CHECK(!spfx_script_call(r.scripts, cases[i].entity, (spfx_id){cases[i].script}, cases[i].method, NULL, 0,
                            NULL));
    CHECK_INT(r.count, 1);
    CHECK_STR(r.diags[0].code, "script.call");
    if (!strstr(r.diags[0].message, cases[i].why)) test_fail(__FILE__, __LINE__, "%s", r.diags[0].message);
  }
  r.count = 0;
  CHECK(!spfx_script_call(r.scripts, e, (spfx_id){1}, "fail", NULL, 0, NULL));
  CHECK_INT(r.diags[0].line, 2);
  rig_close(&r);
}

TEST(call_that_waits_goes_on_as_a_sequence) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {} function T.start(self) print('start') end\n"
                 "function T.open(self, n) print('opens') wait() print('open', n) return 5 end return T",
                 NULL));
  spfx_entity e = rig_spawn(&r, "A", 1);
  spfx_script_value v, n = number(3);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "open", &n, 1, &v) && v.kind == SPFX_KIND_NONE);
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK(stats.sequences == 1 && stats.instances == 1 && stats.modules == 1 && !stats.modules_stopped);
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "start opens open 3");
  rig_close(&r);
}

TEST(set_and_get_fields) {
  rig r;
  rig_open(&r);
  payload_desc desc = {.id = 1,
                       .fields = {NUMBER_FIELD("hp", 3),
                                  {.name = "title", .kind = SPFX_KIND_STRING, .capacity = 8},
                                  {.name = "mood", .kind = SPFX_KIND_ENUM, .choices = {"calm", "wild"}},
                                  {.name = "place", .kind = SPFX_KIND_VEC3}}};
  CHECK(rig_load(&r, desc, "local f = spfx.fields({n = spfx.state(1)}) return {}", NULL));
  spfx_entity e = rig_spawn(&r, "A", 1), bare = rig_spawn(&r, "Bare", 0);
  spfx_id id = {1};
  spfx_script_value v, seven = number(7), word = text("wild"), far = text("far too long");
  CHECK(spfx_script_set(r.scripts, e, id, "hp", &seven));
  CHECK(spfx_script_get(r.scripts, e, id, "hp", &v) && v.kind == SPFX_KIND_F64 && v.as.number == 7);
  CHECK(spfx_script_set(r.scripts, e, id, "mood", &word));
  CHECK(spfx_script_get(r.scripts, e, id, "mood", &v) && v.kind == SPFX_KIND_ENUM);
  v.kind = SPFX_KIND_STRING; // The name of the choice.
  CHECK(is_text(&v, "wild"));
  CHECK(spfx_script_set(r.scripts, e, id, "title", &word));
  CHECK(spfx_script_get(r.scripts, e, id, "title", &v) && is_text(&v, "wild"));
  CHECK_QUIET(&r);
  // Reading what is not there is a question and stays quiet.
  static const char *const absent[] = {"missing", "n", "entity", "started", "disabled", "source", "hp_x"};
  for (int i = 0; i < BAS_COUNT(absent); i++) CHECK(!spfx_script_get(r.scripts, e, id, absent[i], &v));
  CHECK(!spfx_script_get(r.scripts, bare, id, "hp", &v) && v.kind == SPFX_KIND_NONE);
  CHECK(!spfx_script_get(r.scripts, e, (spfx_id){9}, "hp", &v));
  CHECK_QUIET(&r);
  const spfx_script_value bad = number((double)NAN);
  CHECK(!spfx_script_set(r.scripts, e, id, "missing", &seven));
  CHECK(!spfx_script_set(r.scripts, bare, id, "hp", &seven));
  CHECK(!spfx_script_set(r.scripts, e, (spfx_id){9}, "hp", &seven));
  CHECK(!spfx_script_set(r.scripts, e, id, "hp", &word));
  CHECK(!spfx_script_set(r.scripts, e, id, "hp", &bad));
  CHECK(!spfx_script_set(r.scripts, e, id, "mood", &far));
  CHECK(!spfx_script_set(r.scripts, e, id, "place", &seven));
  CHECK_INT(rig_reports(&r, "script.set"), 7);
  CHECK_NEAR(rig_number(&r, e, 1, "hp"), 7, 0);
  rig_close(&r);
}

// ---- Scripts that call C that calls scripts ----

static struct {
  rig *r;
  spfx_entity other;
  int depth;
} nested;

static void call_poke(spfx_world *world, const void *args, void *result) {
  (void)args;
  (void)result;
  (void)world;
  spfx_scripts *s = nested.r->scripts;
  spfx_id id = {1};
  spfx_script_value v, one = number(1);
  // Reading, writing and calling are allowed here.
  CHECK(spfx_script_get(s, nested.other, id, "hp", &v) && v.kind == SPFX_KIND_F64);
  v.as.number += 1;
  CHECK(spfx_script_set(s, nested.other, id, "hp", &v));
  CHECK(spfx_script_call(s, nested.other, id, "poked", &one, 1, &v) && is_text(&v, "thanks"));
  CHECK(!spfx_script_call(s, nested.other, id, "breaks", NULL, 0, &v));
}

static void call_meddle(spfx_world *world, const void *args, void *result) {
  (void)args;
  (void)result;
  (void)world;
  spfx_scripts *s = nested.r->scripts;
  spfx_script_report report;
  CHECK(!spfx_scripts_load(s, NULL, 0, &report) && !report.ok);
  CHECK_INT(spfx_scripts_restart(s, (spfx_id){1}), 0);
  spfx_scripts_tick(s, 1.0f / 60);
  spfx_scripts_frame(s, 1.0f / 60);
  spfx_scripts_destroy(s);
}

static void call_again(spfx_world *world, const void *args, void *result) {
  (void)args;
  (void)result;
  (void)world;
  nested.depth++;
  spfx_script_call(nested.r->scripts, nested.other, (spfx_id){1}, "again", NULL, 0, NULL);
}

static spfx_registry *nested_registry(void) {
  static const spfx_function_info functions[] = {{.name = "poke", .call = call_poke},
                                                 {.name = "meddle", .call = call_meddle},
                                                 {.name = "again", .call = call_again}};
  static const spfx_schema schema = {.functions = functions, .function_count = 3};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  CHECK(spfx_registry_add(registry, &schema));
  return registry;
}

static const char nested_source[] =
    "local T = {}\n"
    "function T.start(self) if self.role == 1 then self:run(function() wait() poke() print('waited') end) "
    "end end\n"
    "function T.tick(self) if self.role == 1 then poke() print('back', self.entity) end\n"
    " if self.role == 2 then meddle() print('still here') end end\n"
    "function T.poked(self, n) self.hp += n print('poked', self.entity) return 'thanks' end\n"
    "function T.breaks(self)\n error('inside') end\n"
    "function T.again(self) again() end return T";

TEST(call_into_a_script_from_a_function_a_script_called) {
  spfx_registry *registry = nested_registry();
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  nested.r = &r;
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("role", 0), NUMBER_FIELD("hp", 0)}},
                 nested_source, NULL));
  spfx_entity caller = rig_spawn(&r, "Caller", 1);
  nested.other = rig_spawn(&r, "Other", 1);
  rig_set_number(&r, caller, 1, "role", 1);
  rig_tick(&r, 1);
  // The failure inside is told, and stops neither the function nor the script that called it.
  CHECK_INT(rig_reports(&r, "script.error"), 1);
  CHECK_INT(rig_find(&r, "script.error")->line, 7);
  CHECK_INT((int64_t)rig_find(&r, "script.error")->entity.id, (int64_t)nested.other.id);
  CHECK_INT(rig_reports(&r, "script.print"), 2);
  CHECK_NEAR(rig_number(&r, nested.other, 1, "hp"), 2, 0);
  rig_tick(&r, 1); // Now from a sequence as well.
  CHECK_INT(rig_reports(&r, "script.print"), 2 + 4);
  CHECK_NEAR(rig_number(&r, nested.other, 1, "hp"), 6, 0);
  rig_close(&r);
  spfx_registry_destroy(registry);
}

TEST(call_of_what_must_wait_for_the_tick_to_end) {
  spfx_registry *registry = nested_registry();
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  nested.r = &r;
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("role", 2), NUMBER_FIELD("hp", 0)}},
                 nested_source, NULL));
  rig_spawn(&r, "A", 1);
  rig_tick(&r, 1);
  CHECK_INT(rig_reports(&r, "script.busy"), 5);
  CHECK_INT(rig_reports(&r, "script.print"), 1);
  rig_close(&r);
  spfx_registry_destroy(registry);
}

TEST(call_in_a_circle_ends) {
  spfx_registry *registry = nested_registry();
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  nested.r = &r;
  nested.depth = 0;
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("role", 0), NUMBER_FIELD("hp", 0)}},
                 nested_source, NULL));
  nested.other = rig_spawn(&r, "A", 1);
  spfx_script_call(r.scripts, nested.other, (spfx_id){1}, "again", NULL, 0, NULL);
  CHECK(nested.depth > 3 && nested.depth < 1000);
  CHECK(r.count > 0 && r.diags[0].severity == SPFX_ERROR);
  r.count = 0;
  rig_tick(&r, 1);
  CHECK_QUIET(&r);
  rig_close(&r);
  spfx_registry_destroy(registry);
}
