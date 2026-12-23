// New versions of running scripts: the table in docs/modules/scripting.md, section 8, row by row.
#include "script_run/rig.h"

// ---- What a file declares ----

TEST(load_state_and_need_wherever_the_table_is_kept) {
#define DECLARED "spfx.fields({ hits = spfx.state(0), sprite = spfx.need.sprite })"
  static const char *const files[] = {"local fields = " DECLARED " local T = { fields = fields }",
                                      "local fields = " DECLARED " local T = {}",
                                      "local T = {} local _ = " DECLARED " T.fields = 5"};
  for (int i = 0; i < BAS_COUNT(files); i++) {
    rig r;
    rig_open(&r);
    char source[1024];
    snprintf(
        source, sizeof(source),
        "%s function T.tick(self) self.hits += 1 self.sprite.layer = self.hits print(self.hits) end return T",
        files[i]);
    CHECK(rig_load(&r, (payload_desc){.id = 1, .needs = {"sprite"}}, source, NULL));
    spfx_entity e = rig_spawn(&r, "A", 1);
    rig_tick(&r, 2);
    CHECK_PRINTED(&r, "1 2");
    const spfx_sprite *sprite = spfx_get(r.world, e, spfx_type_named(r.world, "sprite"));
    CHECK(sprite && sprite->layer == 2);
    rig_close(&r);
  }
}

// ---- Scripts stopped by a limit ----

TEST(reload_runs_a_start_again_that_was_stopped) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.step_limit = 10000, .time_limit_ms = 20000});
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("loops", 0), NUMBER_FIELD("hp", 1)}};
  CHECK(rig_load(&r, desc,
                 "local T = {} function T.start(self) print('start', self.entity) self.hp += 1\n"
                 " self:run(function() while true do wait() print('old') end end)\n"
                 " while self.loops == 1 do end end return T",
                 NULL));
  spfx_entity all[3];
  for (int i = 0; i < 3; i++) all[i] = rig_spawn(&r, (const char *[]){"A", "B", "C"}[i], 1);
  rig_set_number(&r, all[1], 1, "loops", 1);
  rig_tick(&r, 1);
  CHECK_INT(rig_reports(&r, "script.too-long"), 1);
  r.count = 0;
  rig_tick(&r, 3);
  CHECK_QUIET(&r); // Stopped for all of them, and C has not begun.
  static const char fixed[] = "local T = {} function T.start(self) print('again', self.entity) end return T";
  CHECK(rig_load(&r, desc, fixed, NULL));
  CHECK_INT(rig_reports(&r, "script.start-not-run"), 1);
  CHECK(strstr(rig_find(&r, "script.start-not-run")->message, "1 object") != NULL); // A alone.
  r.count = 0;
  rig_tick(&r, 1);
  // B again, with its values but without the sequence its first try had begun. A's goes on.
  CHECK_PRINTED(&r, "again B again C old");
  CHECK_NEAR(rig_number(&r, all[1], 1, "hp"), 2, 0);
  CHECK(rig_load(&r, desc, fixed, NULL));
  r.count = 0;
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "old"); // Only once.
  rig_close(&r);
}

TEST(resume_runs_a_start_again_that_was_stopped) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.step_limit = 10000, .time_limit_ms = 20000});
  CHECK(rig_load(
      &r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("loops", 1)}},
      "local T = {} function T.start(self) wait() while self.loops == 1 do end print('ready') end return T",
      NULL));
  spfx_entity e = rig_spawn(&r, "A", 1);
  rig_tick(&r, 2);
  CHECK_INT(rig_reports(&r, "script.too-long"), 1);
  r.count = 0;
  rig_set_number(&r, e, 1, "loops", 0);
  spfx_scripts_resume(r.scripts, (spfx_id){1});
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "ready");
  rig_close(&r);
}

// ---- The table, row by row ----

static bool swap(rig *r, payload_desc desc, const char *body, spfx_script_report *report) {
  char source[4096];
  snprintf(source, sizeof(source), "local T = {} %s return T", body);
  return rig_load(r, desc, source, report);
}

