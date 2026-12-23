// Reading declared fields from the syntax tree.
#include "support.h"

#include <SDL3/SDL.h>
#include <spfx/tools/document.h>

static const spfx_script_declared_field *field(const spfx_script_declaration *d, const char *name) {
  static const spfx_script_declared_field none = {.name = "(missing)"};
  for (size_t i = 0; d && i < d->field_count; i++)
    if (!strcmp(d->fields[i].name, name)) return &d->fields[i];
  test_fail(__FILE__, __LINE__, "there's no field \"%s\"", name);
  return &none;
}

TEST(every_kind_of_field) {
  fixture *f = fixture_open();
  char *source = load_file("script_tools/scripts/walker.luau", NULL);
  const spfx_script_declaration *d = fixture_declare(f, source);
  CHECK_INT(d->field_count, 13); // Neither the state nor the component.
  CHECK_INT(d->order, -5);
  CHECK_INT(d->need_count, 1);
  CHECK_STR(d->needs[0], "sprite");

  const spfx_script_declared_field *x = field(d, "speed");
  CHECK_INT(x->kind, SPFX_KIND_F64);
  CHECK_NEAR(x->number[0], 6, 0);
  CHECK_NEAR(x->min, 0, 0);
  CHECK_NEAR(x->max, 20, 0);
  CHECK_STR(x->unit, "m/s");
  CHECK_STR(x->doc, "How fast it walks. Zero stands still.");
  CHECK_INT(x->line, 8);
  x = field(d, "lives");
  CHECK_INT(x->kind, SPFX_KIND_I32);
  CHECK_NEAR(x->max, 9, 0);
  CHECK(!x->doc && !x->unit && !x->was);
  x = field(d, "awake");
  CHECK_INT(x->kind, SPFX_KIND_BOOL);
  CHECK_NEAR(x->number[0], 1, 0);
  x = field(d, "title");
  CHECK_INT(x->kind, SPFX_KIND_STRING);
  CHECK_STR(x->text, "walker");
  CHECK_INT(x->capacity, 128);
  CHECK_INT(field(d, "note")->capacity, 300);
  x = field(d, "mode");
  CHECK_INT(x->kind, SPFX_KIND_ENUM);
  CHECK_INT(x->choice_count, 3);
  CHECK_STR(x->choices[2], "in the air");
  x = field(d, "home");
  CHECK_INT(x->kind, SPFX_KIND_VEC3);
  CHECK(x->number[0] == 1 && x->number[1] == 2 && x->number[2] == 0);
  x = field(d, "tint");
  CHECK_INT(x->kind, SPFX_KIND_COLOR);
  CHECK_NEAR(x->number[1], 0x88 / 255.0, 1e-12);
  CHECK_NEAR(x->number[3], 1, 0);
  CHECK_INT(field(d, "target")->kind, SPFX_KIND_ENTITY);
  x = field(d, "picture");
  CHECK_INT(x->kind, SPFX_KIND_ASSET);
  CHECK_STR(x->asset_kind, "image");
  CHECK_INT(x->asset.value, 77);
  CHECK_INT(field(d, "air_time")->flags, SPFX_FIELD_HIDDEN);
  CHECK_INT(field(d, "clicks")->flags, SPFX_FIELD_HIDDEN | SPFX_FIELD_NO_SAVE);
  CHECK_INT(field(d, "clicks")->kind, SPFX_KIND_I32);
  CHECK_STR(field(d, "reach")->was, "range");
  CHECK_NEAR(field(d, "reach")->number[0], 4.5, 0);
  SDL_free(source);
  fixture_close(f);
}

