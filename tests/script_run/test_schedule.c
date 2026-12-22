// Ticks and frames: what runs, in what order, for which entities, and what one failure means for the rest.
#include "script_run/rig.h"

TEST(schedule_start_runs_once_before_tick) {
  rig r;
  rig_open(&r);
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("started_at", -1), NUMBER_FIELD("ticks", 0)}};
  CHECK(rig_load(&r, desc,
                 "local T = {}\n"
                 "function T.start(self) self.started_at = self.ticks; self.entity.x = 10 end\n"
                 "function T.tick(self, dt) self.ticks += 1; self.entity.x += dt * 60 end\n"
                 "return T\n",
                 NULL));
  spfx_entity e = rig_spawn(&r, "Coin", 1);
  rig_tick(&r, 3);
  CHECK_NEAR(rig_number(&r, e, 1, "started_at"), 0, 0);
  CHECK_NEAR(rig_number(&r, e, 1, "ticks"), 3, 0);
  CHECK_NEAR(spfx_transform_get(r.world, e)->position.x, 13, 1e-5);
  CHECK_QUIET(&r);
  rig_close(&r);
}

static const char talker[] =
    "local T = {fields = spfx.fields { notes = spfx.state({}) }}\n"
    "function T.start(self) print('start', self.entity, #self.notes) end\n"
    "function T.tick(self) table.insert(self.notes, 1) print('tick', self.entity) end\n"
    "return T";

TEST(schedule_removed_and_added_again_starts_anew) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("hp", 3)}}, talker, NULL));
  spfx_entity e = rig_spawn(&r, "A", 1);
  spfx_type type = spfx_scripts_type(r.scripts, (spfx_id){1});
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "start A 0 tick A tick A");
  rig_set_number(&r, e, 1, "hp", 1);
  // At once, so that the world uses the same row again.
  spfx_remove(r.world, e, type);
  CHECK(spfx_add(r.world, e, type, NULL) != NULL);
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "start A 0 tick A");
  CHECK_NEAR(rig_number(&r, e, 1, "hp"), 3, 0);
  // With ticks in between.
  spfx_remove(r.world, e, type);
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "");
  CHECK(spfx_add(r.world, e, type, NULL) != NULL);
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "start A 0 tick A");
  rig_close(&r);
}

TEST(schedule_needs_are_added_before_start) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1, .needs = {"sprite"}},
                 "local T = {fields = spfx.fields { sprite = spfx.need.sprite }}\n"
                 "function T.start(self) self.sprite.layer = 4 end return T",
                 NULL));
  spfx_entity plain = rig_spawn(&r, "Plain", 1);
  spfx_entity has = rig_spawn(&r, "Has", 0);
  spfx_type sprite = spfx_type_named(r.world, "sprite");
  ((spfx_sprite *)spfx_add(r.world, has, sprite, NULL))->order = 7;
  spfx_add(r.world, has, spfx_scripts_type(r.scripts, (spfx_id){1}), NULL);
  CHECK(!spfx_has(r.world, plain, sprite));
  rig_tick(&r, 1);
  const spfx_sprite *added = spfx_get(r.world, plain, sprite), *kept = spfx_get(r.world, has, sprite);
  CHECK(added && added->layer == 4);
  CHECK(kept && kept->layer == 4 && kept->order == 7);
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(schedule_order_is_sheets_then_number_then_id) {
  rig r;
  rig_open(&r);
  static const char named[] = "local T = {} function T.start(self) print('s' .. self.entity.name) end\n"
                              "function T.tick(self) print(self.entity.name) end return T";
  // Loaded in a mixed order. The entity's name says which script it has.
  CHECK(rig_load(&r, (payload_desc){.id = 9, .order = 0, .path = "scripts/i.luau"}, named, NULL));
  CHECK(rig_load(&r, (payload_desc){.id = 2, .order = 5, .path = "scripts/b.luau"}, named, NULL));
  CHECK(rig_load(&r, (payload_desc){.id = 3, .order = -1, .path = "scripts/c.luau"}, named, NULL));
  CHECK(rig_load(&r, (payload_desc){.id = 4, .order = 0, .path = "scripts/d.luau"}, named, NULL));
  CHECK(rig_load(&r, (payload_desc){.id = 8, .order = 6, .sheet = true, .path = "scripts/h.luau"}, named,
                 NULL));
  static const int ids[] = {2, 3, 4, 8, 9};
  for (int i = 0; i < BAS_COUNT(ids); i++) {
    char name[8];
    snprintf(name, sizeof(name), "%d", ids[i]);
    rig_spawn(&r, name, (uint64_t)ids[i]);
  }
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "s8 s3 s4 s9 s2 8 3 4 9 2");
  rig_close(&r);
}