// A script called test on one entity called A that has run one tick.
static spfx_entity open_old(rig *r, payload_desc desc, const char *body) {
  rig_open(r);
  CHECK(swap(r, desc, body, NULL));
  spfx_entity e = rig_spawn(r, "A", desc.id);
  rig_tick(r, 1);
  return e;
}

TEST(reload_functions_take_effect_at_once) {
  rig r;
  spfx_entity e = open_old(&r, (payload_desc){.id = 1}, "function T.tick(self) print('old') end");
  spfx_script_report report;
  CHECK(swap(&r, (payload_desc){.id = 1},
             "local function text() return 'new' end function T.tick(self) print(text()) end "
             "function T.frame(self) print('frame') end function T.more(self) return 7 end",
             &report));
  rig_tick(&r, 1);
  rig_frame(&r);
  CHECK_PRINTED(&r, "old new frame");
  spfx_script_value v;
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "more", NULL, 0, &v) && v.as.number == 7);
  CHECK(report.ok && report.modules == 1 && report.instances == 1);
  CHECK(!report.fields_added && !report.fields_removed && !report.fields_reset && !report.defaults_applied);
  // A function that is gone is not called any more.
  CHECK(swap(&r, (payload_desc){.id = 1}, "", NULL));
  rig_tick(&r, 1);
  rig_frame(&r);
  CHECK_PRINTED(&r, "");
  rig_close(&r);
}

TEST(reload_fields_added_and_removed) {
  rig r;
  spfx_entity e =
      open_old(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("hp", 3), NUMBER_FIELD("old", 1)}},
               "function T.tick(self) self.hp = 2 end");
  spfx_script_report report;
  CHECK(swap(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("extra", 8), NUMBER_FIELD("hp", 3)}},
             "function T.tick(self) print(self.hp, self.extra) end", &report));
  CHECK(report.fields_added == 1 && report.fields_removed == 1);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].code, "script.field-removed");
  CHECK(strstr(r.diags[0].message, "`old`") != NULL && strstr(r.diags[0].hint, "spfx.was") != NULL);
  r.count = 0;
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "2 8");
  CHECK_NEAR(rig_number(&r, e, 1, "old"), -12345, 0);
  rig_close(&r);
}

TEST(reload_default_reaches_whoever_did_not_change_it) {
  rig r;
  payload_desc desc = {
      .id = 1,
      .fields = {NUMBER_FIELD("speed", 5),
                 {.name = "mood", .kind = SPFX_KIND_ENUM, .choices = {"calm", "wild"}},
                 {.name = "title", .kind = SPFX_KIND_STRING, .capacity = 32, .text = "one"}}};
  spfx_entity a = open_old(&r, desc, "");
  spfx_entity b = rig_spawn(&r, "B", 1), back = rig_spawn(&r, "Back", 1);
  rig_set_number(&r, b, 1, "speed", 9);
  rig_set_number(&r, back, 1, "speed", 1);
  rig_set_number(&r, back, 1, "speed", 5); // Changed back: it follows too.
  desc.fields[0].number[0] = 6;
  desc.fields[1].choices[0] = "wild"; // The other way round: the names count, not the places.
  desc.fields[1].choices[1] = "calm";
  desc.fields[2].text = "two";
  spfx_script_report report;
  CHECK(swap(&r, desc, "", &report));
  CHECK_NEAR(rig_number(&r, a, 1, "speed"), 6, 0);
  CHECK_NEAR(rig_number(&r, b, 1, "speed"), 9, 0);
  CHECK_NEAR(rig_number(&r, back, 1, "speed"), 6, 0);
  spfx_script_value v;
  CHECK(spfx_script_get(r.scripts, b, (spfx_id){1}, "title", &v) && v.as.string.len == 3);
  CHECK(!memcmp(v.as.string.ptr, "two", 3));
  CHECK(spfx_script_get(r.scripts, b, (spfx_id){1}, "mood", &v) && v.as.string.len == 4);
  CHECK(!memcmp(v.as.string.ptr, "wild", 4));
  CHECK_INT(report.defaults_applied, 2 + 3 + 3); // speed, mood, title
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(reload_renamed_field) {
  for (int was = 0; was < 2; was++) {
    rig r;
    spfx_entity e = open_old(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("speed", 5)}},
                             "function T.start(self) self.speed = 7 end");
    payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("pace", 5)}};
    if (was) desc.fields[0].was = "speed";
    spfx_script_report report;
    CHECK(swap(&r, desc, "", &report));
    CHECK_NEAR(rig_number(&r, e, 1, "pace"), was ? 7 : 5, 0);
    CHECK_INT(report.fields_removed, !was);
    CHECK_INT(report.fields_added, !was);
    CHECK_INT(rig_reports(&r, "script.field-removed"), !was);
    rig_close(&r);
  }
}