TEST(other_ways_to_write_values) {
  fixture *f = fixture_open();
  const spfx_script_declaration *d = fixture_declare(
      f, FIELDS("a = -2, b = (3), c = vector.zero, d = vector.one, e = color.yellow, f = color.rgb(0, 0.5, "
                "1, 0.25),\n"
                "g = color.hex('#FF000080'), h = [[long]], i = 0x10, j = 'x' :: string, k = spfx.image(),\n"
                "l = spfx.int(1, 1), m = vector.create(1, -2), n = -0"));
  CHECK_INT(d->field_count, 14);
  CHECK_NEAR(field(d, "a")->number[0], -2, 0);
  CHECK_NEAR(field(d, "b")->number[0], 3, 0);
  CHECK_NEAR(field(d, "c")->number[0], 0, 0);
  CHECK_NEAR(field(d, "d")->number[2], 1, 0);
  CHECK_NEAR(field(d, "e")->number[1], 1, 0);
  CHECK_NEAR(field(d, "f")->number[3], 0.25, 0);
  CHECK_NEAR(field(d, "g")->number[3], 128 / 255.0, 1e-12);
  CHECK_STR(field(d, "h")->text, "long");
  CHECK_NEAR(field(d, "i")->number[0], 16, 0);
  CHECK_STR(field(d, "j")->text, "x");
  CHECK_INT(field(d, "k")->asset.value, 0);
  CHECK_NEAR(field(d, "l")->min, 1, 0);
  CHECK_NEAR(field(d, "l")->max, 2147483647, 0);
  CHECK_NEAR(field(d, "m")->number[1], -2, 0);
  CHECK(!signbit(field(d, "n")->number[0]));
  fixture_close(f);
}

TEST(comments_become_tooltips) {
  fixture *f = fixture_open();
  const spfx_script_declaration *d = fixture_declare(f, FIELDS("-- Not this one.\n"
                                                               "\n"
                                                               "--   First.  \n"
                                                               "--[[ Second. ]]\n"
                                                               "--[==[Third.]==]\n"
                                                               "a = 1, -- not this either\n"
                                                               "b = 2, c = 3,\n"
                                                               "--\n"
                                                               "d = 4,\r\n"
                                                               "-- Windows.\r\n"
                                                               "e = 5,"));
  CHECK_STR(field(d, "a")->doc, "First. Second. Third.");
  CHECK(!field(d, "b")->doc);
  CHECK(!field(d, "c")->doc);
  CHECK(!field(d, "d")->doc);
  CHECK_STR(field(d, "e")->doc, "Windows.");
  CHECK_INT(field(d, "a")->line, 7);
  fixture_close(f);
}

