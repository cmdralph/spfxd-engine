// Sequences: how long they wait, in what order they wake, and what ends them.
#include "script_run/rig.h"

// Loads one script without fields, puts it on one entity called A and leaves the first tick to the test.
static spfx_entity open_one(rig *r, const char *source) {
  rig_open(r);
  CHECK(rig_load(r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("step", 0)}}, source, NULL));
  return rig_spawn(r, "A", 1);
}

TEST(sequence_wakes_after_whole_ticks) {
  rig r;
  open_one(
      &r,
      "local T = {}\nlocal function after(self, name, s) self:run(function() wait(s) print(name) end) end\n"
      "function T.start(self) after(self, 'none', 0) after(self, 'one', 1 / 60) after(self, 'half', 1.5 / "
      "60)\n"
      " after(self, 'three', 0.05) after(self, 'second', 1) end return T");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "none one");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "half");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "three");
  rig_tick(&r, 56);
  CHECK_PRINTED(&r, "");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "second");
  rig_close(&r);
}

TEST(sequence_wake_in_the_order_they_began) {
  rig r;
  rig_open(&r);
  static const char source[] =
      "local T = {} function T.start(self) for i = 1, 2 do self:run(function()\n"
      " for n = 1, 2 do wait() print(self.entity.name .. i) end end) end end return T";
  CHECK(rig_load(&r, (payload_desc){.id = 2, .path = "scripts/b.luau"}, source, NULL));
  CHECK(rig_load(&r, (payload_desc){.id = 1, .path = "scripts/a.luau"}, source, NULL));
  rig_spawn(&r, "P", 2);
  rig_spawn(&r, "Q", 1);
  rig_spawn(&r, "R", 1);
  rig_tick(&r, 3);
  CHECK_PRINTED(&r, "Q1 Q2 R1 R2 P1 P2 Q1 Q2 R1 R2 P1 P2");
  rig_close(&r);
}

TEST(sequence_wait_until_and_its_errors) {
  rig r;
  spfx_entity e =
      open_one(&r, "local T = {} function T.start(self)\n"
                   " self:run(function() wait_until(function() return true end) print('at once') end)\n"
                   " self:run(function() wait_until(function() return self.step >= 2 end) print('two') end)\n"
                   " self:run(function() wait_until(function() return self.step > 0 and self.step.x end) "
                   "print('no') end)\n"
                   "end return T");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "at once");
  rig_tick(&r, 3);
  CHECK_PRINTED(&r, "");
  rig_set_number(&r, e, 1, "step", 1);
  rig_tick(&r, 3);
  CHECK_INT(r.count, 1); // The third one ended with its error.
  CHECK_INT(r.diags[0].line, 4);
  r.count = 0;
  rig_set_number(&r, e, 1, "step", 2);
  rig_tick(&r, 3);
  CHECK_PRINTED(&r, "two");
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK_INT(stats.sequences, 0);
  rig_close(&r);
}

TEST(sequence_ends_with_its_owner) {
  for (int how = 0; how < 3; how++) {
    rig r;
    spfx_entity e =
        open_one(&r, "local T = {} function T.start(self) self:run(function() while true do wait() "
                     "print('w') end end) end return T");
    rig_tick(&r, 3);
    CHECK_PRINTED(&r, "w w");
    if (how == 0) spfx_despawn(r.world, e);
    if (how == 1) spfx_remove(r.world, e, spfx_scripts_type(r.scripts, (spfx_id){1}));
    if (how == 2) spfx_world_clear(r.world);
    rig_tick(&r, 3);
    CHECK_PRINTED(&r, "");
    spfx_scripts_stats stats;
    spfx_scripts_get_stats(r.scripts, &stats);
    CHECK_INT(stats.sequences, 0);
    CHECK_INT(stats.instances, 0);
    rig_close(&r);
  }
}

TEST(sequence_that_despawns_its_owner_ends_at_the_next_wait) {
  rig r;
  spfx_entity e =
      open_one(&r, "local T = {} function T.start(self) self:run(function() wait() self.entity:despawn() "
                   "print('last words') wait() print('ghost') end) end return T");
  rig_tick(&r, 4);
  CHECK_PRINTED(&r, "last words");
  CHECK(!spfx_alive(r.world, e));
  rig_close(&r);
}

