// Rows: when they run, what they contain, and what a sheet can't contain.
#include "support.h"

#include <SDL3/SDL.h>

#define OPEN      VARIABLE("2", "name = 'open'\nvalue = false")
#define WAITS     "op = 'wait'\nseconds = 1"
#define ADD       "op = 'add'\ntarget = 'score'\nvalue = 1"
#define TEST_OPEN "op = 'test'\nvalue = 'open'"
#define STOP(id)  "op = 'stop'\nrow = '#" id "'"
// A second row, its parts, and one that follows it.
#define OTHERWISE(n)      ROW_N(n, "on = 'else'")
#define IN(n, id, fields) "[" id "]\nparent = '11111111110" n "'\n" fields "\n"
#define INSIDE(fields)    ROW_N("2", "parent = '" ROW_ID "'\n" fields)

TEST(rows_run_when_their_trigger_says) {
  bench *b = bench_open();
  EXPECT_CODE(b, SCORE ROW("") DO("1", ADD),
              "function Sheet.tick(self: Self, dt: number)\n"
              "    -- [1111111111r1] Always: add 1 to score\n"
              "    self.score += 1\n"
              "end\n");
  CHECK(b->luau && !strstr(b->luau, "Sheet.start"));
  CHECK_STR(bench_sentence(b, ROW_ID), "Always: add 1 to score.");
  EXPECT_CODE(b, SCORE ROW("on = 'start'") DO("1", ADD),
              "function Sheet.start(self: Self)\n"
              "    -- [1111111111r1] When this starts: add 1 to score\n"
              "    self.score += 1\n"
              "end\n");
  CHECK(b->luau && !strstr(b->luau, "Sheet.tick"));
  EXPECT_CODE(b, SCORE ROW("on = 'every'\nseconds = 2") DO("1", ADD),
              "    -- [1111111111r1] Every 2 s: add 1 to score\n"
              "    self.every_1111111111r1 += dt\n"
              "    if self.every_1111111111r1 + dt / 2 >= 2 then\n"
              "        self.every_1111111111r1 = math.min(self.every_1111111111r1 - 2, dt)\n"
              "        self.score += 1\n"
              "    end\n");
  CHECK(b->luau && strstr(b->luau, "    every_1111111111r1 = spfx.hidden(0),\n"));
  EXPECT_CODE(b, SCORE ROW("on = 'every'\nseconds = 'score + 1'") DO("1", ADD), " - (self.score + 1), dt)\n");
  EXPECT_ERROR(b, SCORE ROW("on = 'every'") DO("1", ADD), ROW_ID, "`seconds` is missing", NULL);
  EXPECT_ERROR(b, SCORE ROW("on = 'every'\nseconds = 0") DO("1", ADD), ROW_ID, "above 0", "on");
  EXPECT_ERROR(b, SCORE ROW("on = 'every'\nseconds = -1") DO("1", ADD), ROW_ID, "above 0", "on");
  EXPECT_ERROR(b, SCORE ROW("on = 'every'\nseconds = '0.0'") DO("1", ADD), ROW_ID, "above 0", "on");
  EXPECT_ERROR(b, SCORE ROW("on = 'evry'") DO("1", ADD), ROW_ID, "`evry`", "`every`");
  EXPECT_ERROR(b, SCORE ROW("on = 'touch'") DO("1", ADD), ROW_ID, "Sheets can't use `touch` yet.", NULL);
  EXPECT_ERROR(b, SCORE ROW("on = 'start'\nseconds = 2") DO("1", ADD), ROW_ID, "no setting `seconds`", NULL);
  // Only `tick` is given the time that passed.
  EXPECT_CODE(b, SCORE ROW("on = 'start'") DO("1", "op = 'add'\ntarget = 'score'\nvalue = 'dt'"),
              "    self.score += time.step\n");
  bench_close(b);
}

