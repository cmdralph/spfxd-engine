// Mistakes, said in plain words at the right line.
#include "script_run/rig.h"

typedef struct mistake {
  const char *body, *code, *says; // `says`: a part of the message.
} mistake;

TEST(report_plain_words) {
  static const mistake mistakes[] = {
      {"local t = nil return t.position", "script.index", "`.position`"},
      {"local t = nil t.health = 5", "script.index", "`.health`"},
      {"local a = nil return a + 1", "script.arithmetic", "nothing (nil)"},
      {"return 'five' * {}", "script.arithmetic", ""},
      {"return -{}", "script.arithmetic", ""},
      {"nothing()", "script.call", "nil"},
      {"local t = {} t.go()", "script.call", "nil"},
      {"local t = {} t:go()", "script.call", "go"},
      {"return 1 < 'a'", "script.compare", ""},
      {"return {} < {}", "script.compare", ""},
      {"return 'a' .. nil", "script.join", ""},
      {"return #5", "script.length", ""},
      {"for a in nil do end", "script.loop", ""},
      {"for i = 1, 'x' do end", "script.loop", ""},
      {"math.floor('x')", "script.argument", ""},
      {"math.floor()", "script.argument", ""},
      {"local t = table.freeze({}) t.x = 1", "script.read-only", "locked"},
      {"table.create(1e8, 1)", "script.memory", "table"},
      {"error('the door is stuck')", "script.error", "the door is stuck"},
      {"error('')", "script.error", ""},
      {"assert(false, 'no key')", "script.error", "no key"},
      {"error()", "script.error", "no message"},
      {"error({})", "script.error", "no message"},
      {"coroutine.yield()", "script.yield", ""},
      {"spfx.sound('a')", "script.not-available", "spfx.sound"},
  };
  rig r;
  rig_open(&r);
  for (int i = 0; i < BAS_COUNT(mistakes); i++) {
    const mistake *m = &mistakes[i];
    char body[256];
    snprintf(body, sizeof(body), "\n\n%s", m->body);
    scr_repeats_flush(r.scripts, true); // They all happen at one line of one path.
    r.count = 0;
    CHECK(!rig_run(&r, (uint64_t)i + 1, body, NULL));
    const rig_diag *d = &r.diags[0];
    if (r.count != 1 || strcmp(d->code, m->code) != 0 || !strstr(d->message, m->says) || d->line != 3 ||
        strcmp(d->path, "scripts/test.luau") != 0 || d->severity != SPFX_ERROR || !d->entity.id ||
        d->asset.value != (uint64_t)i + 1) {
      test_fail(__FILE__, __LINE__, "%s: expected one %s with \"%s\" at line 3, got %d", m->body, m->code,
                m->says, r.count);
      rig_dump(&r);
    }
    if (strstr(d->message, "attempt to") || strstr(d->message, ".luau:"))
      test_fail(__FILE__, __LINE__, "%s: that is not plain: %s", m->body, d->message);
  }
  rig_close(&r);
}

TEST(report_callers_as_notes) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {}\n"
                 "local function inner(t)\n return t.x\nend\n"
                 "function T.middle()\n inner(nil)\n return 1\nend\n"
                 "function T.tick(self)\n T.middle()\nend\n"
                 "return T\n",
                 NULL));
  spfx_entity e = rig_spawn(&r, "Coin", 1);
  rig_tick(&r, 1);
  CHECK_INT(r.count, 3);
  CHECK_INT(r.diags[0].line, 3);
  CHECK_INT(r.diags[0].entity.id, e.id);
  CHECK_INT(r.diags[1].severity, SPFX_NOTE);
  CHECK_INT(r.diags[1].line, 6);
  CHECK_INT(r.diags[2].line, 10);
  rig_close(&r);
}

TEST(report_deep_traceback_is_cut) {
  rig r;
  rig_open(&r);
  CHECK(!rig_run(&r, 1, "local function f(n) if n == 0 then error('deep') end f(n - 1) return 1 end f(50)",
                 NULL));
  CHECK_INT(r.count, 1 + 8 + 1);
  CHECK(strstr(r.diags[r.count - 1].message, "more places") != NULL);
  rig_close(&r);
}

TEST(report_repeats_are_counted) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, (payload_desc){.id = 1},
                 "local T = {}\nfunction T.tick(self)\n  error('again')\nend\nreturn T\n", NULL));
  rig_spawn(&r, "A", 1);
  rig_spawn(&r, "B", 1);
  rig_tick(&r, 10);
  CHECK_INT(r.count, 1);
  r.scripts->clock_offset_ns += 2000000000ull;
  rig_tick(&r, 1);
  CHECK_INT(r.count, 2);
  CHECK(strstr(r.diags[1].message, "21 more times") != NULL);
  CHECK_INT(r.diags[1].line, 3);
  rig_close(&r);
}

// Reading an error must not run what the script put into it.
TEST(report_runs_no_script_code) {
  rig r;
  rig_open(&r);
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("ran", 0)}};
  CHECK(rig_load(
      &r, desc,
      "local T = {}\nfunction T.tick(self)\n"
      " local trap = function() self.ran += 1 return 'text' end\n"
      " error(setmetatable({}, {__tostring = trap, __index = trap, __len = trap, __metatable = trap}))\n"
      "end\nreturn T\n",
      NULL));
  spfx_entity e = rig_spawn(&r, "Trap", 1);
  rig_tick(&r, 1);
  CHECK_INT(r.count, 1);
  CHECK_INT(r.diags[0].line, 4);
  CHECK_NEAR(rig_number(&r, e, 1, "ran"), 0, 0);
  rig_close(&r);
}

TEST(report_print_is_a_note) {
  rig r;
  rig_open(&r);
  CHECK(rig_run(&r, 1, "\nprint('gold', 5, true, nil, self.entity)", NULL));
  CHECK_INT(r.count, 1);
  CHECK_INT(r.diags[0].severity, SPFX_NOTE);
  CHECK_STR(r.diags[0].code, "script.print");
  CHECK_STR(r.diags[0].message, "gold 5 true nil Tester");
  CHECK_INT(r.diags[0].line, 2);
  rig_close(&r);
}

TEST(report_print_in_a_loop_shows_everything) {
  rig r;
  rig_open(&r);
  CHECK(rig_run(&r, 1, "for i = 1, 5 do print(i) end", NULL));
  CHECK_INT(r.count, 5);
  CHECK_STR(r.diags[4].message, "5");
  rig_close(&r);
}

// A sheet has rows, not lines.
TEST(report_a_sheet_by_its_row) {
  rig r;
  rig_open(&r);
  static const spfx_script_line lines[] = {{{0}}, {{11}, {0}}, {{11}, {22}}, {{0}}, {{0}}};
  payload_desc desc = {.id = 1,
                       .path = "sheets/blink.sheet.toml",
                       .sheet = true,
                       .lines = lines,
                       .line_count = 5,
                       .label = "Every tick: destroy target"};
  CHECK(rig_load(&r, desc, "local S = {}\nfunction S.tick(self)\n  local x = nil + 1\nend\nreturn S", NULL));
  rig_spawn(&r, "Lamp", 1);
  rig_tick(&r, 1);
  CHECK_INT(r.count, 1);
  CHECK_STR(r.diags[0].path, "sheets/blink.sheet.toml");
  CHECK_INT(r.diags[0].line, 0);
  CHECK_INT(r.diags[0].object.value, 22);
  CHECK(!strncmp(r.diags[0].message, "Every tick: destroy target: ", 28));
  rig_close(&r);
}
