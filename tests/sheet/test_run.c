// Compiled sheets, played in the runtime: what the lines say is what happens.
#include "script_run/rig.h"
#include "support.h"

#include <SDL3/SDL.h>

#define SHEET_VALUE spfx_id_parse(SHEET_ID).value

// Compiles a sheet and gives it to a new entity.
static spfx_entity play(bench *b, rig *r, const char *body) {
  rig_open(r);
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

static spfx_entity spawn_coin(rig *r, float x) {
  return spfx_spawn(
      r->world,
      &(spfx_spawn_desc){.name = "Coin", .position = {x, 0, 0}, .tags = {spfx_tag(r->world, "coin")}});
}

static const char *example(char **file, const char *name) {
  *file = load_file(name);
  return *file ? strstr(*file, "\n[") : "";
}

TEST(play_collecting_coins) {
  bench *b = bench_open();
  rig r;
  char *file;
  spfx_entity e = play(b, &r, example(&file, "golden/collect.sheet.toml"));
  SDL_free(file);
  spfx_sprite_add(r.world, e, &(spfx_sprite){.color = {1, 1, 1, 1}});
  rig_tick(&r, 3); // No coin yet: the variable holds nothing, and nothing goes wrong.
  CHECK_QUIET(&r);
  spfx_entity near = spawn_coin(&r, 0.5f), far = spawn_coin(&r, 3);
  rig_tick(&r, 3);
  CHECK_NEAR(number(&r, e, "score"), 1, 0);
  CHECK(!spfx_alive(r.world, near));
  CHECK(spfx_alive(r.world, far));
  for (int i = 0; i < 6; i++) {
    spawn_coin(&r, 0.1f);
    rig_tick(&r, 2);
  }
  CHECK_NEAR(number(&r, e, "score"), 7, 0);
  // Said once, and two seconds later the color changes.
  CHECK_INT(rig_reports(&r, "script.print"), 1);
  CHECK_NEAR(spfx_sprite_get(r.world, e)->color.b, 1, 0.001);
  rig_tick(&r, 130);
  CHECK(spfx_sprite_get(r.world, e)->color.b < 0.5f);
  CHECK_INT(r.count, 1);
  rig_dump(&r);
  stop(b, &r);
}

TEST(play_opening_a_gate) {
  bench *b = bench_open();
  rig r;
  char *file;
  spfx_entity e = play(b, &r, example(&file, "golden/gate.sheet.toml"));
  SDL_free(file);
  spfx_teleport(r.world, e, (spfx_vec3){0, 5, 0});
  spfx_entity coin = spawn_coin(&r, 1);
  rig_tick(&r, 60);
  CHECK_NEAR(spfx_transform_get(r.world, e)->position.y, 5, 1e-5);
  spfx_despawn(r.world, coin);
  rig_tick(&r, 180);
  CHECK_NEAR(spfx_transform_get(r.world, e)->position.y, 7, 0.05);
  stop(b, &r);
}

TEST(play_every_keeps_time) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(
      b, &r, SCORE ROW("on = 'every'\nseconds = 0.5") DO("1", "op = 'add'\ntarget = 'score'\nvalue = 1"));
  rig_tick(&r, 29);
  CHECK_NEAR(number(&r, e, "score"), 0, 0);
  rig_tick(&r, 1);
  CHECK_NEAR(number(&r, e, "score"), 1, 0);
  rig_tick(&r, 570); // Ten seconds in all.
  CHECK_NEAR(number(&r, e, "score"), 20, 0);
  CHECK_QUIET(&r);
  stop(b, &r);
}

// The row counts, waits half a second and counts again; it's reached in every tick.
#define BUSY(mode)                                                                                           \
  SCORE ROW("busy = '" mode "'") DO("1", "op = 'add'\ntarget = 'score'\nvalue = 1")                          \
      DO("2", "op = 'wait'\nseconds = 0.5") DO("3", "op = 'add'\ntarget = 'score'\nvalue = 1000")