TEST(schedule_failure_leaves_the_others_running) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("ticks", 0), NUMBER_FIELD("bad", 0)}},
                 "local T = {}\nfunction T.tick(self)\n self.ticks += 1\n"
                 " if self.bad == 1 then error('broken') end\n self.ticks += 10\nend return T",
                 NULL));
  spfx_entity all[5];
  for (int i = 0; i < 5; i++) all[i] = rig_spawn(&r, i == 2 ? "Broken" : "Fine", 1);
  rig_set_number(&r, all[2], 1, "bad", 1);
  rig_tick(&r, 1);
  for (int i = 0; i < 5; i++) CHECK_NEAR(rig_number(&r, all[i], 1, "ticks"), i == 2 ? 1 : 11, 0);
  CHECK_INT(r.count, 1);
  CHECK_INT((int64_t)r.diags[0].entity.id, (int64_t)all[2].id);
  CHECK_INT(r.diags[0].line, 4);
  // It is not switched off: what was wrong may be over.
  rig_set_number(&r, all[2], 1, "bad", 0);
  rig_tick(&r, 1);
  CHECK_NEAR(rig_number(&r, all[2], 1, "ticks"), 12, 0);
  rig_close(&r);
}

// The second of five acts on `victim` in its tick.
static void act_in_batch(const char *action, int victim, const char *expected, const char *later, int line) {
  rig r;
  rig_open(&r);
  payload_desc desc = {.id = 1,
                       .fields = {{.name = "victim", .kind = SPFX_KIND_ENTITY},
                                  {.name = "script", .kind = SPFX_KIND_STRING, .capacity = 64}}};
  char source[1024];
  snprintf(source, sizeof(source),
           "local T = {}\nfunction T.start(self) self:run(function() while true do wait() print('w' .. "
           "self.entity.name) end end) end\n"
           "function T.tick(self) local v = self.victim self.victim = nil print(self.entity.name)\n"
           " if v then %s end end return T",
           action);
  CHECK(rig_load(&r, desc, source, NULL));
  spfx_entity all[5];
  for (int i = 0; i < 5; i++) all[i] = rig_spawn(&r, (const char *[]){"A", "B", "C", "D", "E"}[i], 1);
  rig_tick(&r, 1);
  r.count = 0;
  const char *type =
      spfx_registry_type(spfx_world_registry(r.world), spfx_scripts_type(r.scripts, (spfx_id){1}))->name;
  spfx_script_value name = {.kind = SPFX_KIND_STRING, .as.string = {type, (uint32_t)strlen(type)}};
  CHECK(spfx_script_set(r.scripts, all[1], (spfx_id){1}, "script", &name));
  rig_set_entity(&r, all[1], 1, "victim", all[victim]);
  rig_tick(&r, 1);
  const char *text = rig_printed(&r, __FILE__, line);
  if (strcmp(text, expected) != 0) test_fail(__FILE__, line, "this tick: %s\nexpected:  %s", text, expected);
  rig_tick(&r, 1);
  text = rig_printed(&r, __FILE__, line);
  if (strcmp(text, later) != 0) test_fail(__FILE__, line, "next tick: %s\nexpected:  %s", text, later);
  rig_close(&r);
}
#define ACT(action, victim, expected, later) act_in_batch((action), (victim), (expected), (later), __LINE__)

