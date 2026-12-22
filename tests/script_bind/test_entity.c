// Entities as scripts see them: transform, tree, components, identity, and what is left of dead ones.
#include "script_bind/gadget.h"

static void check_true(rig *r, uint64_t id, const char *body, int line) {
  spfx_script_value value;
  bool ok = rig_run(r, id, body, &value);
  if (ok && value.kind == SPFX_KIND_BOOL && value.as.boolean && !r->count) return;
  test_fail(__FILE__, line, "not true, or not quiet: %s", body);
  rig_dump(r);
  r->count = 0;
}
#define CHECK_LUAU(r, id, body) check_true((r), (id), (body), __LINE__)

TEST(entity_transform) {
  rig r;
  rig_open(&r);
  CHECK_LUAU(&r, 1,
             "local e = self.entity e.position = vector.create(1, 2, 3) e.x += 1 e.y -= 1 e.z = 0 "
             "e.angle = 90 e.rotation += vector.create(5, 0, 0) e.scale = vector.create(2, 2, 2) "
             "return e.position == vector.create(2, 1, 0) and e.rotation == vector.create(5, 0, 90) and "
             "e.angle == 90 and e.scale == vector.create(2, 2, 2) and e:world_position() == e.position");
  CHECK_LUAU(&r, 2, "local e = self.entity e:teleport(vector.create(7, 0, 0)) return e.x == 7");
  CHECK_LUAU(&r, 3,
             "local e = self.entity e.name = 'Boss' e.active = false local off = e.active e.active = true "
             "return e.name == 'Boss' and off == false and e.active and e.alive and tostring(e) == 'Boss'");
  rig_close(&r);
}

TEST(entity_tree) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(
      &r, (payload_desc){.id = 1},
      "local T = {} function T.go(self)\n"
      " local e = self.entity local kids = e:children()\n"
      " return #kids == 2 and kids[1].name == 'A' and kids[2].name == 'B' and kids[1].parent == e and\n"
      "  e.parent == nil and e:find('A/Deep') == kids[1]:children()[1] and e:find('C') == nil and\n"
      "  #kids[2]:children() == 0\nend return T",
      NULL));
  spfx_entity root = rig_spawn(&r, "Root", 1);
  spfx_entity a = spfx_spawn(r.world, &(spfx_spawn_desc){.name = "A", .parent = root});
  spfx_spawn(r.world, &(spfx_spawn_desc){.name = "B", .parent = root});
  spfx_spawn(r.world, &(spfx_spawn_desc){.name = "Deep", .parent = a});
  spfx_script_value v;
  CHECK(spfx_script_call(r.scripts, root, (spfx_id){1}, "go", NULL, 0, &v) && v.as.boolean);
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(entity_components) {
  spfx_registry *registry = gadget_registry();
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  CHECK_LUAU(
      &r, 1,
      "local e = self.entity local before = e:has('gadget') e:add('gadget', {number = 3, place_x = 4}) "
      "local g = e.gadget e:add('enemy') "
      "return not before and e:has('gadget') and e:has('enemy') and not e:has('ghost') and "
      "g.number == 3 and g.place_x == 4 and g.label == 'new'");
  CHECK_LUAU(&r, 2,
             "local e = self.entity e:add('gadget') e:remove('gadget') e:remove('ghost') "
             "return e.gadget == nil and not e:has('gadget')");
  // Zeros given on purpose are not turned into the default.
  CHECK_LUAU(&r, 3, "local e = self.entity e:add('gadget', {number = 0}) return e.gadget.number == 0");
  // A wrong field adds nothing.
  CHECK_LUAU(&r, 4,
             "local e = self.entity return not pcall(e.add, e, 'gadget', {number = 1, label = 5}) and not "
             "e:has('gadget')");
  // Adding again keeps what is there, but for the fields given.
  CHECK_LUAU(&r, 5,
             "local e = self.entity e:add('gadget', {number = 1, whole = 2}) e:add('gadget', {whole = 3}) "
             "return e.gadget.number == 1 and e.gadget.whole == 3");
  rig_close(&r);
  spfx_registry_destroy(registry);
}