TEST(sequence_run_once_and_stop) {
  rig r;
  spfx_entity e = open_one(&r, "local T = {}\nfunction T.go(self) self:run_once('go', function() "
                               "print('begin') wait(2 / 60) print('end') "
                               "end) end\n"
                               "function T.stop(self) self:stop('go') self:stop('unknown') end\n"
                               "function T.again(self) self:stop('go') T.go(self) end\n"
                               "function T.inside(self) self:run_once('in', function() self:stop('in') "
                               "print('still') wait() print('no') "
                               "end) end return T");
  spfx_id id = {1};
  rig_tick(&r, 1);
  CHECK(spfx_script_call(r.scripts, e, id, "go", NULL, 0, NULL));
  CHECK(spfx_script_call(r.scripts, e, id, "go", NULL, 0, NULL));
  CHECK_PRINTED(&r, "begin");
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "end");
  // Over, so it may run again.
  CHECK(spfx_script_call(r.scripts, e, id, "go", NULL, 0, NULL));
  CHECK(spfx_script_call(r.scripts, e, id, "stop", NULL, 0, NULL));
  rig_tick(&r, 4);
  CHECK_PRINTED(&r, "begin");
  CHECK(spfx_script_call(r.scripts, e, id, "go", NULL, 0, NULL));
  rig_tick(&r, 1);
  CHECK(spfx_script_call(r.scripts, e, id, "again", NULL, 0, NULL));
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "begin begin end");
  CHECK(spfx_script_call(r.scripts, e, id, "inside", NULL, 0, NULL));
  rig_tick(&r, 3);
  CHECK_PRINTED(&r, "still");
  rig_close(&r);
}

TEST(sequence_names_belong_to_one_instance) {
  rig r;
  open_one(
      &r,
      "local T = {} function T.start(self) self:run_once('x', function() wait() print(self.entity.name) end) "
      "end return T");
  rig_spawn(&r, "B", 1);
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "A B");
  rig_close(&r);
}

TEST(sequence_wait_where_it_cannot_be) {
  static const struct {
    const char *body, *message;
  } cases[] = {
      {"function T.tick(self) wait(1) end", "`wait` can't be used in `tick`."},
      {"function T.tick(self) wait_until(function() return true end) end",
       "`wait_until` can't be used in `tick`."},
      {"function T.start(self) coroutine.wrap(function() wait() end)() end",
       "`wait` can't be used in a coroutine."},
      {"function T.start(self) table.sort({1, 2}, function() wait() return true end) end",
       "`wait` can't be used in a function that a library calls."},
      {"function T.start(self) wait_until(function() wait() end) end",
       "`wait` can't be used in a function that a library calls."},
      {"function T.start(self) wait(-1) end", "`wait` needs a number of seconds, 0 or more."},
      {"function T.start(self) wait(0 / 0) end", "`wait` needs a number of seconds, 0 or more."},
      {"function T.start(self) wait_until(1) end", "`wait_until` needs a function."},
      {"function T.start(self) self:run() end", "`self:run` needs a function."},
      {"function T.start(self) self:run_once(function() end) end",
       "`self:run_once` needs a name in quotes first."},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    rig r;
    char source[512];
    snprintf(source, sizeof(source), "local T = {} %s return T", cases[i].body);
    open_one(&r, source);
    rig_tick(&r, 1);
    CHECK(r.count >= 1); // Notes may follow that say where it was called from.
    CHECK_STR(r.diags[0].message, cases[i].message);
    for (int k = 1; k < r.count; k++) CHECK_INT(r.diags[k].severity, SPFX_NOTE);
    rig_close(&r);
  }
}

TEST(sequence_start_may_wait_while_ticks_go_on) {
  rig r;
  open_one(&r, "local T = {} function T.start(self) print('s1') wait(2 / 60) print('s2') end\n"
               "function T.tick(self) print('t') end return T");
  rig_tick(&r, 4);
  CHECK_PRINTED(&r, "s1 t t s2 t t");
  rig_close(&r);
}

TEST(sequence_begun_by_a_sequence) {
  rig r;
  open_one(&r, "local T = {} function T.start(self) self:run(function() wait() print('outer')\n"
               " self:run(function() print('inner') wait() print('inner again') end) print('after') wait() "
               "print('outer again') end) end return T");
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "outer inner after");
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "outer again inner again");
  rig_close(&r);
}

TEST(sequence_begun_every_tick_is_noticed) {
  rig r;
  open_one(&r, "local T = {} function T.tick(self) self:run(function() wait(100) end) end return T");
  rig_tick(&r, 100);
  CHECK_QUIET(&r);
  rig_tick(&r, 5);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].code, "script.many-sequences");
  rig_close(&r);
}

TEST(sequence_of_a_removed_script_is_not_started) {
  rig r;
  spfx_entity e =
      open_one(&r, "local T = {} local kept function T.start(self) kept = kept or self end\n"
                   "function T.use(self) kept:run(function() print('no') end) return kept.entity.alive end "
                   "return T");
  spfx_entity other = rig_spawn(&r, "B", 1);
  rig_tick(&r, 1);
  spfx_despawn(r.world, e);
  rig_tick(&r, 1);
  spfx_script_value v;
  CHECK(spfx_script_call(r.scripts, other, (spfx_id){1}, "use", NULL, 0, &v));
  CHECK(v.kind == SPFX_KIND_BOOL && !v.as.boolean);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].code, "script.gone");
  rig_close(&r);
}