TEST(conditions_stand_below_each_other) {
  bench *b = bench_open();
  EXPECT_CODE(b,
              SCORE OPEN ROW("") IF("1", TEST_OPEN) IF("2", "op = 'test'\nvalue = 'score == 1 or score == 2'")
                  DO("1", ADD),
              "    -- [1111111111r1] If open is true and (score == 1 or score == 2): add 1 to score\n"
              "    if self.open\n"
              "        and (self.score == 1 or self.score == 2) then\n"
              "        self.score += 1\n"
              "    end\n");
  // A choice ends as unclearly as `or` does, unless it stands alone.
#define CHOICE "op = 'test'\nvalue = 'if open then open else false'"
  CHECK(bench_compile(b, SCORE OPEN ROW("") IF("1", CHOICE) IF("2", TEST_OPEN) DO("1", ADD)));
  CHECK_STR(bench_sentence(b, ROW_ID), "If (if open then open else false) and open is true: add 1 to score.");
  CHECK(bench_compile(b, SCORE OPEN ROW("") IF("1", CHOICE) DO("1", ADD)));
  CHECK_STR(bench_sentence(b, ROW_ID), "If if open then open else false: add 1 to score.");
  bench_close(b);
}

TEST(otherwise_belongs_to_the_row_above) {
  bench *b = bench_open();
  EXPECT_CODE(b,
              SCORE OPEN ROW("") IF("1", TEST_OPEN) DO("1", ADD) OTHERWISE("2")
                  IN("2", "if.222222222c02", "op = 'compare'\nleft = 'score'\nis = '>'\nright = 3")
                      IN("2", "do.222222222a02", "op = 'set'\ntarget = 'score'\nvalue = 0") OTHERWISE("3")
                          IN("3", "do.222222222a03", "op = 'log'\ntext = 'no'"),
              "    -- [1111111111r1] If open is true: add 1 to score\n"
              "    if self.open then\n"
              "        self.score += 1\n"
              "    -- [111111111102] Otherwise, if score is more than 3: set score to 0\n"
              "    elseif self.score > 3 then\n"
              "        self.score = 0\n"
              "    -- [111111111103] Otherwise: write \"no\" to the log\n"
              "    else\n"
              "        print(\"no\")\n"
              "    end\n");
  CHECK_STR(bench_sentence(b, "111111111102"), "Otherwise, if score is more than 3: set score to 0.");
  EXPECT_ERROR(b, SCORE OTHERWISE("2"), "111111111102", "no row above", NULL);
  EXPECT_ERROR(b, SCORE ROW("") DO("1", ADD) OTHERWISE("2"), "111111111102", "no conditions", NULL);
  EXPECT_ERROR(b, SCORE OPEN ROW("") IF("1", TEST_OPEN) OTHERWISE("2") OTHERWISE("3"), "111111111103",
               "no conditions", NULL);
  // It goes where the row above goes.
  EXPECT_CODE(b,
              SCORE OPEN ROW("on = 'start'") IF("1", TEST_OPEN) DO("1", ADD) OTHERWISE("2")
                  IN("2", "do.222222222a02", ADD),
              "function Sheet.start(self: Self)\n    -- [1111111111r1] When this starts, if open is true: ");
  CHECK(b->luau && !strstr(b->luau, "Sheet.tick"));
  bench_close(b);
}

TEST(once_is_remembered) {
  bench *b = bench_open();
  EXPECT_CODE(b, SCORE OPEN ROW("once = true") IF("1", TEST_OPEN) DO("1", ADD),
              "    -- [1111111111r1] If open is true (only once): add 1 to score\n"
              "    if self.open then\n"
              "        if not self.once_1111111111r1 then\n"
              "            self.once_1111111111r1 = true\n"
              "            self.score += 1\n"
              "        end\n"
              "    end\n");
  CHECK(b->luau && strstr(b->luau, "    once_1111111111r1 = spfx.hidden(false),\n"));
  bench_close(b);
}

TEST(rows_that_wait_get_a_sequence_of_their_own) {
  bench *b = bench_open();
  EXPECT_CODE(b, SCORE ROW("") DO("1", WAITS) DO("2", ADD),
              "    self:run_once(\"1111111111r1\", function()\n"
              "        wait(1)\n"
              "        self.score += 1\n"
              "    end)\n");
  EXPECT_CODE(b, SCORE ROW("busy = 'ignore'") DO("1", WAITS), "    self:run_once(\"1111111111r1\",");
  EXPECT_CODE(b, SCORE ROW("busy = 'restart'") DO("1", WAITS),
              "(starts over if it's still running): wait 1 s\n"
              "    self:stop(\"1111111111r1\")\n"
              "    self:run_once(\"1111111111r1\", function()\n");
  EXPECT_CODE(
      b, SCORE ROW("busy = 'parallel'") DO("1", WAITS),
      "(can run several times at once): wait 1 s\n    self:run(function()\n        wait(1)\n    end)\n");
  EXPECT_ERROR(b, SCORE ROW("busy = 'sometimes'") DO("1", WAITS), ROW_ID, "`busy` can't be `sometimes`",
               "`parallel`");
  bench_close(b);
}