TEST(entity_member_names_come_first) {
  spfx_registry *registry = gadget_registry();
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  CHECK_LUAU(&r, 1,
             "local e = self.entity e:add('find') e:add('hurt') e:add('gadget') "
             "local find, hurt = e.find, e.hurt hurt(e, 4) "
             "return type(find) == 'function' and find(e, 'nobody') == nil and type(hurt) == 'function' and "
             "e.gadget.number == 6");
  // The component is still there for a script that needs it.
  payload_desc desc = {.id = 2, .needs = {"hurt"}};
  CHECK(rig_load(&r, desc,
                 "local T = {fields = spfx.fields { hurt = spfx.need.hurt }}\n"
                 "function T.go(self) self.hurt.power = 5 return self.hurt.power end return T",
                 NULL));
  spfx_script_value v;
  CHECK(spfx_script_call(r.scripts, rig_spawn(&r, "E", 2), (spfx_id){2}, "go", NULL, 0, &v));
  CHECK_NEAR(v.as.number, 5, 0);
  // A schema function can't take the place of what every entity has. The gadget's schema tries it with "has".
  // It couldn't be registered at all with the name of a function from the engine's own schema, such as
  // "despawn".
  CHECK_LUAU(&r, 3,
             "local e = self.entity e:add('gadget') return e:has('gadget') == true and not e:has('enemy')");
  rig_close(&r);
  spfx_registry_destroy(registry);
}

TEST(entity_schema_functions_know_the_line) {
  spfx_registry *registry = gadget_registry();
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  CHECK_LUAU(&r, 1,
             "local e = self.entity e:add('gadget')\n\n"
             "e:hurt(2.5) return e.gadget.number == 7.5");
  CHECK_INT(gadget_author.kind, SPFX_AUTHOR_SCRIPT);
  CHECK_INT(gadget_author.line, 3);
  CHECK_STR(gadget_author_path, "scripts/test.luau");
  CHECK_LUAU(&r, 2, "\nreturn add_up(1, 2) == 3");
  CHECK_INT(gadget_author.line, 2);
  gadget_note_author(r.world);
  CHECK_INT(gadget_author.kind, SPFX_AUTHOR_NONE); // Nothing is left of it.
  rig_close(&r);
  spfx_registry_destroy(registry);
}

TEST(entity_variables_of_scripts) {
  rig r;
  rig_open(&r);
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("health", 5)}};
  CHECK(rig_load(&r, desc, "return {}", NULL));
  rig_spawn(&r, "Boss", 1);
  spfx_type tag = spfx_tag(r.world, "boss");
  spfx_add(r.world, spfx_find(r.world, (spfx_entity){0}, "Boss"), tag, NULL);
  CHECK_LUAU(&r, 2,
             "for boss in each('boss') do boss:set('health', boss:get('health') - 2) return "
             "boss:get('health') == 3 end");
  CHECK(!rig_run(&r, 3, "for boss in each('boss') do boss:set('health', 'full') end", NULL));
  CHECK_STR(r.diags[0].code, "script.wrong-type");
  rig_close(&r);
}

TEST(entity_identity) {
  rig r;
  rig_open(&r);
  rig_spawn(&r, "Other", 0);
  CHECK_LUAU(
      &r, 1,
      "local e = self.entity local t = {} t[e] = 'me' e:add('enemy') "
      "for found in each('enemy') do if found ~= e or t[found] ~= 'me' then return false end end "
      "local none = e:children() "
      "return self.entity == e and rawequal(self.entity, e) and t[self.entity] == 'me' and #none == 0");
  rig_close(&r);
}

