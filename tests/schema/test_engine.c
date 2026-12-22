// What a schema must not do to the engine it becomes part of: take a name that is taken, or leave its files
// behind when it goes.
#include "schema/helpers.h"

// ---- Function names and ranges ----

TEST(a_function_name_is_taken_once_across_files) {
  bas_arena arena = new_arena();
  const char *first = "schema = 1\n[function.shake]\nc = \"spfx_one\"\n";
  const char *second = "schema = 1\n[function.shake]\nc = \"spfx_two\"\n";
  gen_input inputs[] = {{"two.toml", second, strlen(second)}, {"one.toml", first, strlen(first)}};
  problems p = {0};
  gen_outputs outputs;
  CHECK(!gen_generate(&arena, inputs, 2, sink_of(&p), &outputs));
  CHECK_INT(p.count, 1);
  CHECK_STR(p.code, "schema.duplicate");
  CHECK_STR(p.path, "two.toml");
  CHECK_INT(p.line, 2);
  CHECK_HAS(p.message, "'shake'");
  CHECK_HAS(p.message, "one.toml line 2");
  bas_arena_free(&arena);
}

// A parameter is never left out, so it has no default that its range would have to hold.
TEST(a_parameter_may_have_a_range_without_zero) {
  bas_arena arena = new_arena();
  problems p = {0};
  gen_outputs outputs;
  CHECK(generate_text(&arena, "one.toml",
                      "schema = 1\n[function.shake]\nc = \"spfx_shake\"\nparams = [{ name = \"strength\", "
                      "type = \"f32\", range = [0.1, 1] }]\n",
                      &outputs, &p));
  CHECK_INT(p.count, 0);
  bas_arena_free(&arena);
}