TEST(rejected_forms_name_their_line) {
  static const struct {
    const char *body;
    int line;
    const char *message;
  } wrong[] = {
      {"a = 1,\nb = 2 * 3", 3, "\"b\" doesn't start as a plain value"},
      {"a = START", 2, "\"a\" doesn't start as a plain value"},
      {"a = function() end", 2, "plain value"},
      {"a = {}", 2, "plain value"},
      {"a = `x{1}`", 2, "plain value"},
      {"a = nil", 2, "can't start as nil"},
      {"a = 1e999", 2, "plain value"},
      {"a = '\\xff'", 2, "plain value"},
      {"a = 'x\\0y'", 2, "plain value"},
      {"5", 2, "needs a name"},
      {"['a'] = 5", 2, "needs a name"},
      {"Speed = 5", 2, "\"Speed\" can't be the name of a field"},
      {"entity = 5", 2, "already means something"},
      {"disabled = true", 2, "already means something"},
      {"spfx_a = 5", 2, "already means something"},
      {"a = 1,\na = 2", 3, "two fields named \"a\""},
      {"a = 1,\na = spfx.state(1)", 3, "two fields named \"a\""},
      {"a = spfx.range(1)", 2, "Write this as spfx.range("},
      {"a = spfx.range(1, 0, 2, 3)", 2, "Write this as spfx.range("},
      {"a = spfx.range(1, 5, 5)", 2, "range of \"a\" is empty"},
      {"a = spfx.range(9, 0, 5)", 2, "outside its own range"},
      {"a = spfx.int(1.5)", 2, "whole numbers"},
      {"a = spfx.int(3000000000)", 2, "whole numbers"},
      {"a = spfx.int()", 2, "Write this as spfx.int("},
      {"a = spfx.text('abc', 3)", 2, "there's room for 2 bytes"},
      {"a = spfx.text('abc', 5000)", 2, "from 2 to 4096"},
      {"a = spfx.text('abc')", 2, "Write this as spfx.text("},
      {"a = spfx.choice()", 2, "Write this as spfx.choice("},
      {"a = spfx.choice('x', 'x')", 2, "the choice \"x\" twice"},
      {"a = spfx.choice('x', '')", 2, "from 1 to 64 bytes"},
      {"a = spfx.choice('x', 2)", 2, "Write this as spfx.choice("},
      {"a = spfx.image(5)", 2, "Write this as spfx.image("},
      {"a = spfx.image('@nonsense')", 2, "\"@nonsense\" doesn't refer to an image."},
      {"a = spfx.image('@')", 2, "doesn't refer to an image."},
      {"a = spfx.image('@4kdjwbhp1g20#4c0nv7hg2m5t')", 2, "doesn't refer to an image."},
      {"a = spfx.entity(5)", 2, "Write this as spfx.entity()"},
      {"a = color.rgb(255, 0, 0)", 2, "go from 0 to 1"},
      {"a = color.rgb(1, 0)", 2, "Write this as color.rgb("},
      {"a = color.hex('ff0000')", 2, "Write this as color.hex("},
      {"a = color.hex('#ff00zz')", 2, "Write this as color.hex("},
      {"a = color.pink", 2, "plain value"},
      {"a = vector.create(1)", 2, "Write this as vector.create("},
      {"a = vector.create(1e39, 0, 0)", 2, "too large for a vector"},
      {"a = spfx.hidden()", 2, "Write this as spfx.hidden(value)"},
      {"a = spfx.was('a', 1)", 2, "can't be an earlier name"},
      {"a = spfx.was('A', 1)", 2, "can't be an earlier name"},
      {"a = spfx.was('b', spfx.was('c', 1))", 2, "Write this as spfx.was("},
      {"b = 1,\na = spfx.was('b', 1)", 3, "there still is a field"},
      {"a = spfx.hidden(spfx.state(1))", 2, "can't be inside another"},
      {"a = spfx.state()", 2, "Write this as spfx.state(value)"},
      {"a = spfx.rnge(1, 0, 2)", 2, "There's no spfx.rnge"},
      {"a = spfx.range", 2, "needs its values in brackets"},
      {"a = spfx.sound('x.wav')", 2, "isn't available yet"},
      {"a = spfx.prefab('x')", 2, "isn't available yet"},
      {"a = spfx.synced(1)", 2, "isn't available yet"},
      {"a = spfx.fields({})", 2, ""},
      {"a = spfx.need.sprit", 2, "no component called \"sprit\""},
      {"a = spfx.need.transform", 2, "no component called \"transform\""},
      {"a = spfx.need", 2, "Say which component"},
      {"a = spfx.hidden(spfx.need.sprite)", 2, "isn't a value"},
      {"a = spfx.text('', 4000), b = spfx.text('', 4000)", 0, "more than 4096 bytes"},
  };
  fixture *f = fixture_open();
  for (int i = 0; i < BAS_COUNT(wrong); i++) {
    char source[512];
    SDL_snprintf(source, sizeof(source), FIELDS("%s"), wrong[i].body);
    spfx_bytes payload = fixture_compile(f, source);
    CHECK(!payload.len);
    EXPECT_FIRST(f, source, wrong[i].line, wrong[i].message);
    CHECK_INT(f->seen[0].severity, SPFX_ERROR);
    CHECK_STR(f->seen[0].path, "scripts/test.luau");
    CHECK_INT(f->seen[0].asset.value, SCRIPT_ID.value);
    CHECK(f->seen[0].line == 0 || f->seen[0].column > 0);
  }
  fixture_close(f);
}

TEST(misspelled_names_get_a_suggestion) {
  fixture *f = fixture_open();
  CHECK(!fixture_compile(f, FIELDS("a = spfx.rnge(1, 0, 2)")).len);
  CHECK_STR(f->seen[0].hint, "Did you mean spfx.range?");
  CHECK(!fixture_compile(f, FIELDS("a = spfx.need.robotarm")).len);
  CHECK_STR(f->seen[0].hint, "Did you mean spfx.need.robot_arm?");
  fixture_close(f);
}

