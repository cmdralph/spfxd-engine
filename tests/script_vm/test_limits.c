// Scripts that take too much: time, memory, stack. The program goes on, and says what happened.
#include "script_run/rig.h"

#include <stdlib.h>

static bool run_limited(spfx_scripts_desc desc, const char *body, rig_diag *first) {
  rig r;
  rig_open_with(&r, NULL, desc);
  bool ok = rig_run(&r, 1, body, NULL);
  *first = r.diags[0];
  // Whatever happened, another script still runs.
  spfx_script_value value;
  if (!rig_run(&r, 2, "local s = 0 for i = 1, 100 do s += i end return s", &value) ||
      value.as.number != 5050) {
    test_fail(__FILE__, __LINE__, "nothing runs any more after: %s", body);
    rig_dump(&r);
  }
  rig_close(&r);
  return ok;
}

static void check_stopped(spfx_scripts_desc desc, const char *body, const char *code) {
  rig_diag first;
  bool ok = run_limited(desc, body, &first);
  if (!ok && !strcmp(first.code, code)) return;
  test_fail(__FILE__, __LINE__, "%s: got \"%s\" (%s), expected \"%s\"", body, first.code, first.message,
            code);
}

static const spfx_scripts_desc few_steps = {.step_limit = 100000, .time_limit_ms = 20000};
static const spfx_scripts_desc little_time = {.step_limit = 2000000000, .time_limit_ms = 60};
static const spfx_scripts_desc little_memory = {.memory_limit = 6 << 20, .time_limit_ms = 20000};

TEST(limit_steps) {
  check_stopped(few_steps, "while true do end", "script.too-long");
  check_stopped(few_steps, "repeat until false", "script.too-long");
  check_stopped(few_steps, "local function f() end while true do f() end", "script.too-long");
  check_stopped(few_steps, "while true do pcall(function() while true do end end) end", "script.too-long");
  check_stopped(few_steps, "while true do xpcall(error, function() while true do end end) end",
                "script.too-long");
  check_stopped(few_steps, "coroutine.wrap(function() while true do end end)()", "script.too-long");
  check_stopped(few_steps, "table.sort(table.create(500, 1), function() while true do end end)",
                "script.too-long");
  check_stopped(few_steps, "setmetatable({}, {__index = function() while true do end end}).x()",
                "script.too-long");
}

TEST(limit_steps_after_pcall_swallowed_it) {
  rig_diag first;
  // It returns in good order, and has still gone over.
  CHECK(!run_limited(few_steps, "pcall(function()\n while true do end end)", &first));
  CHECK_STR(first.code, "script.too-long");
  CHECK_INT(first.line, 2);
}

TEST(limit_time) {
  check_stopped(little_time, "while true do end", "script.too-long");
}

// These run for a long time inside one library call, where Luau itself never looks at the clock.
TEST(limit_library_calls) {
  static const char *const bodies[] = {
      "local s = string.rep('a', 200000) while true do s:find(s .. 'b', 1, true) end",
      "local s = string.rep('a', 30000) string.find(s, string.rep('a*', 30) .. 'b')",
      "local s = string.rep('a', 100000) string.find(s, '.-b.-c')",
      "local s = string.rep('(', 300000) string.find(s, '%b()')",
      "local s = string.rep('a', 100000) for _ in string.gmatch(s, 'a*b') do end",
      "local s = string.rep('a', 100000) string.gsub(s, 'a*b', '')",
      ("local t = table.create(200, string.rep('a', 100000)) for i = 1, #t do t[i] ..= i end while true do "
       "table.sort(t) end"),
      "local t = {} while true do table.move(t, 1, 1e9, 2) end",
      "while true do string.split(string.rep(',', 100000), ',') end",
  };
  for (int i = 0; i < BAS_COUNT(bodies); i++) {
    rig r;
    rig_open_with(&r, NULL, little_time);
    uint64_t start = scr_now_ns(r.scripts);
    CHECK(!rig_run(&r, 1, bodies[i], NULL));
    double ms = (double)(scr_now_ns(r.scripts) - start) / 1e6;
    if (ms > 3000) test_fail(__FILE__, __LINE__, "%s took %.0f ms", bodies[i], ms);
    // Stopped by the clock, or refused at once because it could never end in time.
    if (!rig_reports(&r, "script.too-long") && !rig_reports(&r, "script.too-much-text") &&
        !rig_reports(&r, "script.too-much")) {
      test_fail(__FILE__, __LINE__, "%s was not stopped", bodies[i]);
      rig_dump(&r);
    }
    rig_close(&r);
  }
}

