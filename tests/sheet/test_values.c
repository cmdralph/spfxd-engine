// Values a person types: how names are written in Luau, and what is refused.
#include "support.h"

#include <SDL3/SDL.h>

#define VALUES                                                                                               \
  SCORE VARIABLE("2", "name = 'home'\nvalue = [1, 2]") VARIABLE("3", "name = 'open'\nvalue = false")         \
      VARIABLE("4", "name = 'title'\nvalue = 'hi'") VARIABLE("5", "name = 'other'\ntype = 'entity'")

// A sheet with one condition or action of the ID 222222222a01.
static char *one_block(const char *kind, const char *op, const char *key, const char *value) {
  char *body;
  SDL_asprintf(&body, "%s%s[%s.222222222a01]\nparent = \"%s\"\nop = '%s'\n%s = '''%s'''\n", VALUES, ROW(""),
               kind, ROW_ID, op, key, value);
  return body;
}

TEST(names_are_written_as_luau_needs_them) {
  static const struct {
    const char *typed, *code;
  } cases[] = {
      // Variables, the entity itself and what it has.
      {"score", "self.score"},
      {"self.score", "self.score"},
      {"score+1", "self.score + 1"},
      {"self.position", "self.entity.position"},
      {"self.x", "self.entity.x"},
      {"self.sprite.frame", "self.sprite.frame"},
      {"other.name", "self.other.name"},
      {"other:has('player')", "self.other:has(\"player\")"},
      {"self:has('player')", "self.entity:has(\"player\")"},
      {"self", "self.entity"},
      // The same letters elsewhere are left alone.
      {"'score is ' .. score", "\"score is \" .. self.score"},
      {"'self.x'", "\"self.x\""},
      // Libraries and functions of the engine.
      {"math.max(score, 0)", "math.max(self.score, 0)"},
      {"math.pi * 2", "math.pi * 2"},
      {"count('coin')", "count(\"coin\")"},
      {"nearest('coin', self.position)", "nearest(\"coin\", self.entity.position)"},
      {"vector.create(score, 1)", "vector.create(self.score, 1)"},
      {"color.red", "color.red"},
      // Spaces, brackets and operators.
      {"  ( score )  ", "(self.score)"},
      {"not open", "not self.open"},
      {"- -score", "-(-self.score)"},
      {"(score+1)*2", "(self.score + 1) * 2"},
      {"score == 1 and open", "self.score == 1 and self.open"},
      {"if open then 1 else 2", "if self.open then 1 else 2"},
      {"0x10", "0x10"},
      // Whether there is an entity.
      {"if other then 1 else 2", "if self.other.alive then 1 else 2"},
      {"not other", "not self.other.alive"},
      {"not (open and other)", "not (self.open and self.other.alive)"},
      {"other and score", "self.other.alive and self.score"},
      {"other or self", "if self.other.alive then self.other else self.entity"},
      {"other == nil", "not self.other.alive"},
      {"nil ~= other", "self.other.alive"},
      {"other == self", "self.other == self.entity"},
      {"[[two\nlines]]", "\"two\\nlines\""},
      {"dt * 2", "dt * 2"},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char typed[128], line[128];
    snprintf(typed, sizeof(typed), "print(%s)", cases[i].typed);
    snprintf(line, sizeof(line), "    print(%s)\n", cases[i].code);
    char *body = one_block("do", "script", "call", typed);
    EXPECT_CODE(b, body, line);
    SDL_free(body);
  }
  bench_close(b);
}

TEST(only_one_known_expression_is_accepted) {
  static const struct {
    const char *typed, *message, *hint;
  } cases[] = {
      // More, less or something else than one value.
      {"", "", NULL},
      {"score score", "more than one value", NULL},
      {"score score score", "more than one value", NULL},
      {"score )", "more than one value", NULL},
      {"score ;", "more than one value", NULL},
      {"score --[[", "", NULL},
      {"score; os.exit()", "", NULL},
      {"score) print(1", "", NULL},
      {"score end) os.exit() (function() return 1", "", NULL},
      {"score = 5", "", "=="},
      {"(score", "", NULL},
      {"\"open", "", NULL},
      {"return 1", "", NULL},
      {"while true do end", "", NULL},
      {"function() end", "", NULL},
      {"(function() while true do end end)()", "", NULL},
      {"{1, 2}[1]", "", NULL},
      {"score :: any", "", NULL},
      {"...", "", NULL},
      // Names.
      {"scor", "scor", "score"},
      {"self.scor", "scor", "score"},
      {"self.spritee.frame", "spritee", "sprite"},
      {"self.sprite.fram", "fram", "frame"},
      {"mat.max(1, 2)", "mat", "math"},
      {"math.mx(1, 2)", "mx", "max"},
      {"cuont('coin')", "cuont", "count"},
      {"os.exit()", "os", NULL},
      {"_G", "_G", NULL},
      {"getfenv()", "getfenv", NULL},
      {"setmetatable(self, self)", "setmetatable", NULL},
      {"loadstring('x')", "loadstring", NULL},
      {"self.__index", "__index", NULL},
      {"require('x')", "require", NULL},
      {"wait(1)", "wait", NULL},
      {"game.coins", "game", NULL},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body = one_block("if", "test", "value", cases[i].typed);
    EXPECT_ERROR(b, body, "222222222a01", cases[i].message, cases[i].hint);
    CHECK(b->seen[0].message[0]);
    SDL_free(body);
  }
  bench_close(b);
}