TEST(reload_retyped_field) {
  rig r;
  payload_desc desc = {.id = 1,
                       .fields = {NUMBER_FIELD("speed", 5), {.name = "lives", .kind = SPFX_KIND_BOOL}}};
  spfx_entity e = open_old(&r, desc, "function T.start(self) self.speed = 7 self.lives = true end");
  spfx_entity other = rig_spawn(&r, "Other", 1);
  desc.fields[0] = (payload_field){.name = "speed", .kind = SPFX_KIND_VEC3, .number = {1, 2, 3}};
  desc.fields[1] = (payload_field)NUMBER_FIELD("lives", 3); // Yes is 1.
  spfx_script_report report;
  CHECK(swap(&r, desc, "", &report));
  spfx_script_value v;
  CHECK(spfx_script_get(r.scripts, e, (spfx_id){1}, "speed", &v) && v.kind == SPFX_KIND_VEC3);
  CHECK(v.as.vector.x == 1 && v.as.vector.y == 2 && v.as.vector.z == 3);
  CHECK(spfx_script_get(r.scripts, other, (spfx_id){1}, "speed", &v) && v.as.vector.y == 2);
  CHECK_NEAR(rig_number(&r, e, 1, "lives"), 1, 0);
  CHECK(report.fields_reset >= 1);
  CHECK(rig_reports(&r, "convert.value") >= 1);
  CHECK(strstr(rig_find(&r, "convert.value")->message, "\"A\"") != NULL);
  rig_close(&r);
}

TEST(reload_need_added) {
  rig r;
  spfx_entity e = open_old(&r, (payload_desc){.id = 1}, "");
  spfx_entity new = rig_spawn(&r, "New", 1);
  spfx_type sprite = spfx_type_named(r.world, "sprite");
  CHECK(!spfx_has(r.world, e, sprite));
  CHECK(swap(
      &r, (payload_desc){.id = 1, .needs = {"sprite"}},
      "local f = spfx.fields({sprite = spfx.need.sprite}) function T.tick(self) self.sprite.layer = 2 end",
      NULL));
  CHECK(spfx_has(r.world, e, sprite));
  rig_tick(&r, 1);
  CHECK(spfx_has(r.world, new, sprite));
  CHECK_INT(((const spfx_sprite *)spfx_get(r.world, e, sprite))->layer, 2);
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(reload_start_is_not_run_again) {
  rig r;
  spfx_entity e = open_old(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("hp", 1)}},
                           "function T.start(self) print('old') self.hp = 4 end");
  static const char edited[] = "local f = spfx.fields({list = spfx.state({1})}) function T.start(self) "
                               "print('new', self.hp, #self.list) table.insert(self.list, 2) end";
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("hp", 1)}};
  CHECK(swap(&r, desc, edited, NULL));
  rig_tick(&r, 1);
  CHECK_INT(r.count, 2);
  CHECK_STR(r.diags[1].code, "script.start-not-run");
  r.count = 0;
  // Restart does it, and keeps values and state.
  CHECK_INT(spfx_scripts_restart(r.scripts, (spfx_id){1}), 1);
  rig_tick(&r, 1);
  CHECK_INT(spfx_scripts_restart(r.scripts, (spfx_id){1}), 1);
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "new 4 1 new 4 2");
  CHECK_NEAR(rig_number(&r, e, 1, "hp"), 4, 0);
  CHECK_INT(spfx_scripts_restart(r.scripts, (spfx_id){9}), 0);
  rig_close(&r);
}