TEST(limit_recursion) {
  check_stopped(few_steps, "local function f() return 1 + f() end f()", "script.recursion");
  check_stopped(
      few_steps,
      "local t = setmetatable({}, {}) getmetatable(t).__index = function(a, b) return a[b] end return t.x",
      "script.recursion");
  check_stopped(few_steps, "local function f() coroutine.wrap(f)() end f()", "script.recursion");
}

TEST(limit_memory) {
  check_stopped(little_memory, "local t = {} for i = 1, 1e9 do t[i] = {i} end", "script.memory");
  check_stopped(little_memory, "return #string.rep('a', 1e9)", "script.memory");
  check_stopped(little_memory, "local s = 'a' while true do s ..= s end", "script.memory");
  check_stopped(little_memory, "return buffer.create(1e9)", "script.memory");
  check_stopped(little_memory, "return table.create(1e8, 1)", "script.memory");
  // Caught, thrown away and tried again, until its steps are used up. Not 100,000 of them: on macOS the
  // thread sanitizer never learns that an error left a C function, and its record of the calls overflows.
  check_stopped((spfx_scripts_desc){.step_limit = 10000, .time_limit_ms = 20000},
                "while true do pcall(string.rep, 'a', 1e10) end", "script.too-long");
}

// Values that are large but soon garbage are no reason to stop, whatever their size and wherever they are
// made.
TEST(limit_memory_counts_what_is_in_use) {
  static const char *const bodies[] = {
      "for i = 1, 300 do local b = buffer.create(2 ^ 20) end return 1",
      "for i = 1, 60 do local b = buffer.create(5 * 2 ^ 20) end return 1",
      "for i = 1, 60 do local s = string.rep('a', 5e6 + i) end return 1",
      "for i = 1, 60 do local t = table.create(300000, i) end return 1",
      // Something that stays, and garbage beside it.
      "local keep = table.create(150000, 1) for i = 1, 60 do local b = buffer.create(3 * 2 ^ 20) end return "
      "#keep",
      "local ok = coroutine.wrap(function() for i = 1, 60 do local b = buffer.create(5 * 2 ^ 20) end return "
      "1 end)() "
      "return ok",
      // After an error the memory is there again, in the same call.
      "local ok = pcall(function() local t = {} for i = 1, 1e9 do t[i] = {i} end end) "
      "for i = 1, 10 do local b = buffer.create(4 * 2 ^ 20) end return ok == false and 1",
  };
  for (int i = 0; i < BAS_COUNT(bodies); i++) {
    rig r;
    rig_open_with(&r, NULL, little_memory);
    spfx_script_value v;
    if (!rig_run(&r, 1, bodies[i], &v) || v.kind != SPFX_KIND_F64 || r.count) {
      test_fail(__FILE__, __LINE__, "memory ran out in: %s", bodies[i]);
      rig_dump(&r);
    }
    rig_close(&r);
  }
}

TEST(limit_memory_of_many_short_calls) {
  rig r;
  rig_open_with(&r, NULL, little_memory);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {} function T.tick(self) local b = buffer.create(2 ^ 20) end return T", NULL));
  for (int i = 0; i < 100; i++) rig_spawn(&r, "Unit", 1);
  rig_tick(&r, 3);
  CHECK_QUIET(&r);
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK(stats.heap_peak_bytes <= 2 * (6 << 20));
  rig_close(&r);
}