TEST(rows_can_stop_each_other) {
  bench *b = bench_open();
  EXPECT_CODE(b,
              SCORE OPEN ROW("") DO("1", WAITS) ROW_N("2", "") IN("2", "if.222222222c02", TEST_OPEN)
                  IN("2", "do.222222222a02", STOP(ROW_ID)),
              "    if self.open then\n        self:stop(\"1111111111r1\")\n    end\n");
  CHECK_STR(bench_sentence(b, "222222222a02"), "Stop \xe2\x80\x9c"
                                               "Always\xe2\x80\x9d");
  // From inside, it simply ends.
  EXPECT_CODE(b,
              SCORE OPEN ROW("") DO("1", WAITS) INSIDE("") IN("2", "if.222222222c02", TEST_OPEN)
                  IN("2", "do.222222222a02", STOP(ROW_ID)),
              "        if self.open then\n            return\n        end\n    end)\n");
  EXPECT_CODE(b, SCORE ROW("") DO("1", WAITS) DO("2", STOP(ROW_ID)) DO("3", ADD),
              "        do return end\n        self.score += 1\n    end)\n");
  // A row inside that isn't the last thing in its block.
  EXPECT_CODE(b,
              SCORE ROW("") DO("1", WAITS) INSIDE("") IN("2", "do.222222222a02", STOP(ROW_ID))
                  ROW_N("3", "parent = '" ROW_ID "'") IN("3", "do.222222222a03", ADD),
              "        do return end\n");
  EXPECT_ERROR(b, SCORE ROW("") DO("1", ADD) DO("2", STOP(ROW_ID)), "222222222a02", "never waits", NULL);
  EXPECT_ERROR(b, SCORE ROW("") DO("1", STOP("1111111111r9")), "222222222a01", "isn't in this sheet", NULL);
  EXPECT_ERROR(b, SCORE ROW("") DO("1", "op = 'stop'"), "222222222a01", "`row`", NULL);
  EXPECT_ERROR(b,
               SCORE ROW("busy = 'parallel'") DO("1", WAITS) ROW_N("2", "")
                   IN("2", "do.222222222a02", STOP(ROW_ID)),
               "222222222a02", "several times", NULL);
  // Stopping from inside one run of a parallel row leaves its other runs going, so it isn't enough.
  EXPECT_ERROR(b,
               SCORE ROW("") DO("1", WAITS) ROW_N("2", "parent = '" ROW_ID "'\nbusy = 'parallel'")
                   IN("2", "do.222222222a02", WAITS) IN("2", "do.222222222a03", STOP(ROW_ID)),
               "222222222a03", "several times", NULL);
  // The run the line is in can end itself.
  CHECK(bench_compile(b, SCORE ROW("busy = 'parallel'") DO("1", WAITS) DO("2", STOP(ROW_ID))));
  bench_close(b);
}

TEST(rows_inside_rows_run_after_the_actions) {
  bench *b = bench_open();
  EXPECT_CODE(b,
              SCORE OPEN ROW("") IF("1", TEST_OPEN) DO("1", ADD) INSIDE("") IN("2", "do.222222222a02", ADD),
              "    if self.open then\n"
              "        self.score += 1\n"
              "        -- [111111111102] Always: add 1 to score\n"
              "        self.score += 1\n"
              "    end\n");
  EXPECT_ERROR(b, SCORE ROW("") DO("1", ADD) INSIDE("on = 'start'"), "111111111102", "trigger of its own",
               NULL);
  bench_close(b);
}

