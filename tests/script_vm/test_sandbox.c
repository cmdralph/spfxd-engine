// What scripts can't reach, and what the replaced library functions still do.
#include "script_run/rig.h"

// The body returns true if all is well.
static void check_all(const char *const *bodies, int count, int line) {
  rig r;
  rig_open(&r);
  for (int i = 0; i < count; i++) {
    spfx_script_value value;
    bool ok = rig_run(&r, (uint64_t)i + 1, bodies[i], &value);
    if (ok && value.kind == SPFX_KIND_BOOL && value.as.boolean) continue;
    test_fail(__FILE__, line, "not true: %s", bodies[i]);
    rig_dump(&r);
    r.count = 0;
  }
  rig_close(&r);
}
#define CHECK_TRUE(bodies) check_all((bodies), BAS_COUNT(bodies), __LINE__)

TEST(sandbox_has_no_way_out) {
  static const char *const bodies[] = {
      "return not pcall(function() return (self :: any).source end)",
      "return io == nil and os == nil and debug == nil and package == nil and jit == nil",
      ("return getfenv == nil and setfenv == nil and newproxy == nil and gcinfo == nil and collectgarbage == "
       "nil"),
      "return loadstring == nil and load == nil and dofile == nil and loadfile == nil and require == nil",
      "return math.randomseed == nil and coroutine.finally == nil and shared == nil",
  };
  CHECK_TRUE(bodies);
}

TEST(sandbox_is_frozen) {
  static const char *const bodies[] = {
      "return not pcall(function() string.rep = nil end)",
      "return not pcall(function() math.pi = 3 end)",
      "return not pcall(function() spfx.fields = nil end)",
      "return not pcall(function() color.red = nil end)",
      "return not pcall(rawset, _G, 'x', 1)",
      "return not pcall(function() getmetatable('').__index = {} end)",
      "return getmetatable(self) == 'locked' and getmetatable(self.entity) == 'locked'",
      "return getmetatable(color.red) == 'locked' and getmetatable(time) == 'locked'",
      "return not pcall(setmetatable, spfx.need, {})",
      "local m = getmetatable(spfx.state(1)) return m == 'locked'",
  };
  CHECK_TRUE(bodies);
}

// A global one file sets is no global of another.
TEST(sandbox_files_are_apart) {
  rig r;
  rig_open(&r);
  spfx_script_value value;
  CHECK(rig_run(&r, 1, "leak = 5 return leak", &value));
  CHECK_NEAR(value.as.number, 5, 0);
  CHECK(rig_run(&r, 2, "return leak == nil", &value));
  CHECK(value.as.boolean);
  rig_close(&r);
}

TEST(sandbox_addresses_do_not_show) {
  char texts[2][64];
  for (int i = 0; i < 2; i++) {
    rig r;
    rig_open(&r);
    spfx_script_value value;
    // Something else in memory before it, the second time.
    CHECK(rig_run(&r, 1,
                  i ? "local keep = {{}, {}} return tostring(self) .. #keep" : "return tostring(self) .. 2",
                  &value));
    rig_text(texts[i], sizeof(texts[i]), value.as.string.ptr);
    rig_close(&r);
  }
  CHECK(strstr(texts[0], "0x0000") == NULL || !strcmp(texts[0], texts[1]));
}

TEST(library_strings) {
  static const char *const bodies[] = {
      "local a, b, c = string.find('hello world', '(o) w') return a == 5 and b == 7 and c == 'o'",
      "return string.find('a.b', '.', 1, true) == 2 and string.find('abc', 'z', 1, true) == nil",
      "return string.find('abcabc', 'b', -3) == 5 and string.find('abc', '', 10) == nil",
      "return string.match('key = value', '^(%w+)%s*=%s*(%w+)$') == 'key' and string.match('x', 'y') == nil",
      "local n = 0 for w in string.gmatch('one two three', '%a+') do n += #w end return n == 11",
      "local s, n = string.gsub('hello', 'l', {l = 'L'}) return s == 'heLLo' and n == 2",
      "return string.gsub('abc', '%w', function(c) return c:upper() end) == 'ABC'",
      "return string.gsub('abc', '%w', '%0%0', 2) == 'aabbc'",
      "local t = string.split('a,b,,c', ',') return #t == 4 and t[3] == '' and t[4] == 'c'",
      "return #string.split('abc', '') == 3 and string.rep('ab', 3) == 'ababab' and string.rep('a', 0) == ''",
      "return ('x'):rep(3) == 'xxx' and ('a-b'):find('-', 1, true) == 2 and ('f(a)'):match('%b()') == '(a)'",
      "return not pcall(string.find, 'a', '%') and not pcall(string.find, nil, 'a')",
  };
  CHECK_TRUE(bodies);
}

TEST(library_tables) {
  static const char *const bodies[] = {
      "local t = {3, 1, 2} table.sort(t) return t[1] == 1 and t[3] == 3",
      "local t = {3, 1, 2} table.sort(t, function(a, b) return a > b end) return t[1] == 3 and t[3] == 1",
      "local t = {'b', 'a', 'c'} table.sort(t) return table.concat(t) == 'abc'",
      "local t = table.move({1, 2, 3}, 1, 3, 2) return #t == 4 and t[2] == 1 and t[4] == 3",
      "local t = table.move({1, 2, 3}, 2, 3, 1, {}) return #t == 2 and t[1] == 2",
      "return not pcall(table.sort, {1, 'a'}) and not pcall(table.sort, 5)",
      "return not pcall(table.sort, table.freeze({2, 1}))",
  };
  CHECK_TRUE(bodies);
}

TEST(library_random) {
  static const char *const bodies[] = {
      "for i = 1, 1000 do local v = math.random() if v < 0 or v >= 1 then return false end end return true",
      "local seen = {} for i = 1, 1000 do seen[math.random(6)] = true end return #seen == 6 and seen[0] == "
      "nil",
      "for i = 1, 1000 do if not table.find({-3, -2, -1, 0, 1, 2, 3}, math.random(-3, 3)) then return false "
      "end end return true",
      "return math.random(5, 5) == 5 and not pcall(math.random, 0) and not pcall(math.random, 2, 1)",
  };
  CHECK_TRUE(bodies);
}

static double first_random(uint64_t seed, bool draw_in_frame) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.seed = seed});
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("value", 0)}};
  CHECK(rig_load(&r, desc,
                 "math.random() local T = {} function T.tick(self) self.value = math.random() end "
                 "function T.frame(self) math.random() end return T",
                 NULL));
  spfx_entity e = rig_spawn(&r, "Dice", 1);
  rig_tick(&r, 1);
  for (int i = 0; draw_in_frame && i < 5; i++) rig_frame(&r);
  rig_tick(&r, 1);
  double value = rig_number(&r, e, 1, "value");
  rig_close(&r);
  return value;
}

TEST(random_depends_on_the_seed_alone) {
  CHECK_NEAR(first_random(7, false), first_random(7, false), 0);
  CHECK_NEAR(first_random(7, false), first_random(7, true), 0); // However often it is drawn.
  CHECK(first_random(7, false) != first_random(8, false));
}