TEST(the_declaration_stands_once_at_the_top) {
  fixture *f = fixture_open();
  const char *inside = "local M = {}\nfunction M.start(self)\n  local f = spfx.fields({})\nend\nreturn M\n";
  CHECK(!fixture_compile(f, inside).len);
  EXPECT_FIRST(f, inside, 3, "at the top of the file");
  const char *twice = "local a = spfx.fields({})\nlocal b = spfx.fields({})\nreturn { fields = a }\n";
  CHECK(!fixture_compile(f, twice).len);
  EXPECT_FIRST(f, twice, 2, "only once");
  const char *variable = "local t = {}\nlocal a = spfx.fields(t)\nreturn { fields = a }\n";
  CHECK(!fixture_compile(f, variable).len);
  EXPECT_FIRST(f, variable, 2, "one table written out");
  const char *shadowed = "local spfx = { fields = function(t: any) return t end }\n"
                         "local a = spfx.fields({ x = 2 * 2 })\nreturn { fields = a }\n";
  spfx_bytes payload = fixture_compile(f, shadowed); // Another spfx, so nothing is declared.
  CHECK(payload.len > 0);
  spfx_script_free(f->env, payload);
  fixture_close(f);
}

TEST(the_module_table_and_its_order) {
  fixture *f = fixture_open();
  CHECK_INT(fixture_declare(f, "return { order = 7 }\n")->order, 7);
  CHECK_INT(fixture_declare(f, "local M = {}\nM.order = 8\nreturn M\n")->order, 8);
  CHECK_INT(fixture_declare(f, "local N = { order = 9 }\nlocal M = {}\nreturn M\n")->order, 0);
  const char *fraction = "local M = { order = 1.5 }\nreturn M\n";
  CHECK(!fixture_compile(f, fraction).len);
  EXPECT_FIRST(f, fraction, 1, "whole number");
  CHECK(!fixture_compile(f, "local M = {}\n").len);
  EXPECT_FIRST(f, "no return", 2, "doesn't return its table");
  CHECK(!fixture_compile(f, "return 5\n").len);
  EXPECT_FIRST(f, "return 5", 1, "doesn't return its table");
  CHECK(!fixture_compile(f, "").len);
  EXPECT_FIRST(f, "(empty)", 1, "doesn't return its table");
  fixture_close(f);
}

TEST(fields_survive_an_error_in_a_function) {
  fixture *f = fixture_open();
  const char *source = "local fields = spfx.fields({\n  speed = 4,\n})\nlocal M = { fields = fields }\n"
                       "function M.tick(self, dt)\n  if x the\n  self.\nend\nreturn M\n";
  const spfx_script_declaration *d = fixture_declare(f, source);
  CHECK_INT(d->field_count, 1);
  CHECK_NEAR(field(d, "speed")->number[0], 4, 0);
  CHECK(spfx_script_declare_type(f->env, SCRIPT_ID, f->registry) != 0);
  CHECK(!spfx_script_compile(f->env, SCRIPT_ID, false).len);
  EXPECT_FIRST(f, source, 6, "Expected 'then'");
  CHECK_INT(f->count, 1); // Only the first: it causes the others.
  CHECK_STR(f->seen[0].code, "script.syntax");
  // An error inside the declaration leaves nothing to rely on.
  d = fixture_declare(f, "local fields = spfx.fields({\n  a = 4,\n  b = ,\n})\nreturn { fields = fields }\n");
  CHECK(d != NULL);
  CHECK_INT(spfx_script_declare_type(f->env, SCRIPT_ID, f->registry), 0);
  fixture_close(f);
}

TEST(a_missing_image_is_only_a_warning) {
  fixture *f = fixture_open();
  spfx_bytes payload = fixture_compile(f, FIELDS("a = spfx.image('art/hreo.png')"));
  CHECK(payload.len > 0);
  CHECK_INT(f->count, 1);
  CHECK_INT(f->seen[0].severity, SPFX_WARNING);
  EXPECT_FIRST(f, "", 2, "There's no file \"art/hreo.png\"");
  spfx_script_free(f->env, payload);
  fixture_close(f);
}