static const char dead_user[] =
    "local T = {}\n"
    "local kept, gadget\n"
    "function T.keep(self, e) kept = e gadget = e.sprite end\n"
    "function T.go(self)\n"
    "  local x, name, sprite, parent = kept.x, kept.name, kept.sprite, kept.parent\n"
    "  kept.x = 5 kept.name = 'z' kept:add('enemy') kept:remove('sprite') kept:despawn()\n"
    "  local kids, place, found = kept:children(), kept:world_position(), kept:find('a')\n"
    "  return not kept.alive and x == 0 and name == '' and sprite == nil and parent == nil and #kids == 0 "
    "and\n"
    "    place == vector.zero and found == nil and not kept:has('enemy') and kept == kept\n"
    "end\n"
    "function T.old_component(self) gadget.hidden = true return gadget.hidden == false end\n"
    "return T\n";

TEST(entity_that_died) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1}, dead_user, NULL));
  spfx_entity user = rig_spawn(&r, "User", 1), victim = rig_spawn(&r, "Victim", 0);
  spfx_add(r.world, victim, SPFX_TYPE_SPRITE, NULL);
  spfx_script_value arg = {SPFX_KIND_ENTITY, {.entity = victim}}, v;
  CHECK(spfx_script_call(r.scripts, user, (spfx_id){1}, "keep", &arg, 1, NULL));
  CHECK_QUIET(&r);
  spfx_despawn(r.world, victim);
  rig_tick(&r, 1);
  rig_spawn(&r, "Heir", 0); // Takes the same slot.
  CHECK(spfx_script_call(r.scripts, user, (spfx_id){1}, "go", NULL, 0, &v) && v.as.boolean);
  CHECK(rig_reports(&r, "script.dead-entity") >= 1); // Once a line.
  CHECK_INT(rig_reports(&r, "script.dead-entity"), r.count);
  CHECK_INT(r.diags[0].line, 5);
  CHECK_INT(r.diags[0].entity.id, user.id);
  r.count = 0;
  CHECK(spfx_script_call(r.scripts, user, (spfx_id){1}, "old_component", NULL, 0, &v) && v.as.boolean);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].code, "script.dead-entity");
  // A field that is empty says something else.
  r.count = 0;
  CHECK(spfx_script_call(r.scripts, user, (spfx_id){1}, "keep",
                         &(spfx_script_value){SPFX_KIND_ENTITY, {.entity = {0}}}, 1, NULL));
  CHECK_STR(r.diags[0].code, "script.no-entity");
  rig_close(&r);
}

TEST(entity_component_that_was_removed) {
  rig r;
  rig_open(&r);
  spfx_script_value v;
  CHECK(rig_run(
      &r, 1, "local e = self.entity e:add('sprite') local s = e.sprite e:remove('sprite')\n return s.hidden",
      &v));
  CHECK(v.kind == SPFX_KIND_BOOL && !v.as.boolean);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].code, "script.no-component");
  CHECK_INT(r.diags[0].line, 2);
  rig_close(&r);
}

// Userdata of entities that are gone are let go of.
TEST(entity_references_are_swept) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {} function T.tick(self) self.entity:despawn() end return T", NULL));
  for (int i = 0; i < 300; i++) {
    rig_spawn(&r, "Brief", 1);
    rig_tick(&r, 1);
  }
  CHECK(r.scripts->entity_refs.entries.count < 10);
  CHECK_INT(r.scripts->modules.items[0]->instances.count, 1);
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(entity_loops) {
  rig r;
  rig_open(&r);
  spfx_type enemy = spfx_tag(r.world, "enemy");
  for (int i = 0; i < 5; i++) {
    spfx_entity e = spfx_spawn(r.world, &(spfx_spawn_desc){.name = "E", .position = {(float)i * 2, 0, 0}});
    spfx_add(r.world, e, enemy, NULL);
    if (i == 4) spfx_set_active(r.world, e, false);
  }
  CHECK_LUAU(&r, 1,
             "local sum, n = 0, 0 for e in each('enemy') do sum += e.x n += 1 end "
             "return n == 4 and sum == 12 and count('enemy') == 5 and count('ghost') == 0");
  CHECK_LUAU(&r, 2,
             "local at = vector.create(3.5, 0, 0) return nearest('enemy', at).x == 4 and "
             "nearest('enemy', at, 0.25) == nil and nearest('enemy', at, 0.5).x == 4 and nearest('ghost', "
             "at) == nil");
  // Changing what is looped over is fine.
  CHECK_LUAU(&r, 3,
             "local n = 0 for e in each('enemy') do e:despawn() n += 1 end "
             "for e in each('enemy') do n += 100 end return n == 4");
  rig_close(&r);
}