TEST(schedule_changes_in_the_middle_of_a_batch) {
  static const char waits[] = "wA wB wC wD wE ";
  char all[64];
  snprintf(all, sizeof(all), "%sA B D E", waits);
  // Whoever is gone or off does not run any more, in this very tick. Between ticks the world moves the last
  // row into the gap, so that the order changes.
  ACT("v:despawn()", 2, all, "wA wB wD wE A B E D");
  ACT("v:remove(self.script)", 2, all, "wA wB wD wE A B E D");
  ACT("v.active = false", 2, all, "wA wB wD wE A B D E");
  // One that already ran, and itself.
  snprintf(all, sizeof(all), "%sA B C D E", waits);
  ACT("v:despawn()", 0, all, "wB wC wD wE E B C D");
  ACT("v:despawn()", 1, all, "wA wC wD wE A E C D");
  ACT("v:remove(self.script)", 1, all, "wA wC wD wE A E C D");
  ACT("v.active = false", 1, all, "wA wC wD wE A C D E");
  // Off and on again within the tick changes nothing.
  ACT("v.active = false v.active = true", 2, all, "wA wB wC wD wE A B C D E");
}

TEST(schedule_many_failures_are_cut_short) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("tried", 0)}},
                 "local T = {} function T.tick(self) self.tried = 1 error('all') end return T", NULL));
  spfx_entity all[150];
  for (int i = 0; i < 150; i++) all[i] = rig_spawn(&r, "Unit", 1);
  rig_tick(&r, 1);
  int tried = 0;
  for (int i = 0; i < 150; i++) tried += rig_number(&r, all[i], 1, "tried") == 1;
  CHECK_INT(tried, 100);
  CHECK_INT(rig_reports(&r, "script.many-failures"), 1);
  CHECK_INT(r.count, 2); // The error itself is told once.
  rig_close(&r);
}

TEST(schedule_disabled_and_inactive_stand_still) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(
      &r, (payload_desc){.id = 1},
      "local T = {} function T.start(self) print('start') self:run(function() wait(3 / 60) print('up') "
      "end) end function T.tick(self) print('t') end return T",
      NULL));
  spfx_entity parent = rig_spawn(&r, "Parent", 0);
  spfx_entity e = rig_spawn(&r, "Child", 1);
  CHECK(spfx_set_parent(r.world, e, parent));
  rig_row(&r, e, 1)->disabled = true;
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, ""); // It has not even started.
  rig_row(&r, e, 1)->disabled = false;
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "start t t");
  rig_row(&r, e, 1)->disabled = true;
  rig_tick(&r, 5);
  CHECK_PRINTED(&r, "");
  rig_row(&r, e, 1)->disabled = false;
  spfx_set_active(r.world, parent, false);
  rig_tick(&r, 5);
  CHECK_PRINTED(&r, "");
  spfx_set_active(r.world, parent, true);
  rig_tick(&r, 3); // The wait goes on where it stood: two of its three ticks were left.
  CHECK_PRINTED(&r, "t up t t");
  rig_close(&r);
}

static void call_shove(spfx_world *world, const void *args, void *result) {
  (void)result;
  spfx_entity entity;
  memcpy(&entity, args, sizeof(entity));
  spfx_transform_edit(world, entity)->position.x += 1;
}

static void call_double(spfx_world *world, const void *args, void *result) {
  (void)world;
  double number;
  memcpy(&number, args, sizeof(number));
  number *= 2;
  memcpy(result, &number, sizeof(number));
}

// An action, and a function that only answers.
static spfx_registry *acting_registry(void) {
  static const spfx_field_info entity = {.name = "entity", .kind = SPFX_KIND_ENTITY, .size = 8, .count = 1};
  static const spfx_field_info number = {.name = "number", .kind = SPFX_KIND_F64, .size = 8, .count = 1};
  static const spfx_function_info functions[] = {
      {.name = "shove", .size = 8, .param_count = 1, .params = &entity, .call = call_shove},
      {.name = "double",
       .size = 8,
       .param_count = 1,
       .params = &number,
       .result = SPFX_KIND_F64,
       .call = call_double}};
  static const spfx_schema schema = {.functions = functions, .function_count = 2};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  CHECK(spfx_registry_add(registry, &schema));
  return registry;
}