// Each link of a chain begins the next, as dominoes or a row of explosions would. Only 32 entries lie inside
// one another, so the rest goes on a tick later, however long the chain is.
TEST(sequence_chain_longer_than_the_depth_limit_goes_on) {
  rig r;
  spfx_entity e = open_one(&r, "local T = {} local n = 0\n"
                               "function T.go(self) local function fall() n += 1\n"
                               "  if n < 100 then self:run(fall) end end self:run(fall) end\n"
                               "function T.fallen(self) return n end return T");
  rig_tick(&r, 1);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "go", NULL, 0, NULL));
  static const int after[] = {31, 63, 95, 100, 100};
  for (int i = 0; i < BAS_COUNT(after); i++) {
    spfx_script_value v;
    CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "fallen", NULL, 0, &v));
    CHECK_INT((int)v.as.number, after[i]);
    rig_tick(&r, 1);
  }
  CHECK_QUIET(&r);
  rig_close(&r);
}

// A link that waits for its turn is a sequence like any other: its name is taken, and stop and the end of its
// owner reach it. A chain without end costs the same piece of every tick.
TEST(sequence_chain_without_end_takes_a_bounded_piece_of_every_tick) {
  rig r;
  spfx_entity e = open_one(&r, "local T = {} local n = 0\n"
                               "local function loop(self) n += 1\n"
                               "  self:run_once(`link {n}`, function() loop(self) end) end\n"
                               "function T.go(self) loop(self) end\n"
                               "function T.halt(self) self:stop(`link {n}`) end\n"
                               "function T.links(self) return n end return T");
  rig_tick(&r, 1);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "go", NULL, 0, NULL));
  spfx_script_value v;
  double links[4];
  for (int i = 0; i < BAS_COUNT(links); i++) {
    CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "links", NULL, 0, &v));
    links[i] = v.as.number;
    rig_tick(&r, 1);
  }
  for (int i = 1; i < BAS_COUNT(links); i++)
    CHECK_INT((int)(links[i] - links[i - 1]), 32); // The depth limit.
  CHECK_QUIET(&r);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "halt", NULL, 0, NULL));
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "links", NULL, 0, &v));
  double halted = v.as.number;
  rig_tick(&r, 3);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "links", NULL, 0, &v));
  CHECK_INT((int)v.as.number, (int)halted);
  CHECK_QUIET(&r);
  rig_close(&r);
}

// One that doubles with every link soon fills the script memory, and is told so.
TEST(sequence_chain_that_doubles_is_stopped_by_the_memory_limit) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.memory_limit = 8 << 20});
  CHECK(rig_load(
      &r, (payload_desc){.id = 1},
      "local T = {} function T.start(self) local function split() self:run(split) self:run(split) end\n"
      "  self:run(split) end return T",
      NULL));
  rig_spawn(&r, "Splitter", 1);
  rig_tick(&r, 3);
  CHECK(strstr(rig_find(&r, "script.memory")->message, "Chains of `self:run` filled the script memory"));
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK_INT(stats.modules_stopped, 1);
  CHECK_INT(stats.sequences, 0); // The links that waited are gone, and their memory with them.
  CHECK(stats.heap_peak_bytes <= 2 * (8 << 20));
  r.count = 0;
  rig_tick(&r, 20);
  CHECK_QUIET(&r);
  rig_close(&r);
}

// Chains that wait for their turn are no reason to stop a script whose memory something else fills: neither a
// call of the program nor a sequence that no link began.
TEST(sequence_chains_that_wait_survive_somebody_elses_memory_error) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.memory_limit = 8 << 20});
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {} local n = 0\n"
                 "local function hoard() local all = {}\n"
                 "  while true do table.insert(all, string.rep('x', 100000) .. #all) end end\n"
                 "function T.go(self) local function chain() local left = 100\n"
                 "  local function fall() n += 1 left -= 1 if left > 0 then self:run(fall) end end\n"
                 "  self:run(fall) end chain() chain() end\n"
                 "function T.call(self) hoard() end\n"
                 "function T.later(self) self:run(function() wait() hoard() end) end\n"
                 "function T.fallen(self) return n end return T",
                 NULL));
  spfx_entity e = rig_spawn(&r, "Chains", 1);
  rig_tick(&r, 1);
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "later", NULL, 0, NULL));
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "go", NULL, 0, NULL));
  CHECK(!spfx_script_call(r.scripts, e, (spfx_id){1}, "call", NULL, 0, NULL));
  rig_tick(&r, 6);
  CHECK_INT(rig_reports(&r, "script.memory"), 2);
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK_INT(stats.modules_stopped, 0);
  spfx_script_value v;
  CHECK(spfx_script_call(r.scripts, e, (spfx_id){1}, "fallen", NULL, 0, &v));
  CHECK_INT((int)v.as.number, 200);
  rig_close(&r);
}