TEST(rows_can_have_variables) {
  bench *b = bench_open();
#define LOCAL(n, fields) VARIABLE(n, "parent = '" ROW_ID "'\n" fields)
  // Without a block of its own the name would stay known below.
  EXPECT_CODE(b,
              SCORE ROW("") LOCAL("9", "name = 'found'\ntype = 'entity'")
                  DO("1", "op = 'set'\ntarget = 'found'\nvalue = 'nearest(\"coin\", self.position)'")
                      DO("2", "op = 'set'\ntarget = 'score'\nvalue = 'if found then 1 else 0'"),
              "    do\n"
              "        local found: Entity = nil :: any\n"
              "        found = nearest(\"coin\", self.entity.position) :: Entity\n"
              "        self.score = if found ~= nil and found.alive then 1 else 0\n"
              "    end\n");
  // It stays nil if the sheet's variable is empty.
  EXPECT_CODE(b,
              VARIABLE("1", "name = 'other'\ntype = 'entity'") ROW("")
                  LOCAL("9", "name = 'found'\ntype = 'entity'")
                      DO("1", "op = 'set'\ntarget = 'found'\nvalue = 'other'"),
              "        found = if self.other.alive then self.other else nil :: any\n");
  EXPECT_CODE(b,
              SCORE OPEN ROW("") LOCAL("9", "name = 'half'\nvalue = 0.5") IF("1", TEST_OPEN)
                  DO("1", "op = 'add'\ntarget = 'score'\nvalue = 'half'"),
              "    if self.open then\n        local half = 0.5\n        self.score += half\n    end\n");
  EXPECT_ERROR(b, SCORE ROW("") LOCAL("9", "name = 'score'\nvalue = 1"), "000000000v09", "two variables",
               NULL);
  // Known only inside.
  EXPECT_ERROR(b,
               SCORE ROW("") LOCAL("9", "name = 'half'\nvalue = 0.5") DO("1", ADD) ROW_N("2", "")
                   IN("2", "do.222222222a02", "op = 'set'\ntarget = 'score'\nvalue = 'half'"),
               "222222222a02", "half", NULL);
  EXPECT_ERROR(b, SCORE ROW("") LOCAL("9", "name = 'icon'\ntype = 'image'"), "000000000v09", "image", NULL);
  bench_close(b);
}

// What a coin needs without physics: find the player, look how far away it is, count and go.
TEST(a_row_can_find_something_near) {
  bench *b = bench_open();
  static const char source[] = "local fields = spfx.fields({ coins = 0 })\n"
                               "local M = { fields = fields }\nreturn M\n";
  CHECK(spfx_script_env_set_file(b->env, (spfx_id){4242}, "scripts/player.luau", source, sizeof(source) - 1));
  EXPECT_CODE(
      b,
      ROW("") LOCAL("9", "name = 'player'\ntype = 'entity'")
          DO("1", "op = 'set'\ntarget = 'player'\nvalue = 'nearest(\"player\", self.position)'") INSIDE("")
              IN("2", "if.222222222c02",
                 "op = 'test'\nvalue = 'player and vector.magnitude(player.position - self.position) < 1'")
                  IN("2", "do.222222222a02", "op = 'add'\ntarget = 'player.coins'\nvalue = 1")
                      IN("2", "do.222222222a03", "op = 'destroy'"),
      "        if player ~= nil and player.alive and vector.magnitude(player.position - "
      "self.entity.position) < 1 "
      "then\n"
      "            player:set(\"coins\", player:get(\"coins\") + 1)\n"
      "            self.entity:despawn()\n"
      "        end\n");
  bench_close(b);
}