TEST(limit_memory_is_kept) {
  rig r;
  rig_open_with(&r, NULL, little_memory);
  CHECK(!rig_run(&r, 1, "local t = {} for i = 1, 1e9 do t[i] = {i} end", NULL));
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK(stats.heap_peak_bytes > 4 << 20);
  CHECK(stats.heap_peak_bytes <= 2 * (6 << 20)); // Beyond the limit only until the next safepoint.
  CHECK(strstr(r.diags[0].message, "\"test\" holds the most") != NULL);
  // The next entry collects, and all of it is there again.
  CHECK(rig_run(&r, 2, "local t = table.create(200000, 1) return #t", NULL));
  rig_close(&r);
}

// Counted in safepoints, so a slow machine stops at the same place.
TEST(limit_steps_are_the_same_twice) {
  double counts[2] = {0};
  for (int i = 0; i < 2; i++) {
    rig r;
    rig_open_with(&r, NULL, few_steps);
    payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("count", 0)}};
    CHECK(rig_load(
        &r, desc,
        "local T = {} function T.tick(self)\n while true do self.count += math.random(3) end end return T",
        NULL));
    spfx_entity e = rig_spawn(&r, "Loop", 1);
    rig_tick(&r, 3);
    counts[i] = rig_number(&r, e, 1, "count");
    CHECK_INT(rig_reports(&r, "script.too-long"), 1); // Stopped, so not again in the next tick.
    rig_close(&r);
  }
  CHECK(counts[0] > 1000);
  CHECK_NEAR(counts[0], counts[1], 0);
}

static void count_error(spfx_world *world, const void *payload, void *user) {
  (void)world;
  const spfx_script_error *error = payload;
  int *line = user;
  *line = (int)error->line;
}

TEST(limit_stops_the_script_until_resumed) {
  rig r;
  rig_open_with(&r, NULL, few_steps);
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("count", 0), NUMBER_FIELD("bad", 0)}};
  CHECK(rig_load(&r, desc,
                 "local T = {}\nfunction T.tick(self)\n self.count += 1\n"
                 " while self.bad == 1 do end\nend\nreturn T",
                 NULL));
  spfx_entity bad = rig_spawn(&r, "Bad", 1), good = rig_spawn(&r, "Good", 1);
  int line = 0;
  spfx_script_error_on(r.world, bad, count_error, &line);
  spfx_script_set(r.scripts, bad, (spfx_id){1}, "bad", &(spfx_script_value){SPFX_KIND_F64, {.number = 1}});
  rig_tick(&r, 2);
  CHECK_INT(line, 4);
  CHECK_INT(r.count, 1);
  CHECK_INT(r.diags[0].line, 4);
  CHECK_INT(r.diags[0].entity.id, bad.id);
  CHECK_NEAR(rig_number(&r, good, 1, "count"), 0, 0); // Every instance rests.
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK_INT(stats.modules_stopped, 1);

  spfx_script_set(r.scripts, bad, (spfx_id){1}, "bad", &(spfx_script_value){SPFX_KIND_F64, {.number = 0}});
  spfx_scripts_resume(r.scripts, (spfx_id){1});
  rig_tick(&r, 1);
  CHECK_NEAR(rig_number(&r, good, 1, "count"), 1, 0);
  rig_close(&r);
}

// ---- The allocator and the collector ----

typedef struct counted {
  int calls;
} counted;

static void *count_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)old_size;
  if (new_size) {
    ((counted *)user)->calls++;
    return realloc(ptr, new_size);
  }
  free(ptr);
  return NULL;
}