TEST(files_are_replaced_and_removed) {
  fixture *f = fixture_open();
  spfx_id other = {5};
  CHECK(!spfx_script_declared(f->env, SCRIPT_ID));
  CHECK_INT(fixture_declare(f, FIELDS("a = 1"))->field_count, 1);
  CHECK(spfx_script_env_set_file(f->env, other, "b.luau", "return {}", 9));
  CHECK_INT(fixture_declare(f, FIELDS("a = 1, b = 2"))->field_count, 2);
  CHECK_INT(spfx_script_declared(f->env, other)->field_count, 0);
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, NULL, NULL, 0));
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, NULL, NULL, 0)); // Already gone.
  CHECK(!spfx_script_declared(f->env, SCRIPT_ID));
  CHECK(spfx_script_declared(f->env, other) != NULL);
  CHECK(!spfx_script_compile(f->env, SCRIPT_ID, false).len);
  EXPECT_FIRST(f, "", 0, "no script with this ID");
  CHECK(!spfx_script_env_set_file(f->env, (spfx_id){0}, "a.luau", "", 0));
  CHECK(!spfx_script_env_set_file(f->env, SCRIPT_ID, NULL, "", 0));
  CHECK(!spfx_script_env_set_file(f->env, SCRIPT_ID, "a.luau", "", SCT_MAX_SOURCE + 1));
  fixture_close(f);
}

TEST(too_many_fields_are_refused) {
  fixture *f = fixture_open();
  for (int count = 253; count <= 254; count++) {
    char source[8192] = "return { fields = nil }";
    size_t at = (size_t)SDL_snprintf(source, sizeof(source), "local fields = spfx.fields({\n");
    for (int i = 0; i < count; i++)
      at += (size_t)SDL_snprintf(source + at, sizeof(source) - at, "f%d = true,\n", i);
    SDL_snprintf(source + at, sizeof(source) - at, "})\nreturn { fields = fields }\n");
    spfx_bytes payload = fixture_compile(f, source);
    CHECK_INT(payload.len > 0, count == 253);
    if (count == 254) EXPECT_FIRST(f, "254 fields", 255, "at most 253 fields");
    if (count == 253) CHECK(spfx_script_declare_type(f->env, SCRIPT_ID, f->registry) != 0);
    spfx_script_free(f->env, payload);
  }
  fixture_close(f);
}

TEST(a_comment_line_with_a_hole_is_the_sentence) {
  fixture *f = fixture_open();
  const spfx_script_declaration *d = fixture_declare(f, FIELDS("-- How high the fox jumps.\n"
                                                               "-- Jumps {} high.\n"
                                                               "jump_height = 2,\n"
                                                               "-- From {} to {}\n"
                                                               "a = 1,\n"
                                                               "--[[ Runs at {}\n"
                                                               "  and tires. ]]\n"
                                                               "b = 1,\n"
                                                               "-- Only {}.\n"
                                                               "c = 1,"));
  CHECK_STR(field(d, "jump_height")->doc, "How high the fox jumps.");
  CHECK_STR(field(d, "jump_height")->says, "Jumps {} high");
  CHECK_STR(field(d, "a")->doc, "From {} to {}"); // Two holes: just text.
  CHECK(!field(d, "a")->says);
  CHECK_STR(field(d, "b")->says, "Runs at {}");
  CHECK_STR(field(d, "b")->doc, "and tires.");
  CHECK_STR(field(d, "c")->says, "Only {}");
  CHECK(!field(d, "c")->doc);
  fixture_close(f);
}

TEST(an_image_can_be_named_by_reference) {
  fixture *f = fixture_open();
  spfx_ref ref;
  CHECK(spfx_ref_parse("@4kdjwbhp1g20", &ref));
  const char *source =
      FIELDS("a = spfx.image('@4kdjwbhp1g20'), b = spfx.image('@4kdjwbhp1g20:tiles/3 hero')");
  spfx_bytes payload = fixture_compile(f, source);
  CHECK(payload.len > 0);
  CHECK_INT(f->count, 0); // The project's paths aren't asked, so nothing is missing.
  const spfx_script_declaration *d = spfx_script_declared(f->env, SCRIPT_ID);
  CHECK_INT(field(d, "a")->asset.value, ref.asset.value);
  CHECK_INT(field(d, "b")->asset.value, spfx_id_derive_name(ref.asset, "tiles/3").value);
  spfx_script_free(f->env, payload);
  fixture_close(f);
}