TEST(variables_have_a_type_and_a_value) {
  static const struct {
    const char *fields, *code;
  } good[] = {
      {"name = 'a'\nvalue = 5", "a = 5,"},
      {"name = 'a'\nvalue = -1.5\nshow = false", "a = spfx.hidden(-1.5),"},
      {"name = 'a'\nvalue = true", "a = true,"},
      {"name = 'a'\nvalue = 'say \"hi\"'", "a = \"say \\\"hi\\\"\","},
      {"name = 'a'\nvalue = [1, 2, 3]", "a = vector.create(1, 2, 3),"},
      {"name = 'a'\ntype = 'color'\nvalue = '#ff8800'", "a = color.hex(\"#ff8800\"),"},
      {"name = 'a'\ntype = 'entity'", "a = spfx.entity(),"},
      {"name = 'a'\ntype = 'image'\nvalue = '@7e6szaeavsnt art/a.png'", "a = spfx.image(\"@7e6szaeavsnt\"),"},
      {"name = 'a'\ntype = 'number'", "a = 0,"},
      {"name = 'a'\ntype = 'text'", "a = \"\","},
  };
  static const struct {
    const char *fields, *message, *hint;
  } bad[] = {
      {"value = 5", "no name", NULL},
      {"name = 'A b'\nvalue = 5", "`A b`", "jump_height"},
      {"name = 'end'\nvalue = 5", "`end`", NULL},
      {"name = 'math'\nvalue = 5", "`math`", "my_math"},
      {"name = 'position'\nvalue = 5", "`position`", "my_position"},
      {"name = 'a'", "no value", NULL},
      {"name = 'a'\ntype = 'nubmer'\nvalue = 5", "`nubmer`", "`number`"},
      {"name = 'a'\ntype = 'sound'", "yet", NULL},
      {"name = 'a'\ntype = 'number'\nvalue = 'x'", "number", NULL},
      {"name = 'a'\nvalue = nan", "number", NULL},
      {"name = 'a'\nvalue = 1987-07-05", "number", NULL},
      {"name = 'a'\ntype = 'color'\nvalue = 'red'", "color", "#ff8800"},
      {"name = 'a'\ntype = 'entity'\nvalue = 'x'", "entity", NULL},
      {"name = 'a'\nvalue = 1\nshwo = false", "no setting `shwo`", "`show`"},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(good); i++) {
    char *body;
    SDL_asprintf(&body, "[variable.000000000v01]\n%s\n", good[i].fields);
    EXPECT_CODE(b, body, good[i].code);
    SDL_free(body);
  }
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    char *body;
    SDL_asprintf(&body, "[variable.000000000v01]\n%s\n", bad[i].fields);
    EXPECT_ERROR(b, body, "000000000v01", bad[i].message, bad[i].hint);
    SDL_free(body);
  }
  EXPECT_ERROR(b, SCORE VARIABLE("2", "name = 'score'\nvalue = 1"), "000000000v02", "two variables", NULL);

  char text[301] = "", body[500];
  memset(text, 'x', 300);
  snprintf(body, sizeof(body), "[variable.000000000v01]\nname = 'story'\nvalue = '%s'\n", text);
  EXPECT_CODE(b, body, "    story = spfx.text(\"xxx");
  bench_close(b);
}

TEST(rows_that_are_too_deep_are_refused) {
  bench *b = bench_open();
  char body[8192] = "";
  size_t used = 0;
  for (int i = 0; i < 40; i++) {
    used += (size_t)snprintf(body + used, sizeof(body) - used, "[row.1111111111%02d]\n", i);
    if (i) used += (size_t)snprintf(body + used, sizeof(body) - used, "parent = '1111111111%02d'\n", i - 1);
  }
  EXPECT_ERROR(b, body, NULL, "more than 32 deep", NULL);
  bench_close(b);
}

TEST(everything_wrong_is_said_at_once) {
  bench *b = bench_open();
  CHECK(!bench_compile(b, SCORE ROW("") DO("1", "op = 'ad'") DO("2", "op = 'set'\ntarget = 'scor'\nvalue = 1")
                              DO("3", ADD) DO("4", "op = 'log'\ntext = '{'")));
  CHECK_INT(b->count, 3);
  for (int i = 0; i < b->count; i++) CHECK(b->seen[i].asset.value == spfx_id_parse(SHEET_ID).value);
  bench_close(b);
}

// ---- Parts nobody would act on ----

TEST(a_part_inside_something_that_takes_none_is_refused) {
  static const struct {
    const char *parts, *object, *message;
  } cases[] = {
      {DO("1", ADD) "[if.222222222c02]\nparent = '222222222a01'\nop = 'test'\nvalue = 'open'\n",
       "222222222c02", "inside an action"},
      {DO("1", ADD) "[row.111111111102]\nparent = '222222222a01'\n", "111111111102", "inside an action"},
      {IF("1", TEST_OPEN) "[do.222222222a02]\nparent = '222222222c01'\n" ADD "\n", "222222222a02",
       "inside a condition"},
      {VARIABLE("9", "parent = '" ROW_ID
                     "'\nname = 'half'\nvalue = 1") "[do.222222222a02]\nparent = '000000000v09'\n" ADD "\n",
       "222222222a02", "inside a variable"},
      {"[iff.222222222c02]\nparent = '" ROW_ID "'\nop = 'test'\n", "222222222c02", "`iff`"},
      {"[iff.222222222c02]\nop = 'test'\n", "222222222c02", "`iff`"},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body;
    SDL_asprintf(&body, SCORE OPEN ROW("") "%s", cases[i].parts);
    EXPECT_ERROR(b, body, cases[i].object, cases[i].message, NULL);
    SDL_free(body);
  }
  // The same of a variable of the sheet.
  EXPECT_ERROR(b, SCORE "[if.222222222c02]\nparent = '000000000v01'\nop = 'test'\n", "222222222c02",
               "inside a variable", NULL);
  bench_close(b);
}

