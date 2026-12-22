// Entities in a sheet: whether there is one, however it got there, and that asking does nothing twice.
#include "script_run/rig.h"
#include "support.h"

#include <SDL3/SDL.h>

#define SHEET_VALUE   spfx_id_parse(SHEET_ID).value
#define PLAYER_SCRIPT 4242

#define OTHER                      VARIABLE("2", "name = 'other'\ntype = 'entity'")
#define CHOSEN                     VARIABLE("3", "name = 'chosen'\ntype = 'entity'")
#define READY                      VARIABLE("4", "name = 'ready'\nvalue = true")
#define LOCAL(n, row, fields)      VARIABLE(n, "parent = '" row "'\n" fields)
#define PART(kind, row, n, fields) "[" kind ".222222222" n "]\nparent = '" row "'\n" fields "\n"
#define ADD_SCORE(n)               "op = 'add'\ntarget = 'score'\nvalue = " n

static const char player_source[] = "local fields = spfx.fields({ target = spfx.entity(), label = \"a\" })\n"
                                    "local M = { fields = fields }\nreturn M\n";

// ---- A function of a module that gives an entity and does something ----

static int made;

static void make_thing(spfx_world *world, const void *args, void *result) {
  (void)args;
  made++;
  *(spfx_entity *)result = spfx_spawn(world, &(spfx_spawn_desc){.name = "Made"});
}

static const spfx_function_info maker = {
    .name = "make_thing", .result = SPFX_KIND_ENTITY, .call = make_thing};

static bench *open_with_maker(void) {
  bench *b = bench_open();
  CHECK(spfx_registry_add(b->registry, &(spfx_schema){.functions = &maker, .function_count = 1}));
  made = 0;
  return b;
}

// Compiles a sheet and gives it to a new entity in a world that knows what the bench knows.
static spfx_entity play(bench *b, rig *r, const char *body) {
  rig_open_with(r, b->registry, (spfx_scripts_desc){0});
  EXPECT_CODE(b, body, "return Sheet\n");
  CHECK(spfx_scripts_load(r->scripts, &b->payload, 1, NULL));
  return rig_spawn(r, "Thing", SHEET_VALUE);
}

static void stop(bench *b, rig *r) {
  rig_close(r);
  bench_close(b);
}

static double number(rig *r, spfx_entity e, const char *field) {
  return rig_number(r, e, SHEET_VALUE, field);
}

static spfx_entity entity(rig *r, spfx_entity e, const char *field) {
  spfx_script_value value = {0};
  CHECK(spfx_script_get(r->scripts, e, (spfx_id){SHEET_VALUE}, field, &value));
  return value.as.entity;
}

TEST(a_function_that_gives_an_entity_is_called_once) {
  bench *b = open_with_maker();
  rig r;
  spfx_entity e = play(b, &r,
                       CHOSEN OTHER ROW("on = 'start'") LOCAL("9", ROW_ID, "name = 'found'\ntype = 'entity'")
                           DO("1", "op = 'set'\ntarget = 'found'\nvalue = 'make_thing()'")
                               DO("2", "op = 'set'\ntarget = 'chosen'\nvalue = 'make_thing() or self'")
                                   DO("3", "op = 'set'\ntarget = 'other'\nvalue = 'found'"));
  CHECK(b->luau &&
        strstr(b->luau, "        do\n"
                        "            local spfx_entity = make_thing()\n"
                        "            found = if spfx_entity.alive then spfx_entity else nil :: any\n"
                        "        end\n"));
  rig_tick(&r, 1);
  CHECK_INT(made, 2);
  CHECK(spfx_alive(r.world, entity(&r, e, "chosen")));
  CHECK(spfx_alive(r.world, entity(&r, e, "other")));
  CHECK(entity(&r, e, "chosen").id != e.id);
  CHECK_QUIET(&r);
  stop(b, &r);
}