TEST(heap_reuses_pages) {
  counted counter = {0};
  scr_heap heap;
  uint64_t next_check = 16;
  scr_heap_init(&heap, (spfx_allocator){count_alloc, &counter}, 1 << 20, &next_check);
  const size_t sizes[] = {(16 << 10) - 24, (32 << 10) - 24};
  for (int i = 0; i < BAS_COUNT(sizes); i++) {
    void *page = scr_heap_alloc(&heap, NULL, 0, sizes[i]);
    memset(page, 1, sizes[i]);
    CHECK_INT(heap.used, sizes[i]);
    scr_heap_alloc(&heap, page, sizes[i], 0);
    int calls = counter.calls;
    CHECK(scr_heap_alloc(&heap, NULL, 0, sizes[i]) == page);
    CHECK_INT(counter.calls, calls);
    scr_heap_alloc(&heap, page, sizes[i], 0);
  }
  CHECK_INT(heap.used, 0);
  CHECK(scr_heap_alloc(&heap, NULL, 0, (1 << 20) + 1) == NULL); // All of twice this limit is the reserve.
  CHECK(scr_heap_alloc(&heap, NULL, 0, SIZE_MAX) == NULL);
  void *small = scr_heap_alloc(&heap, NULL, 0, 10);
  CHECK(scr_heap_alloc(&heap, small, 10, 2 << 20) == NULL); // The old block stays good.
  small = scr_heap_alloc(&heap, small, 10, 20);
  CHECK(small != NULL);
  scr_heap_alloc(&heap, small, 20, 0);
  CHECK_INT(heap.used, 0);
  scr_heap_free(&heap);
}

TEST(heap_lets_a_script_pass_the_limit_once) {
  const size_t mb = (size_t)1 << 20;
  counted counter = {0};
  scr_heap heap;
  uint64_t next_check = 16;
  scr_heap_init(&heap, (spfx_allocator){count_alloc, &counter}, 4 * mb, &next_check);
  void *a = scr_heap_alloc(&heap, NULL, 0, 4 * mb);
  CHECK(a && !heap.over && next_check == 16);
  void *b = scr_heap_alloc(&heap, NULL, 0, 2 * mb); // Beyond the limit: it is asked to collect at once.
  CHECK(b && heap.over && next_check == 0);
  CHECK(scr_heap_alloc(&heap, NULL, 0, mb + 1) == NULL);
  CHECK(scr_heap_alloc(&heap, b, 2 * mb, 2 * mb + 1) == NULL); // It would exist twice while it is copied.
  void *c = scr_heap_alloc(&heap, NULL, 0, mb);
  CHECK(c != NULL);
  CHECK(scr_heap_alloc(&heap, NULL, 0, 1) == NULL);
  heap.reserve_open++; // The last one of eight is for the engine's own work.
  void *d = scr_heap_alloc(&heap, NULL, 0, mb);
  CHECK(d != NULL);
  CHECK(scr_heap_alloc(&heap, NULL, 0, 1) == NULL);
  CHECK_INT(heap.used, 8 * mb);
  scr_heap_alloc(&heap, a, 4 * mb, 0);
  scr_heap_alloc(&heap, b, 2 * mb, 0);
  scr_heap_alloc(&heap, c, mb, 0);
  scr_heap_alloc(&heap, d, mb, 0);
  CHECK_INT(heap.used, 0);
  scr_heap_free(&heap);
}

// Counts what is really held, with both copies of a block that is being moved.
typedef struct held {
  spfx_allocator base;
  size_t now, most;
} held;

static void *held_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  held *h = user;
  if (!ptr) old_size = 0;
  h->most = BAS_MAX(h->most, h->now + new_size);
  h->now = h->now - old_size + new_size;
  return h->base.fn(h->base.user, ptr, old_size, new_size);
}