TEST(a_mistake_in_a_later_row_is_said_once) {
  bench *b = bench_open();
  CHECK(!bench_compile(b, SCORE ROW("") DO("1", ADD) ROW_N("2", "on = 'touch'") ROW_N("3", "buzy = 'restart'")
                              ROW_N("4", "on = 'else'\nbuzy = 1")));
  if (b->count != 4) bench_show(b);
  CHECK_INT(b->count, 4); // touch, buzy, "no conditions" above the otherwise, and its buzy.
  bench_close(b);
}

// ---- Conditions that are no yes or no ----

TEST(a_condition_that_is_always_true_is_refused) {
  static const struct {
    const char *fields, *object, *message, *hint;
  } cases[] = {
      {IF("1", "op = 'test'\nvalue = 'score'"), "222222222c01", "`score` is a number", "> 0"},
      {IF("1", "op = 'test'\nnot = true\nvalue = 'score + 1'"), "222222222c01", "is a number", "> 0"},
      {IF("1", "op = 'test'\nvalue = 'open and label'"), "222222222c01", "is a text", "~= \"\""},
      {IF("1", "op = 'test'\nvalue = '(self.position)'"), "222222222c01", "is a vector", "vector.zero"},
      {IF("1", "op = 'test'\nvalue = 'color.red'"), "222222222c01", "is a color", "=="},
      {DO("1", "op = 'wait_until'\nvalue = 'score'"), "222222222a01", "is a number", "> 0"},
      {DO("1", "op = 'log'\ntext = '{not score}'"), "222222222a01", "is a number", "> 0"},
      {DO("1", "op = 'log'\ntext = '{if label then 1 else 2}'"), "222222222a01", "is a text", "~="},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body;
    SDL_asprintf(&body, SCORE OPEN VARIABLE("3", "name = 'label'\nvalue = ''") ROW("") "%s", cases[i].fields);
    EXPECT_ERROR(b, body, cases[i].object, cases[i].message, cases[i].hint);
    SDL_free(body);
  }
  bench_close(b);
}

// ---- Names the generated code calls ----

TEST(a_row_variable_cannot_hide_what_the_actions_call) {
  static const char *const names[] = {"wait",     "wait_until",   "print", "nearest",  "count", "tostring",
                                      "tonumber", "shake_screen", "stamp", "play_now", "log"};
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(names); i++) {
    char *body, hint[40];
    SDL_asprintf(&body, ROW("") LOCAL("9", "name = '%s'\nvalue = 3"), names[i]);
    snprintf(hint, sizeof(hint), "my_%s", names[i]);
    EXPECT_ERROR(b, body, "000000000v09", "the name of a function", hint);
    SDL_free(body);
  }
  // A variable of the sheet is `self.wait`, and a function of an entity is called on one.
  EXPECT_CODE(b, VARIABLE("1", "name = 'wait'\nvalue = 3") ROW("") LOCAL("9", "name = 'say'\nvalue = 3"),
              "wait = 3,");
  bench_close(b);
}

// ---- Texts of other scripts ----

TEST(adding_to_a_text_of_another_script_joins_it) {
  bench *b = bench_open();
  static const char source[] = "local fields = spfx.fields({ label = \"a\", total = 1 })\n"
                               "local M = { fields = fields }\nreturn M\n";
  CHECK(spfx_script_env_set_file(b->env, (spfx_id){4242}, "scripts/player.luau", source, sizeof(source) - 1));
#define OTHER_ADD(value)                                                                                     \
  VARIABLE("1", "name = 'other'\ntype = 'entity'") ROW("") DO("1", "op = 'add'\n" value)
  EXPECT_CODE(b, OTHER_ADD("target = 'other.label'\nvalue = '\"b\"'"),
              "self.other:set(\"label\", self.other:get(\"label\") .. \"b\")");
  EXPECT_CODE(b, OTHER_ADD("target = 'other.total'\nvalue = 2"),
              "self.other:set(\"total\", self.other:get(\"total\") + 2)");
  // One that two scripts declare differently: what is added decides.
  static const char sign[] =
      "local fields = spfx.fields({ label = 1 })\nlocal M = { fields = fields }\nreturn M\n";
  CHECK(spfx_script_env_set_file(b->env, (spfx_id){4343}, "scripts/sign.luau", sign, sizeof(sign) - 1));
  EXPECT_CODE(b, OTHER_ADD("target = 'other.label'\nvalue = '\"b\"'"), ":get(\"label\") .. \"b\")");
  bench_close(b);
}