TEST(reload_running_sequences_keep_the_old_code) {
  rig r;
  spfx_entity e =
      open_old(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("go", 1)}},
               "function T.start(self) self:run(function() while self.go == 1 do wait() print('old') end "
               "end) end function T.begin(self) end");
  static const char newer[] =
      "function T.begin(self) self:run(function() while self.go == 1 do wait() print('new') "
      "end end) end";
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("extra", 0), NUMBER_FIELD("go", 1)}}; // Moves `go`.
  spfx_script_report report;
  CHECK(swap(&r, desc, newer, &report));
  CHECK_INT(report.sequences_on_old_code, 1);
  CHECK_INT(rig_reports(&r, "script.old-sequences"), 1);
  r.count = 0;
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "begin", NULL, 0, NULL));
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "old new old new");
  scr_module *module = scr_module_find(r.scripts, (spfx_id){1});
  CHECK(module->code->next != NULL);
  rig_set_number(&r, e, 1, "go", 0);
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "old new");
  CHECK(module->code->next == NULL); // Nobody needs the old version any more.
  // Restart ends those on old code.
  rig_set_number(&r, e, 1, "go", 1);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "begin", NULL, 0, NULL));
  CHECK(swap(&r, desc, "", &report));
  CHECK_INT(report.sequences_on_old_code, 1);
  r.count = 0;
  CHECK_INT(spfx_scripts_restart(r.scripts, (spfx_id){1}), 1);
  rig_tick(&r, 3);
  CHECK_PRINTED(&r, "");
  CHECK(module->code->next == NULL);
  rig_close(&r);
}

TEST(reload_module_locals_are_reset_and_named) {
  rig r;
  open_old(
      &r, (payload_desc){.id = 1},
      "local best, seen, fixed = 0, {}, 5 function T.tick(self) best += fixed seen[self.entity] = true end");
  static const char newer[] = "local best, seen = 0, {} function T.tick(self) print(best, next(seen)) end";
  CHECK(swap(&r, (payload_desc){.id = 1}, newer, NULL));
  CHECK_INT(r.count, 1);
  const rig_diag *d = rig_find(&r, "script.locals-reset");
  CHECK(strstr(d->message, "`best`") && strstr(d->message, "`seen`") && !strstr(d->message, "`fixed`"));
  CHECK_INT(d->severity, SPFX_WARNING);
  r.count = 0;
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "0 nil");
  CHECK(swap(&r, (payload_desc){.id = 1}, newer, NULL));
  CHECK_QUIET(&r); // Only read: nothing was lost.
  rig_close(&r);
}

TEST(reload_keeps_state) {
  rig r;
  open_old(&r, (payload_desc){.id = 1},
           "local f = spfx.fields({a = spfx.state({}), b = spfx.state(1), gone = spfx.state(0)}) "
           "function T.start(self) self.a[self.entity] = 'kept' self.b = 2 end");
  CHECK(swap(&r, (payload_desc){.id = 1},
             "local f = spfx.fields({c = spfx.state('new'), b = spfx.state(1), a = spfx.state({})}) "
             "function T.tick(self) print(self.a[self.entity], self.b, self.c) end",
             NULL));
  CHECK_QUIET(&r);
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "kept 2 new");
  rig_close(&r);
}

// ---- Failures ----

static spfx_bytes cook(const rig *r) {
  return spfx_cook(r->world, (spfx_entity){0}, (spfx_id){0}, (spfx_allocator){0});
}