// Where no line can be put before the value, it can't be asked for only once.
TEST(a_value_that_would_call_twice_is_refused) {
  static const char *const bodies[] = {
      SCORE ROW("") DO("1", "op = 'log'\ntext = '{make_thing() or self}'"),
      SCORE ROW("") DO("1", "op = 'log'\ntext = 'hi'")
          DO("2", "op = 'script'\ncall = 'print(make_thing() or self)'"),
      SCORE ROW("") IF("1", "op = 'compare'\nleft = 'make_thing() or self'\nis = '=='\nright = 'self'"),
      SCORE ROW("") DO("1", "op = 'destroy'\ntarget = '(make_thing() or self)'"),
      SCORE CHOSEN ROW("") DO("1", "op = 'set'\ntarget = 'chosen'\nvalue = 'make_thing() or make_thing()'"),
      SCORE CHOSEN ROW("")
          DO("1", "op = 'set'\ntarget = 'chosen'\nvalue = 'if score > 0 then make_thing() else nil'"),
      // The target is named twice too: to read what it holds, and to change it.
      SCORE ROW("") DO("1", "op = 'toggle'\ntarget = 'make_thing().active'"),
      SCORE ROW("") DO("1", "op = 'add'\ntarget = 'make_thing().score'\nvalue = 1"),
      SCORE ROW("") DO("1", "op = 'subtract'\ntarget = 'make_thing().score'\nvalue = 1"),
      // A random choice may come out differently when it is asked and when it is used.
      SCORE CHOSEN OTHER ROW("") IF("1", "op = 'compare'\nis = '=='\nright = 'self'\n"
                                         "left = '(if math.random() > 0.5 then chosen else other) or self'"),
  };
  static const char *const objects[] = {"222222222a01", "222222222a02", "222222222c01", "222222222a01",
                                        "222222222a01", "222222222a01", "222222222a01", "222222222a01",
                                        "222222222a01", "222222222c01"};
  bench *b = open_with_maker();
  for (int i = 0; i < BAS_COUNT(bodies); i++)
    EXPECT_ERROR(b, bodies[i], objects[i], "would be called twice", "Store it in a variable first");
  // Luau finds the place of `+=` once, and `set` names its target once.
  EXPECT_CODE(b, SCORE ROW("") DO("1", "op = 'add'\ntarget = 'make_thing().x'\nvalue = 1"),
              "    make_thing().x += 1\n");
  // Asked once, so a condition may hold it.
  EXPECT_CODE(b, SCORE ROW("") IF("1", "op = 'test'\nvalue = 'make_thing()'") DO("1", ADD_SCORE("1")),
              "    if make_thing().alive then\n");
  bench_close(b);
}

// A variable of another script is as empty as one of the sheet's own.
TEST(an_empty_entity_of_another_script_is_not_there) {
  bench *b = bench_open();
  CHECK(spfx_script_env_set_file(b->env, (spfx_id){PLAYER_SCRIPT}, "scripts/player.luau", player_source,
                                 sizeof(player_source) - 1));
  spfx_bytes player = spfx_script_compile(b->env, (spfx_id){PLAYER_SCRIPT}, false);
  rig r;
  spfx_entity e = play(
      b, &r,
      SCORE OTHER CHOSEN READY ROW("on = 'start'")
          DO("1", "op = 'set'\ntarget = 'other'\nvalue = 'nearest(\"player\", self.position)'") ROW_N("2", "")
              PART("if", "111111111102", "c02",
                   "op = 'test'\nvalue = 'other.target'") PART("do", "111111111102", "a02", ADD_SCORE("1"))
                  ROW_N("3", "") PART("if", "111111111103", "c03",
                                      "op = 'compare'\nleft = 'other.target'\nis = '=='\nright = 'nil'")
                      PART("do", "111111111103", "a03", ADD_SCORE("100")) ROW_N("4", "")
                          PART("do", "111111111104", "a04",
                               "op = 'set'\ntarget = 'chosen'\nvalue = 'ready and other.target or self'"));
  CHECK(b->luau && strstr(b->luau, "if self.other:get(\"target\").alive then"));
  CHECK(b->luau && strstr(b->luau, "if not self.other:get(\"target\").alive then"));
  CHECK(spfx_scripts_load(r.scripts, &player, 1, NULL));
  spfx_entity other =
      spfx_spawn(r.world, &(spfx_spawn_desc){.name = "Player", .tags = {spfx_tag(r.world, "player")}});
  spfx_add(r.world, other, spfx_scripts_type(r.scripts, (spfx_id){PLAYER_SCRIPT}), NULL);
  rig_tick(&r, 2);
  CHECK(number(&r, e, "score") >= 100);
  CHECK(((int)number(&r, e, "score")) % 100 == 0);
  CHECK_INT(entity(&r, e, "chosen").id, e.id);
  CHECK_QUIET(&r);
  spfx_script_free(b->env, player);
  stop(b, &r);
}

