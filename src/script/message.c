// Luau's own error messages, said in plain words.
#include "script/script.h"

#include <stdio.h>
#include <stdlib.h>

#define MSG_PARTS 4

// Matches text against a pattern in which each * stands for some text, and copies those parts out.
static bool matches(const char *text, const char *pattern, char parts[MSG_PARTS][80]) {
  int part = 0;
  for (; *pattern; pattern++) {
    if (*pattern != '*') {
      if (*text++ != *pattern) return false;
      continue;
    }
    const char *rest = pattern + 1;
    size_t until = strcspn(rest, "*"), len = strlen(text);
    if (part == MSG_PARTS) return false;
    if (*rest) {
      size_t at = 0;
      while (at + until <= len && strncmp(text + at, rest, until) != 0) at++;
      if (at + until > len) return false;
      len = at;
    }
    snprintf(parts[part++], sizeof(parts[0]), "%.*s", (int)BAS_MIN(len, sizeof(parts[0]) - 1), text);
    text += len;
  }
  return !*text;
}

static const char *type_text(const char *type) {
  static const char *const names[][2] = {
      {"nil", "nothing (nil)"},       {"number", "a number"},    {"string", "a text"},
      {"boolean", "a true or false"}, {"vector", "a vector"},    {"table", "a table"},
      {"function", "a function"},     {"thread", "a coroutine"}, {"Entity", "an entity"},
      {"Color", "a color"},           {"Asset", "an asset"}};
  for (int i = 0; i < BAS_COUNT(names); i++)
    if (!strcmp(type, names[i][0])) return names[i][1];
  return type;
}

static const char *operation_text(const char *operation) {
  static const char *const names[][2] = {{"add", "add"},           {"sub", "subtract"}, {"mul", "multiply"},
                                         {"div", "divide"},        {"idiv", "divide"},  {"mod", "divide"},
                                         {"pow", "raise a power"}, {"unm", "negate"}};
  for (int i = 0; i < BAS_COUNT(names); i++)
    if (!strcmp(operation, names[i][0])) return names[i][1];
  return "calculate";
}

static bool is_nil(const char *type) {
  return !strcmp(type, "nil");
}

static const char hint_nil[] = "Something was never set or was not found. Check it first: `if value then`.";

const char *scr_translate(const char *luau, char *out, size_t size, const char **hint) {
  char p[MSG_PARTS][80];
  *hint = NULL;
  if (matches(luau, "attempt to index * with '*'", p)) {
    snprintf(out, size, "You used `.%s` on something that is %s.", p[1], type_text(p[0]));
    if (is_nil(p[0])) *hint = "Check it first: `if target then`.";
    return "script.index";
  }
  if (matches(luau, "attempt to index * with *", p)) {
    snprintf(out, size, "You used `[...]` with %s on something that is %s.", type_text(p[1]),
             type_text(p[0]));
    if (is_nil(p[0])) *hint = hint_nil;
    return "script.index";
  }
  if (matches(luau, "attempt to perform arithmetic (*) on * and *", p)) {
    snprintf(out, size, "You can't %s %s and %s.", operation_text(p[0]), type_text(p[1]), type_text(p[2]));
    if (is_nil(p[1]) || is_nil(p[2])) *hint = hint_nil;
    return "script.arithmetic";
  }
  if (matches(luau, "attempt to perform arithmetic (*) on *", p)) {
    bool same = strcmp(p[0], "unm") != 0; // Two values of one type are named once.
    if (same)
      snprintf(out, size, "You can't %s %s and %s.", operation_text(p[0]), type_text(p[1]), type_text(p[1]));
    else
      snprintf(out, size, "You can't %s %s.", operation_text(p[0]), type_text(p[1]));
    if (is_nil(p[1])) *hint = hint_nil;
    return "script.arithmetic";
  }
  if (matches(luau, "attempt to call a * value", p)) {
    snprintf(out, size, "You called something that is not a function: it is %s.", type_text(p[0]));
    *hint = "Check the spelling.";
    return "script.call";
  }
  if (matches(luau, "attempt to call missing method '*' of *", p)) {
    snprintf(out, size, "You called `:%s()` on %s, which has no such function.", p[0], type_text(p[1]));
    *hint = "Check the spelling.";
    return "script.call";
  }
  if (matches(luau, "attempt to compare * == *", p) || matches(luau, "attempt to compare * < *", p) ||
      matches(luau, "attempt to compare * <= *", p)) {
    snprintf(out, size, "You can't compare %s with %s.", type_text(p[0]), type_text(p[1]));
    if (is_nil(p[0]) || is_nil(p[1])) *hint = hint_nil;
    return "script.compare";
  }
  if (matches(luau, "attempt to concatenate * with *", p)) {
    snprintf(out, size, "You can't join %s and %s with `..`.", type_text(p[0]), type_text(p[1]));
    *hint = "Write the text as `like {this}`, which takes any value.";
    return "script.join";
  }
  if (matches(luau, "attempt to get length of a * value", p)) {
    snprintf(out, size, "You used `#` on something that is %s.", type_text(p[0]));
    if (is_nil(p[0])) *hint = hint_nil;
    return "script.length";
  }
  if (matches(luau, "attempt to iterate over a * value", p)) {
    snprintf(out, size, "You looped over something that is %s.", type_text(p[0]));
    if (is_nil(p[0])) *hint = hint_nil;
    return "script.loop";
  }
  if (matches(luau, "invalid 'for' * (number expected, got *)", p)) {
    snprintf(out, size, "This `for` loop needs a number for its %s, but got %s.", p[0], type_text(p[1]));
    return "script.loop";
  }
  if (!strcmp(luau, "attempt to modify a readonly table")) {
    snprintf(out, size, "This table is locked: it can't be changed.");
    return "script.read-only";
  }
  if (!strcmp(luau, "table overflow") || !strcmp(luau, "resulting string too large") ||
      !strcmp(luau, "string length overflow")) {
    snprintf(out, size, "This %s would be too large.", luau[0] == 't' ? "table" : "text");
    *hint = "Check the number you gave.";
    return "script.memory";
  }
  if (matches(luau, "stack overflow*", p) || !strcmp(luau, "C stack overflow")) {
    snprintf(out, size, "A function kept calling itself and never stopped.");
    *hint = "Give it a case in which it returns without calling itself.";
    return "script.recursion";
  }
  if (!strcmp(luau, "attempt to yield across metamethod/C-call boundary")) {
    snprintf(out, size, "You can't wait inside this function.");
    *hint = "Start a sequence with `self:run`.";
    return "script.wait";
  }
  if (matches(luau, "invalid argument #* to '*' (* expected, got *)", p)) {
    snprintf(out, size, "`%s` needs %s as value %s, but got %s.", p[1], type_text(p[2]), p[0],
             type_text(p[3]));
    return "script.argument";
  }
  if (matches(luau, "missing argument #* to '*' (* expected)", p)) {
    snprintf(out, size, "`%s` needs %s as value %s, but got nothing.", p[1], type_text(p[2]), p[0]);
    return "script.argument";
  }
  snprintf(out, size, "%s", luau);
  return "script.error";
}