TEST(enormous_and_deep_values_are_refused) {
  static const struct {
    const char *part, *end;
    int count;
  } cases[] = {
      {"score + ", "1", 1000}, // 8000 letters.
      {"score + ", "1", 500},  // Few enough letters, but 500 values inside each other.
      {"(", "1", 3000},        // Never closed.
      {"-", "1", 4000},        // Deep without brackets.
      {"not ", "open", 1000},  {"{", "1", 3000}, {"score.", "x", 600}, {"f(", "1", 1500},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    size_t length = strlen(cases[i].part);
    char *value = SDL_calloc(1, length * (size_t)cases[i].count + 8), *at = value;
    for (int k = 0; k < cases[i].count; k++, at += length) memcpy(at, cases[i].part, length);
    strcpy(at, cases[i].end);
    char *body = one_block("if", "test", "value", value);
    EXPECT_ERROR(b, body, "222222222a01", "", NULL);
    CHECK(b->seen[0].message[0] && strlen(b->seen[0].message) < 600);
    SDL_free(body);
    SDL_free(value);
  }
  bench_close(b);
}

TEST(plain_values_need_no_quotes) {
  bench *b = bench_open();
#define SET(value) VALUES ROW("") DO("1", "op = 'set'\ntarget = 'score'\nvalue = " value)
  EXPECT_CODE(b, SET("5"), "    self.score = 5\n");
  EXPECT_CODE(b, SET("-2.5"), "    self.score = -2.5\n");
  EXPECT_CODE(b, SET("+7"), "    self.score = 7\n");
  EXPECT_CODE(b, SET("1_000"), "    self.score = 1000\n");
  EXPECT_CODE(b, SET("0o17"), "    self.score = 15\n");
  EXPECT_CODE(b, VALUES ROW("") DO("1", "op = 'set'\ntarget = 'open'\nvalue = true"),
              "    self.open = true\n");
  EXPECT_CODE(b, VALUES ROW("") DO("1", "op = 'set'\ntarget = 'home'\nvalue = [1, 2.5]"),
              "    self.home = vector.create(1, 2.5)\n");
  EXPECT_ERROR(b, SET("inf"), "222222222a01", "`value`", "quotes");
  EXPECT_ERROR(b, SET("['a']"), "222222222a01", "`value`", "quotes");
  EXPECT_ERROR(b, SET("2026-01-01"), "222222222a01", "`value`", "quotes");
  bench_close(b);
}

TEST(only_things_that_can_be_set_are_targets) {
  bench *b = bench_open();
#define TARGET(target, value) VALUES ROW("") DO("1", "op = 'set'\ntarget = '" target "'\nvalue = '" value "'")
  EXPECT_CODE(b, TARGET("self.x", "3"), "    self.entity.x = 3\n");
  EXPECT_CODE(b, TARGET("self.sprite.flip_x", "true"), "    self.sprite.flip_x = true\n");
  EXPECT_CODE(b, TARGET("other.position", "home"), "    self.other.position = self.home\n");
  EXPECT_CODE(b, TARGET("other", "self"), "    self.other = self.entity\n");
  EXPECT_ERROR(b, TARGET("5", "3"), "222222222a01", "5", NULL);
  EXPECT_ERROR(b, TARGET("score + 1", "3"), "222222222a01", "score + 1", NULL);
  EXPECT_ERROR(b, TARGET("count(\"coin\")", "3"), "222222222a01", "", NULL);
  EXPECT_ERROR(b, TARGET("self", "3"), "222222222a01", "", NULL);
  EXPECT_ERROR(b, TARGET("math.pi", "3"), "222222222a01", "", NULL);
  EXPECT_ERROR(b, TARGET("dt", "3"), "222222222a01", "", NULL);
  bench_close(b);
}

TEST(a_text_can_insert_values) {
  static const struct {
    const char *text, *code;
  } cases[] = {
      {"hello", "print(\"hello\")"},
      {"", "print(\"\")"},
      {"{score} of 7", "print(`{self.score} of 7`)"},
      {"{ score+1 }", "print(`{self.score + 1}`)"},
      {"a \"b\" \\ c", "print(\"a \\\"b\\\" \\\\ c\")"},
      {"{{score}}", "print(\"{score}\")"},
      {"{{{score}}}", "print(`\\{{self.score}}`)"},
      {"`{score}`", "print(`\\`{self.score}\\``)"},
      {"{if open then \"}\" else \"x\"}", "print(`{if self.open then \"}\" else \"x\"}`)"},
      // One that closes nothing is just a letter.
      {"score}", "print(\"score}\")"},
      {"{{score}", "print(\"{score}\")"},
      {"{{1}[1]}", "print(\"{1}[1]}\")"}, // Two brackets are always one letter.
      {"{ {1} }", "print(`{({ 1 })}`)"},
      {"two\nlines", "print(\"two\\nlines\")"},
      {"\xc3\xa9t\xc3\xa9", "print(\"\xc3\xa9t\xc3\xa9\")"},
  };
  static const char *const wrong[] = {"{score", "{}", "{scor}", "{score; print(1)}"};
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body = one_block("do", "log", "text", cases[i].text);
    EXPECT_CODE(b, body, cases[i].code);
    SDL_free(body);
  }
  for (int i = 0; i < BAS_COUNT(wrong); i++) {
    char *body = one_block("do", "log", "text", wrong[i]);
    EXPECT_ERROR(b, body, "222222222a01", "", NULL);
    CHECK(b->seen[0].message[0]);
    SDL_free(body);
  }
  bench_close(b);
}