TEST(play_busy_rows) {
  static const struct {
    const char *body;
    double after_second;
  } cases[] = {
      {BUSY("ignore"), 1002},    // One after the other, half a second apart.
      {BUSY("restart"), 60},     // It never gets past the wait.
      {BUSY("parallel"), 30060}, // Every start gets its end.
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    bench *b = bench_open();
    rig r;
    spfx_entity e = play(b, &r, cases[i].body);
    rig_tick(&r, 60);
    double score = number(&r, e, "score");
    // A tick more or less, where a wait ends in the same tick as the next one starts.
    if (fabs(score - cases[i].after_second) > (i == 2 ? 1000 : 1))
      test_fail(__FILE__, __LINE__, "case %d counted %g, expected about %g", i, score, cases[i].after_second);
    CHECK_QUIET(&r);
    stop(b, &r);
  }
}

TEST(play_once_and_otherwise) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(b, &r,
                       SCORE VARIABLE("2", "name = 'other_score'\nvalue = 0") ROW("once = true")
                           IF("1", "op = 'compare'\nleft = 'score'\nis = '>='\nright = 2")
                               DO("1", "op = 'add'\ntarget = 'other_score'\nvalue = 100")
                                   ROW_N("2", "on = 'else'") "[do.222222222a02]\nparent = '111111111102'\n"
                                                             "op = 'add'\ntarget = 'score'\nvalue = 1\n");
  rig_tick(&r, 10);
  CHECK_NEAR(number(&r, e, "score"), 2, 0);
  CHECK_NEAR(number(&r, e, "other_score"), 100, 0);
  CHECK_QUIET(&r);
  stop(b, &r);
}

TEST(play_an_empty_entity_is_not_there) {
  bench *b = bench_open();
  rig r;
  spfx_entity e =
      play(b, &r,
           SCORE VARIABLE("2", "name = 'other'\ntype = 'entity'") ROW("")
               IF("1", "op = 'test'\nvalue = 'other'") DO("1", "op = 'add'\ntarget = 'score'\nvalue = 1")
                   ROW_N("2", "") "[do.222222222a02]\nparent = '111111111102'\nop = 'set'\ntarget = 'other'\n"
                                  "value = 'nearest(\"coin\", self.position)'\n");
  rig_tick(&r, 5);
  CHECK_NEAR(number(&r, e, "score"), 0, 0);
  spfx_entity coin = spawn_coin(&r, 1);
  rig_tick(&r, 1); // Found after the row that asks.
  CHECK_NEAR(number(&r, e, "score"), 0, 0);
  rig_tick(&r, 1);
  CHECK_NEAR(number(&r, e, "score"), 1, 0);
  spfx_despawn(r.world, coin);
  rig_tick(&r, 5);
  CHECK_NEAR(number(&r, e, "score"), 1, 0);
  CHECK_QUIET(&r);
  stop(b, &r);
}

// A mistake that only shows while playing names the row, not a line of a file nobody opened.
TEST(play_a_mistake_names_the_row) {
  bench *b = bench_open();
  rig r;
  play(b, &r,
       VARIABLE("1", "name = 'other'\ntype = 'entity'") ROW("on = 'start'") DO("1", "op = 'log'\ntext = 'hi'")
           DO("2", "op = 'destroy'\ntarget = 'other:find(\"x\")'"));
  rig_tick(&r, 2);
  const rig_diag *found = NULL;
  for (int i = 0; i < r.count; i++)
    if (r.diags[i].severity == SPFX_ERROR) found = &r.diags[i];
  CHECK(found != NULL);
  if (found) {
    CHECK_INT(found->object.value, spfx_id_parse("222222222a02").value);
    CHECK_INT(found->asset.value, SHEET_VALUE);
    CHECK(strstr(found->message, "When this starts: write \xe2\x80\x9chi\xe2\x80\x9d to the log, then "
                                 "destroy other:find(\"x\"): ") == found->message);
  }
  stop(b, &r);
}

// ---- Stop and start over, with a row inside that waits ----