TEST(names_of_other_scripts_are_kept_until_a_file_changes) {
  bench *b = bench_open();
  static const char first[] =
      "local fields = spfx.fields({ coins = 0 })\nlocal M = { fields = fields }\nreturn M\n";
  static const char second[] =
      "local fields = spfx.fields({ gems = false })\nlocal M = { fields = fields }\nreturn M\n";
  CHECK(spfx_script_env_set_file(b->env, (spfx_id){4242}, "a.luau", first, sizeof(first) - 1));
  bas_arena arena;
  bas_arena_init(&arena, b->env->allocator, 0);
  sht_names names;
  sht_kind kind = SHT_ANY;
  int built[3];
  for (int i = 0; i < 3; i++) {
    if (i == 2)
      CHECK(spfx_script_env_set_file(b->env, (spfx_id){4242}, "a.luau", second, sizeof(second) - 1));
    sht_names_open(&names, b->env, NULL, spfx_id_parse(SHEET_ID), &arena);
    CHECK(sht_other(&names, i == 2 ? "gems" : "coins", &kind));
    CHECK_INT(kind, i == 2 ? SHT_BOOL : SHT_NUMBER);
    CHECK(sht_other(&names, i == 2 ? "coins" : "gems", &kind) == false);
    built[i] = names.fields->built;
    sht_names_free(&names);
  }
  CHECK_INT(built[1], built[0]);
  CHECK_INT(built[2], built[0] + 1);
  bas_arena_free(&arena);
  bench_close(b);
}

// ---- Stopping rows that have rows inside ----

TEST(stopping_a_row_reaches_the_rows_inside) {
  bench *b = bench_open();
#define WAITING(n, parent, fields) ROW_N(n, "parent = '" parent "'\n" fields) IN(n, "do.222222222a0" n, WAITS)
  EXPECT_CODE(b,
              SCORE ROW("") DO("1", WAITS) WAITING("2", ROW_ID, "") WAITING("3", "111111111102", "")
                  ROW_N("4", "") IN("4", "do.222222222a04", STOP(ROW_ID)),
              "    self:stop(\"1111111111r1\")\n"
              "    self:stop(\"111111111102\")\n"
              "    self:stop(\"111111111103\")\n");
  // A row that only has rows inside that wait can be stopped too.
  EXPECT_CODE(b,
              SCORE ROW("") DO("1", ADD) WAITING("2", ROW_ID, "") ROW_N("3", "")
                  IN("3", "do.222222222a03", STOP(ROW_ID)),
              "    self:stop(\"111111111102\")\n");
  EXPECT_CODE(b, SCORE ROW("busy = 'restart'") DO("1", WAITS) WAITING("2", ROW_ID, ""),
              "    self:stop(\"1111111111r1\")\n"
              "    self:stop(\"111111111102\")\n"
              "    self:run_once(\"1111111111r1\", function()\n");
  // From a row inside that waits, the others are stopped and it ends.
  EXPECT_CODE(b,
              SCORE ROW("") DO("1", WAITS) WAITING("2", ROW_ID, "") IN("2", "do.222222222a05", STOP(ROW_ID)),
              "            self:stop(\"1111111111r1\")\n            return\n");
  EXPECT_ERROR(b,
               SCORE ROW("") DO("1", WAITS) WAITING("2", ROW_ID, "busy = 'parallel'") ROW_N("3", "")
                   IN("3", "do.222222222a03", STOP(ROW_ID)),
               "222222222a03", "several times", NULL);
  EXPECT_ERROR(b, SCORE ROW("busy = 'restart'") DO("1", WAITS) WAITING("2", ROW_ID, "busy = 'parallel'"),
               ROW_ID, "can't start over", "`busy`");
  bench_close(b);
}