TEST(reload_that_fails_changes_nothing) {
  static const struct {
    const char *source, *code;
    int line;
  } bad[] = {
      {"local T = {} function T.tick(self return T", "script.damaged", 0},
      {"local T = {}\nerror('at the top') return T", "script.error", 2},
      {"local T = {}\nlocal n = nil + 1 return T", "script.arithmetic", 2},
      {"while true do end", "script.too-long", 1},
      {"local T = {} T.tick = 5 return T", "script.bad-file", 0},
      {"return 5", "script.bad-file", 0},
      {"local T = {} T.a = spfx.fields({}) T.b = spfx.fields({}) return T", "script.bad-file", 1},
      {"local T = {} local f = spfx.fields({x = spfx.need.nothing_like_it}) return T",
       "script.unknown-component", 0},
      {"local T = {} wait() return T", "script.not-at-load", 1},
      {"local T = {} print(count('sprite')) return T", "script.not-at-load", 1},
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    rig r;
    rig_open_with(&r, NULL, (spfx_scripts_desc){.step_limit = 10000, .time_limit_ms = 20000});
    static const char works[] =
        "local f = spfx.fields({n = spfx.state(0)}) local all = 0 function T.start(self) "
        "self:run(function() while true do wait() print('w') end end) end "
        "function T.tick(self) self.n += 1 all += 1 self.hp += 1 print(self.n, all, self.hp) end";
    payload_desc one = {.id = 1, .fields = {NUMBER_FIELD("hp", 3)}},
                 two = {.id = 2, .path = "scripts/two.luau"};
    CHECK(swap(&r, one, works, NULL));
    CHECK(swap(&r, two, "function T.tick(self) print('two') end", NULL));
    spfx_entity a = rig_spawn(&r, "A", 1);
    rig_spawn(&r, "B", 2);
    rig_tick(&r, 2);
    r.count = 0;
    spfx_bytes before = cook(&r);
    // The first of the two is good, with another field and another default; the second is not.
    payload_desc better = {
        .id = 1, .fields = {NUMBER_FIELD("mana", 1), NUMBER_FIELD("hp", 9)}, .needs = {"sprite"}};
    spfx_bytes both[2] = {rig_build(better, "local T = {} function T.tick(self) print('no') end return T"),
                          rig_build(two, bad[i].source)};
    spfx_script_report report = {.ok = true, .modules = 7};
    CHECK(!spfx_scripts_load(r.scripts, both, 2, &report));
    CHECK(!report.ok && !report.modules);
    if (strcmp(r.diags[0].code, bad[i].code) != 0 || r.diags[0].severity != SPFX_ERROR ||
        (bad[i].line && r.diags[0].line != bad[i].line) || strcmp(r.diags[0].path, "scripts/two.luau") != 0) {
      test_fail(__FILE__, __LINE__, "reported in another way: %s", bad[i].source);
      rig_dump(&r);
    }
    spfx_bytes after = cook(&r);
    CHECK(before.len && before.len == after.len && !memcmp(before.ptr, after.ptr, before.len));
    CHECK_INT(spfx_registry_type(spfx_world_registry(r.world), spfx_scripts_type(r.scripts, (spfx_id){1}))
                  ->field_count,
              4); // Three of every script, and hp.
    CHECK(!spfx_has(r.world, a, spfx_type_named(r.world, "sprite")));
    r.count = 0;
    rig_tick(&r, 1);
    CHECK_PRINTED(&r, "w 3 3 6 two");
    spfx_cooked_free((spfx_allocator){0}, before);
    spfx_cooked_free((spfx_allocator){0}, after);
    free((void *)both[0].ptr);
    free((void *)both[1].ptr);
    rig_close(&r);
  }
}

TEST(load_refuses_the_same_script_twice) {
  rig r;
  rig_open(&r);
  spfx_bytes one = rig_build((payload_desc){.id = 1}, "return {}");
  spfx_bytes both[2] = {one, one};
  CHECK(!spfx_scripts_load(r.scripts, both, 2, NULL));
  CHECK_STR(r.diags[0].code, "script.twice");
  CHECK_INT(spfx_scripts_type(r.scripts, (spfx_id){1}), 0);
  r.count = 0;
  CHECK(spfx_scripts_load(r.scripts, NULL, 0, NULL));
  CHECK(!spfx_scripts_load(r.scripts, &(spfx_bytes){one.ptr, one.len / 2}, 1, NULL));
  CHECK_INT(r.count, 1);
  free((void *)one.ptr);
  rig_close(&r);
}