TEST(an_entity_that_is_there_or_nil_is_asked_for_both) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(
      b, &r,
      SCORE OTHER CHOSEN VARIABLE("4", "name = 'ready'\nvalue = false") ROW("")
          IF("1", "op = 'test'\nvalue = 'ready and other'") DO("1", ADD_SCORE("1")) ROW_N("2", "") PART(
              "do", "111111111102", "a02", "op = 'set'\ntarget = 'chosen'\nvalue = 'ready and other or self'")
              ROW_N("3", "") PART("if", "111111111103", "c03",
                                  "op = 'test'\nvalue = 'if score > 3 then other else "
                                  "nearest(\"nothing\", self.position)'")
                  PART("do", "111111111103", "a03", ADD_SCORE("10")) ROW_N("4", "")
                      PART("if", "111111111104", "c04", "op = 'test'\nvalue = 'if ready then other else nil'")
                          PART("do", "111111111104", "a04", ADD_SCORE("100")) ROW_N("5", "")
                              PART("do", "111111111105", "a05", ADD_SCORE("1000")));
  rig_tick(&r, 1);
  CHECK_NEAR(number(&r, e, "score"), 1000, 0);
  CHECK_INT(entity(&r, e, "chosen").id, e.id);
  rig_tick(&r, 1); // The score is above 3 now, and `other` is still empty.
  CHECK_NEAR(number(&r, e, "score"), 2000, 0);
  CHECK_QUIET(&r);
  stop(b, &r);
}

// A row's own variable holds nil for none, and what it held may be gone after a wait.
TEST(an_entity_that_is_gone_after_a_wait_is_not_there) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(
      b, &r,
      SCORE CHOSEN ROW("on = 'start'") LOCAL("9", ROW_ID, "name = 'coin'\ntype = 'entity'")
          DO("1", "op = 'set'\ntarget = 'coin'\nvalue = 'nearest(\"coin\", self.position)'")
              DO("2", "op = 'wait'\nseconds = 0.1") ROW_N("2", "parent = '" ROW_ID "'") PART(
                  "if", "111111111102", "c02", "op = 'test'\nvalue = 'coin'")
                  PART("do", "111111111102", "b02", ADD_SCORE("1")) ROW_N("3", "parent = '" ROW_ID "'") PART(
                      "if", "111111111103", "c03", "op = 'compare'\nleft = 'coin'\nis = '~='\nright = 'nil'")
                      PART("do", "111111111103", "b03", ADD_SCORE("10")) ROW_N("4", "parent = '" ROW_ID "'")
                          PART("if", "111111111104", "c04", "op = 'test'\nnot = true\nvalue = 'coin'")
                              PART("do", "111111111104", "b04", ADD_SCORE("100"))
                                  ROW_N("5", "parent = '" ROW_ID "'")
                                      PART("do", "111111111105", "b05",
                                           "op = 'set'\ntarget = 'chosen'\nvalue = 'coin or "
                                           "self'"));
  CHECK(b->luau && strstr(b->luau, "if coin ~= nil and coin.alive then"));
  CHECK(b->luau && strstr(b->luau, "if not (coin ~= nil and coin.alive) then"));
  spfx_entity coin =
      spfx_spawn(r.world, &(spfx_spawn_desc){.name = "Coin", .tags = {spfx_tag(r.world, "coin")}});
  rig_tick(&r, 2);
  spfx_despawn(r.world, coin);
  rig_tick(&r, 10);
  CHECK_NEAR(number(&r, e, "score"), 100, 0);
  CHECK_INT(entity(&r, e, "chosen").id, e.id);
  CHECK_QUIET(&r);
  stop(b, &r);
}