#define INNER(n, parent, fields) ROW_N(n, "parent = '" parent "'\n" fields)
#define PART(row, n, fields)     "[do.222222222a" n "]\nparent = '" row "'\n" fields "\n"

TEST(play_stopping_a_row_stops_what_waits_inside) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(b, &r,
                       SCORE ROW("on = 'start'") DO("1", "op = 'wait'\nseconds = 0.05") INNER("2", ROW_ID, "")
                           PART("111111111102", "02", "op = 'wait'\nseconds = 0.5")
                               PART("111111111102", "03", "op = 'add'\ntarget = 'score'\nvalue = 1")
                                   ROW_N("3", "on = 'every'\nseconds = 0.2")
                                       PART("111111111103", "04", "op = 'stop'\nrow = '#" ROW_ID "'"));
  rig_tick(&r, 90);
  CHECK_NEAR(number(&r, e, "score"), 0, 0);
  CHECK_QUIET(&r);
  stop(b, &r);
}

TEST(play_starting_over_starts_what_waits_inside_over) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(
      b, &r,
      SCORE VARIABLE("2", "name = 'outer'\nvalue = 0") ROW("on = 'every'\nseconds = 0.2\nbusy = 'restart'")
          DO("1", "op = 'wait'\nseconds = 0.05") DO("2", "op = 'add'\ntarget = 'outer'\nvalue = 1")
              INNER("2", ROW_ID, "") PART("111111111102", "03", "op = 'wait'\nseconds = 0.5")
                  PART("111111111102", "04", "op = 'add'\ntarget = 'score'\nvalue = 1"));
  rig_tick(&r, 90); // Started over every 0.2 s, so the inner wait of 0.5 s never ends.
  CHECK(number(&r, e, "outer") >= 6);
  CHECK_NEAR(number(&r, e, "score"), 0, 0);
  CHECK_QUIET(&r);
  stop(b, &r);
}

// ---- A variable that was renamed ----

TEST(play_a_renamed_variable_keeps_its_value) {
  bench *b = bench_open();
  rig r;
  spfx_entity e = play(b, &r, VARIABLE("1", "name = 'coins'\nvalue = 0") ROW(""));
  rig_tick(&r, 1);
  rig_set_number(&r, e, SHEET_VALUE, "coins", 550);
  EXPECT_CODE(b, VARIABLE("1", "name = 'gold'\nvalue = 0") ROW(""), "gold = 0");
  CHECK(spfx_scripts_load(r.scripts, &b->payload, 1, NULL));
  CHECK_NEAR(number(&r, e, "gold"), 550, 0);
  CHECK_INT(rig_reports(&r, "script.field-removed"), 0);
  CHECK_INT(rig_reports(&r, "script.field-renamed"), 1);
  CHECK(strstr(rig_find(&r, "script.field-renamed")->message, "`coins` is now `gold`") != NULL);
  CHECK(strstr(rig_find(&r, "script.field-renamed")->hint, "scene") != NULL);
  // Once more, and back.
  r.count = 0;
  EXPECT_CODE(b, VARIABLE("1", "name = 'money'\nvalue = 0") ROW(""), "money = 0");
  CHECK(spfx_scripts_load(r.scripts, &b->payload, 1, NULL));
  CHECK_NEAR(number(&r, e, "money"), 550, 0);
  rig_tick(&r, 1);
  // Another variable in its place is not the same one.
  r.count = 0;
  EXPECT_CODE(b, VARIABLE("2", "name = 'gems'\nvalue = 0") ROW(""), "gems = 0");
  CHECK(spfx_scripts_load(r.scripts, &b->payload, 1, NULL));
  CHECK_NEAR(number(&r, e, "gems"), 0, 0);
  const rig_diag *lost = rig_find(&r, "script.field-removed");
  CHECK(strstr(lost->message, "`money`") != NULL);
  CHECK(strstr(lost->hint, "rename the variable") != NULL && !strstr(lost->hint, "spfx.was"));
  stop(b, &r);
}