TEST(reload_in_one_world_reaches_another_with_the_same_types) {
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  rig a, b;
  rig_open_with(&a, registry, (spfx_scripts_desc){0});
  rig_open_with(&b, registry, (spfx_scripts_desc){0});
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("hp", 3)}};
  static const char counts[] = "function T.tick(self) self.hp += 1 print(self.hp) end";
  CHECK(swap(&a, desc, counts, NULL) && swap(&b, desc, counts, NULL));
  rig_spawn(&a, "A", 1);
  spfx_entity e = rig_spawn(&b, "B", 1);
  rig_tick(&a, 1);
  rig_tick(&b, 1);
  // `hp` moves behind another field in the memory both share.
  payload_desc moved = {.id = 1, .fields = {{.name = "size", .kind = SPFX_KIND_VEC3}, NUMBER_FIELD("hp", 3)}};
  CHECK(swap(&a, moved, counts, NULL));
  CHECK_NEAR(rig_number(&b, e, 1, "hp"), 4, 0);
  rig_tick(&a, 1);
  rig_tick(&b, 1);
  CHECK_PRINTED(&a, "4 5");
  CHECK_PRINTED(&b, "4 5");
  rig_close(&a);
  rig_close(&b);
  spfx_registry_destroy(registry);
}

// ---- What a project's C module changes ----

static void call_first(spfx_world *world, const void *args, void *result) {
  (void)world;
  (void)args;
  memcpy(result, &(double){1}, sizeof(double));
}

static spfx_entity open_with_engine(rig *r) {
  CHECK(rig_load(r, (payload_desc){.id = 1, .needs = {"engine"}},
                 "local f = spfx.fields({engine = spfx.need.engine}) local T = {} function T.tick(self)\n"
                 " self.engine.power += 2 local ok, extra = pcall(function() return self.engine.extra end)\n"
                 " print(self.engine.power, if ok then extra else nil, self.entity:has('late'), first and "
                 "first()) end return T",
                 NULL));
  return rig_spawn(r, "A", 1);
}

TEST(registry_changes_while_scripts_are_loaded) {
  static const spfx_field_info power = {.name = "power", .kind = SPFX_KIND_F32, .size = 4, .count = 1};
  static const spfx_field_info both[] = {
      {.name = "extra", .kind = SPFX_KIND_F32, .size = 4, .count = 1},
      {.name = "power", .kind = SPFX_KIND_F32, .offset = 4, .size = 4, .count = 1}};
  static const spfx_type_info before = {
      .name = "engine", .version = 1, .size = 4, .align = 4, .field_count = 1, .fields = &power};
  static const spfx_type_info after = {
      .name = "engine", .version = 1, .size = 8, .align = 4, .field_count = 2, .fields = both};
  static const spfx_type_info late = {
      .name = "late", .version = 1, .size = 4, .align = 4, .field_count = 1, .fields = &power};
  static const spfx_function_info function = {.name = "first", .result = SPFX_KIND_F64, .call = call_first};
  rig r;
  rig_open(&r);
  spfx_registry *registry = spfx_world_registry(r.world);
  CHECK(spfx_registry_add(registry, &(spfx_schema){.types = &before, .type_count = 1}));
  spfx_entity e = open_with_engine(&r);
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "2 nil false nil 4 nil false nil");
  // The field moves, and there are a new component and a new function.
  const spfx_type_info types[] = {after, late};
  CHECK(spfx_registry_add(
      registry,
      &(spfx_schema){.types = types, .type_count = 2, .functions = &function, .function_count = 1}));
  spfx_add(r.world, e, spfx_type_named(r.world, "late"), NULL);
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "6 0 true 1");
  rig_close(&r);
}