TEST(schedule_frame_only_changes_looks) {
  // What changes the game is refused, and has done nothing.
  static const struct {
    const char *action, *code, *name;
  } refused[] = {{"e:despawn()", "script.not-in-frame", "`despawn`"},
                 {"e:teleport(vector.create(9, 0, 0))", "script.not-in-frame", "`teleport`"},
                 {"e:add('hit')", "script.not-in-frame", "`add`"},
                 {"e:remove('sprite')", "script.not-in-frame", "`remove`"},
                 {"e.active = false", "script.not-in-frame", "`active`"},
                 {"e:shove()", "script.not-in-frame", "`shove`"},
                 {"local shove = e.shove shove(e)", "script.not-in-frame", "`shove`"},
                 {"self:run(function() end)", "script.not-in-frame", "`self:run`"},
                 {"self:run_once('a', function() end)", "script.not-in-frame", "`self:run_once`"},
                 {"wait()", "script.wait", "`wait`"},
                 {"wait_until(function() return true end)", "script.wait", "`wait_until`"}};
  spfx_registry *registry = acting_registry();
  for (int i = 0; i < BAS_COUNT(refused); i++) {
    rig r;
    rig_open_with(&r, registry, (spfx_scripts_desc){0});
    char source[512];
    snprintf(source, sizeof(source),
             "local T = {} function T.start(self) self.entity:add('sprite') end function T.frame(self)\n"
             " local e = self.entity %s end return T",
             refused[i].action);
    CHECK(rig_load(&r, (payload_desc){.id = 1}, source, NULL));
    spfx_entity e = rig_spawn(&r, "A", 1);
    rig_tick(&r, 1);
    CHECK_QUIET(&r);
    rig_frame(&r);
    if (r.count != 1 || strcmp(r.diags[0].code, refused[i].code) != 0 ||
        !strstr(r.diags[0].message, refused[i].name)) {
      test_fail(__FILE__, __LINE__, "not refused as expected: %s", refused[i].action);
      rig_dump(&r);
    }
    CHECK(spfx_alive(r.world, e) && spfx_active(r.world, e));
    CHECK(spfx_has(r.world, e, spfx_type_named(r.world, "sprite")));
    CHECK(!spfx_has(r.world, e, spfx_type_named(r.world, "hit")));
    CHECK_NEAR(spfx_transform_get(r.world, e)->position.x, 0, 0);
    rig_close(&r);
  }

  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  CHECK(rig_load(&r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("shown", 0)}, .needs = {"sprite"}},
                 "local T = {fields = spfx.fields({sprite = spfx.need.sprite})} function T.frame(self, dt)\n"
                 " local e = self.entity e.x = double(2) e.scale = vector.one * 2 e.name = 'B'\n"
                 " self.sprite.layer = 3 self.shown = math.round(dt * 60) end return T",
                 NULL));
  spfx_entity e = rig_spawn(&r, "A", 1);
  rig_frame(&r);
  CHECK_NEAR(rig_number(&r, e, 1, "shown"), 0, 0); // It begins with the first tick.
  rig_tick(&r, 1);
  rig_frame(&r);
  CHECK_QUIET(&r);
  CHECK_NEAR(rig_number(&r, e, 1, "shown"), 1, 0);
  CHECK_NEAR(spfx_transform_get(r.world, e)->position.x, 4, 0);
  CHECK_NEAR(spfx_transform_get(r.world, e)->scale.x, 2, 0);
  CHECK_INT(((const spfx_sprite *)spfx_get(r.world, e, spfx_type_named(r.world, "sprite")))->layer, 3);
  rig_close(&r);
  spfx_registry_destroy(registry);
}