TEST(entity_loop_does_not_outlive_the_tick) {
  rig r;
  rig_open(&r);
  rig_run(&r, 1, "self.entity:add('enemy') self.entity:add('foe')", NULL);
  CHECK(rig_load(&r, (payload_desc){.id = 2},
                 "local T = {} function T.start(self) for e in each('enemy') do\n wait() end end return T",
                 NULL));
  rig_spawn(&r, "Looper", 2);
  rig_tick(&r, 3);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].code, "script.loop-over-wait");
  rig_close(&r);
}

// The world does not exist while a file loads: the same file may serve many scenes.
TEST(entity_world_is_closed_while_loading) {
  static const char *const lines[] = {"count('enemy')", "nearest('enemy', vector.zero)", "input.held('a')",
                                      "wait(1)", "for e in each('enemy') do end"};
  rig r;
  rig_open(&r);
  for (int i = 0; i < BAS_COUNT(lines); i++) {
    char source[128];
    snprintf(source, sizeof(source), "%s\nreturn {}", lines[i]);
    scr_repeats_flush(r.scripts, true);
    r.count = 0;
    CHECK(!rig_load(&r, (payload_desc){.id = 1}, source, NULL));
    CHECK_INT(r.count, 1);
    CHECK_STR(r.diags[0].code, "script.not-at-load");
    CHECK_INT(r.diags[0].line, 1);
  }
  rig_close(&r);
}

static bool on_action(void *user, const char *name, spfx_script_press press) {
  (void)user;
  return !strcmp(name, "jump") && press == SPFX_SCRIPT_PRESSED;
}
static float on_axis(void *user, const char *negative, const char *positive) {
  (void)user;
  return !strcmp(negative, "left") && !strcmp(positive, "right") ? 0.5f : 0;
}

TEST(entity_input_and_time) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.host = {NULL, on_action, on_axis}});
  CHECK_LUAU(&r, 1,
             "return input.pressed('jump') and not input.held('jump') and not input.released('jump') and "
             "input.axis('left', 'right') == 0.5");
  rig_close(&r);

  rig_open(&r);
  CHECK(rig_run(&r, 1, "return input.pressed('jump') or input.axis('a', 'b') ~= 0", NULL));
  CHECK_INT(rig_reports(&r, "script.no-input"), 1);
  r.count = 0;
  // Luau looks globals up ahead of time where it can. The time must not freeze.
  payload_desc desc = {
      .id = 2, .fields = {NUMBER_FIELD("now", -1), NUMBER_FIELD("tick", -1), NUMBER_FIELD("step", 0)}};
  CHECK(rig_load(&r, desc,
                 "local T = {} function T.tick(self) self.now = time.now self.tick = time.tick self.step = "
                 "time.step end "
                 "return T",
                 NULL));
  spfx_entity e = rig_spawn(&r, "Clock", 2);
  rig_tick(&r, 1);
  double now = rig_number(&r, e, 2, "now"), tick = rig_number(&r, e, 2, "tick");
  rig_tick(&r, 60);
  CHECK_NEAR(rig_number(&r, e, 2, "tick") - tick, 60, 0);
  CHECK_NEAR(rig_number(&r, e, 2, "now") - now, 1, 1e-5);
  CHECK_NEAR(rig_number(&r, e, 2, "step"), 1.0 / 60, 1e-7);
  CHECK_QUIET(&r);
  rig_close(&r);
}
