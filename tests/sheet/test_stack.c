// A value is read by recursion. However deeply someone nests it, it must not use up the stack of the program.
#include "script_run/small_stack.h"
#include "sheet/support.h"

typedef struct deep_value {
  const char *open, *middle, *close;
} deep_value;

static const deep_value shapes[] = {
    {"(", "1", ")"},
    {"{", "1", "}"},
    {"-", "1", ""},
    {"not ", "true", ""},
    {"math.abs(", "1", ")"},
    {"1 + ", "1", ""},
    {"2 ^ ", "1", ""},
    {"\"a\" .. ", "\"b\"", ""},
    {"1 < (", "2", ")"},
    {"self", "", ".x"},
    {"score", "", "()"},
    {"score", "", "[1]"},
    {"`{", "1", "}`"},
    {"function() return ", "1", " end"},
    {"if true then 1 else ", "1", ""},
};

typedef struct deep_work {
  bench *b;
  const char *body;
  bool compiled;
} deep_work;

static void compile(void *user) {
  deep_work *work = user;
  work->compiled = bench_compile(work->b, work->body);
}

TEST(a_deeply_nested_value_spares_the_stack) {
  bench *b = bench_open();
  static const size_t sizes[] = {60, 130, 1000, SHT_MAX_VALUE};
  static char value[SHT_MAX_VALUE + 64], body[2 * sizeof(value)];
  int refused = 0;
  for (int i = 0; i < BAS_COUNT(shapes); i++) {
    for (int k = 0; k < BAS_COUNT(sizes); k++) {
      const deep_value *s = &shapes[i];
      size_t levels = (sizes[k] - strlen(s->middle)) / (strlen(s->open) + strlen(s->close));
      size_t used = 0;
      for (size_t n = 0; n < levels; n++) used += SDL_strlcpy(value + used, s->open, sizeof(value) - used);
      used += SDL_strlcpy(value + used, s->middle, sizeof(value) - used);
      for (size_t n = 0; n < levels; n++) used += SDL_strlcpy(value + used, s->close, sizeof(value) - used);
      snprintf(body, sizeof(body),
               SCORE ROW("on = 'start'") DO("1", "op = 'set'\ntarget = 'score'\nvalue = '%s'"), value);
      bench_forget(b);
      deep_work work = {b, body, false};
      on_small_stack(compile, &work);
      if (!work.compiled) CHECK(b->count > 0); // It says why.
      refused += !work.compiled;
    }
  }
  CHECK(refused > 0 && refused < BAS_COUNT(shapes) * BAS_COUNT(sizes));
  bench_close(b);
}