// The program's memory is not a script's to use up. Nothing gets past twice the limit.
TEST(limit_memory_is_a_wall) {
  static const char *const bodies[] = {
      // One huge request.
      "return #string.rep('a', 1e9)",
      "return buffer.create(1e9)",
      "return table.create(6e7, 1)",
      "return #string.rep('a', 11.5 * 2 ^ 20)",
      // Many small ones inside one call into C, where nothing can be collected.
      "local t = table.create(300000) for i = 1, 300000 do t[i] = i end local s = table.concat(t, ',') t = "
      "nil "
      "return #s:split(',')",
      "local s = string.rep('ab', 1e6) return #table.pack(s:gsub('a', function() return {} end))",
      "local s = string.rep('0123456789', 3e5) return #s:gsub('.', '%0%0%0%0%0%0%0%0')",
      "local s = string.rep('a', 5e6) return #table.concat({s, s, s, s, s})",
      // Ones that grow, caught and tried again, kept in every place there is.
      "local t = {} while true do pcall(function() while true do t[#t + 1] = {t, #t} end end) end",
      "local t = {} while true do pcall(function() while true do t[#t + 1] = buffer.create(2 ^ 20) end end) "
      "end",
      "local s = 'a' while true do pcall(function() while true do s ..= s end end) end",
      "local t = {} for i = 1, 1e6 do t[i] = coroutine.create(function() end) end",
      "local function f(...) return f(1, 2, 3, ...) end return f()",
      "while true do pcall(function() local keep = {} while true do keep[#keep + 1] = string.rep('b', 3e5 + "
      "#keep) end end) end",
  };
  const size_t limit = 6 << 20;
  size_t closest = 0;
  for (int i = 0; i < BAS_COUNT(bodies); i++) {
    rig r;
    rig_open_with(&r, NULL,
                  (spfx_scripts_desc){.memory_limit = limit, .step_limit = 3000000, .time_limit_ms = 500});
    // From here on. What there is already came from the same allocator, which goes on doing the work.
    held memory = {.base = r.scripts->heap.base, .now = r.scripts->heap.used, .most = r.scripts->heap.used};
    for (int c = 0; c < 2; c++)
      memory.now += r.scripts->heap.free_count[c] * (((size_t)(16 << c) << 10) - 24);
    r.scripts->heap.base = (spfx_allocator){held_alloc, &memory};
    rig_run(&r, 1, bodies[i], NULL);
    rig_frame(&r);
    if (memory.most > 2 * limit)
      test_fail(__FILE__, __LINE__, "%zu bytes were held in: %s", memory.most, bodies[i]);
    closest = BAS_MAX(closest, memory.most);
    r.count = 0;
    CHECK(rig_run(&r, 2, "local t = table.create(100000, 1) return #t", NULL)); // All is well again.
    rig_close(&r);
  }
  CHECK(closest > 2 * limit - (2 << 20)); // It was tried in earnest.
}

TEST(collector_follows_a_churning_script) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {} function T.tick(self) for i = 1, 2000 do local t = {i, {i}} end end return T",
                 NULL));
  rig_spawn(&r, "Churn", 1);
  for (int i = 0; i < 600; i++) {
    rig_tick(&r, 1);
    rig_frame(&r);
  }
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  // 600 ticks make far more garbage than this. No frame had to go beyond its budget for it.
  CHECK(stats.heap_peak_bytes < 24 << 20);
  CHECK_INT(stats.gc_over_budget, 0);
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(collector_gives_up_its_budget_when_memory_is_low) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.memory_limit = 8 << 20});
  CHECK(rig_load(
      &r, (payload_desc){.id = 1},
      "local T = {} function T.tick(self) for i = 1, 100000 do local t = {i, {i}} end end return T", NULL));
  rig_spawn(&r, "Churn", 1);
  for (int i = 0; i < 20; i++) {
    rig_tick(&r, 1);
    rig_frame(&r);
  }
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK(stats.heap_peak_bytes <= (8 << 20) + SCR_RESERVE);
  CHECK_INT(rig_reports(&r, "script.memory"), 0); // Garbage never makes a script fail.
  rig_close(&r);
}

TEST(collector_warns_of_a_growing_table) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.memory_limit = 8 << 20});
  CHECK(rig_load(
      &r, (payload_desc){.id = 1, .path = "scripts/hoard.luau"},
      "local all = {} local T = {} function T.tick(self) for i = 1, 1000 do all[#all + 1] = {i} end end "
      "return T",
      NULL));
  rig_spawn(&r, "Hoarder", 1);
  for (int i = 0; i < 400 && !rig_reports(&r, "script.memory-low"); i++) {
    rig_tick(&r, 1);
    rig_frame(&r);
  }
  CHECK_INT(rig_reports(&r, "script.memory-low"), 1);
  CHECK(strstr(rig_find(&r, "script.memory-low")->message, "\"hoard\"") != NULL);
  CHECK_INT(rig_reports(&r, "script.memory"), 0);
  spfx_scripts_stats stats;
  spfx_scripts_get_stats(r.scripts, &stats);
  CHECK(stats.gc_over_budget >= 1);
  rig_close(&r);
}
