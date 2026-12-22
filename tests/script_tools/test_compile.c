// Payloads: what they hold, that they are always the same, and what is refused.
#include "support.h"

#include "script/script.h"

#include <SDL3/SDL.h>

static spfx_script_field field_named(const scr_blob *blob, const char *name) {
  for (uint32_t i = 0; i < blob->field_count; i++) {
    spfx_script_field field = scr_blob_field(blob, i);
    if (!strcmp(scr_blob_string(blob, field.name), name)) return field;
  }
  test_fail(__FILE__, __LINE__, "there's no field \"%s\"", name);
  return (spfx_script_field){0};
}

TEST(a_payload_holds_the_declaration) {
  fixture *f = fixture_open();
  char *source = load_file("script_tools/scripts/walker.luau", NULL);
  spfx_bytes payload = fixture_compile(f, source);
  CHECK_INT(f->count, 0);
  CHECK(spfx_script_blob_check(payload, fixture_sink(f)));
  scr_blob blob;
  CHECK(scr_blob_open(payload, fixture_sink(f), &blob));
  CHECK_INT(blob.info.script.value, SCRIPT_ID.value);
  CHECK_INT(blob.info.order, -5);
  CHECK_STR(blob.path, "scripts/test.luau");
  CHECK_INT(blob.flags, 0);
  CHECK_INT(blob.field_count, 13);
  CHECK_INT(blob.need_count, 1);
  CHECK_STR(scr_blob_need(&blob, 0), "sprite");
  CHECK_INT(blob.line_count, 0);
  spfx_script_field field = field_named(&blob, "mode");
  CHECK_INT(field.kind, SPFX_KIND_ENUM);
  CHECK_INT(field.choice_count, 3);
  CHECK_STR(scr_blob_choice(&blob, field.first_choice + 1), "walk");
  field = field_named(&blob, "note");
  CHECK_INT(field.capacity, 300);
  field = field_named(&blob, "title");
  CHECK_STR(scr_blob_string(&blob, field.text), "walker");
  CHECK_INT(field.capacity, 128);
  field = field_named(&blob, "reach");
  CHECK_STR(scr_blob_string(&blob, field.was), "range");
  field = field_named(&blob, "picture");
  CHECK_INT(field.asset.value, 77);
  CHECK_STR(scr_blob_string(&blob, field.asset_kind), "image");
  spfx_script_free(f->env, payload);
  SDL_free(source);
  fixture_close(f);
}

TEST(the_same_source_gives_the_same_bytes) {
  char *source = load_file("script_tools/scripts/walker.luau", NULL);
  fixture *a = fixture_open(), *b = fixture_open();
  spfx_bytes first = fixture_compile(a, source);
  spfx_script_free(b->env, fixture_compile(b, FIELDS("other = 'thing'")));
  spfx_bytes second = fixture_compile(b, source);
  CHECK(first.len > 0);
  CHECK_INT(first.len, second.len);
  CHECK(first.len == second.len && !memcmp(first.ptr, second.ptr, first.len));
  // Every system and compiler has to give these bytes. They change only with the format, with Luau or with
  // walker.luau: raise the version of the importer for the first two, and write the new value here.
  tls_sha256 hash = tls_sha256_of(first.ptr, first.len);
  char text[17];
  for (int i = 0; i < 8; i++) SDL_snprintf(text + i * 2, 3, "%02x", hash.bytes[i]);
  CHECK_STR(text, "1e9268fd9acb2c0f");
  spfx_script_free(a->env, first);
  spfx_script_free(b->env, second);
  fixture_close(a);
  fixture_close(b);
  SDL_free(source);
}

// Options in a file could make the exported game behave unlike the editor, or run this machine's own maths
// library while compiling.
TEST(options_in_a_file_change_nothing) {
  static const char *const options[] = {"--!strict", "--!optimize 2", "--!optimize 0", "--!native"};
  fixture *f = fixture_open();
  spfx_bytes first = {0};
  for (int i = 0; i < BAS_COUNT(options); i++) {
    char source[256];
    SDL_snprintf(source, sizeof(source),
                 "%s\nlocal M = {}\nfunction M.tick() return math.sin(1) end\nreturn M\n", options[i]);
    spfx_bytes payload = fixture_compile(f, source);
    CHECK(payload.len > 0);
    if (i) CHECK(payload.len == first.len && !memcmp(payload.ptr, first.ptr, first.len));
    if (i)
      spfx_script_free(f->env, payload);
    else
      first = payload;
  }
  spfx_script_free(f->env, first);
  fixture_close(f);
}

static bool holds(spfx_bytes data, const char *text) {
  size_t length = strlen(text);
  for (size_t i = 0; i + length <= data.len; i++)
    if (!memcmp((const char *)data.ptr + i, text, length)) return true;
  return false;
}

TEST(strip_leaves_out_the_names_of_locals) {
  fixture *f = fixture_open();
  spfx_bytes full =
      fixture_compile(f, "local M = {}\nfunction M.tick(self, dt)\n  local remarkable = dt * 2\n"
                         "  return remarkable * remarkable\nend\nreturn M\n");
  spfx_bytes small = spfx_script_compile(f->env, SCRIPT_ID, true);
  CHECK(spfx_script_blob_check(small, fixture_sink(f)));
  CHECK(holds(full, "remarkable") && !holds(small, "remarkable"));
  spfx_script_free(f->env, full);
  spfx_script_free(f->env, small);
  fixture_close(f);
}

TEST(a_sheet_keeps_where_its_lines_came_from) {
  fixture *f = fixture_open();
  const char *label = "when it starts: wait";
  const sct_line lines[] = {
      {{0}, {0}, NULL}, {{11}, {12}, label}, {{11}, {13}, label}, {{14}, {0}, "damaged \xff"}};
  sct_build build = {
      .source = {SCRIPT_ID, "sheets/door.sheet.toml", SPFX_STR("local M = {}\n-- a\n-- b\nreturn M\n")},
      .allocator = bas_allocator_or_default((spfx_allocator){0}),
      .diag = fixture_sink(f),
      .sheet = true,
      .lines = lines,
      .line_count = 4};
  for (int strip = 0; strip < 2; strip++) {
    build.strip = strip;
    spfx_bytes payload = sct_build_payload(&build);
    scr_blob blob;
    CHECK(scr_blob_open(payload, fixture_sink(f), &blob));
    CHECK_INT(blob.flags, SPFX_SCRIPT_IS_SHEET);
    CHECK_INT(blob.line_count, 4);
    spfx_script_line line = scr_blob_line(&blob, 2);
    CHECK_INT(line.row.value, 11);
    CHECK_INT(line.block.value, 13);
    CHECK_STR(scr_blob_string(&blob, line.label), strip ? "" : label);
    CHECK_INT(line.label, scr_blob_line(&blob, 1).label); // Stored once.
    CHECK_INT(scr_blob_line(&blob, 3).label, 0);
    bas_free(build.allocator, (void *)payload.ptr, payload.len);
  }
  CHECK_INT(f->count, 0);
  build.sheet = false; // Only sheets have lines.
  CHECK(!sct_build_payload(&build).len);
  build.sheet = true;
  build.line_count = SPFX_SCRIPT_MAX_LINES + 1;
  CHECK(!sct_build_payload(&build).len);
  CHECK_INT(f->count, 2);
  fixture_close(f);
}

TEST(only_source_text_is_accepted) {
  fixture *f = fixture_open();
  spfx_bytes payload = fixture_compile(f, FIELDS("a = 1"));
  scr_blob blob;
  CHECK(scr_blob_open(payload, fixture_sink(f), &blob));
  // Compiled code in place of a script, as a project from someone else could try.
  fixture_forget(f);
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, "a.luau", blob.code.ptr, blob.code.len));
  CHECK(!spfx_script_compile(f->env, SCRIPT_ID, false).len);
  CHECK(f->count > 0);
  fixture_forget(f);
  CHECK(spfx_script_env_set_file(f->env, SCRIPT_ID, "a.luau", "return {}\0 more", 15));
  CHECK(!spfx_script_compile(f->env, SCRIPT_ID, false).len);
  EXPECT_FIRST(f, "zero byte", 1, "zero byte");
  CHECK(!fixture_compile(f, "return {} -- \xff").len);
  EXPECT_FIRST(f, "bad byte", 1, "isn't UTF-8 text");
  spfx_script_free(f->env, payload);
  fixture_close(f);
}

// start, count times part, middle, count times close, end.
static char *nested(const char *const parts[5], int count) {
  size_t size = 1;
  for (int i = 0; i < 5; i++) size += strlen(parts[i]) * (size_t)(i % 2 ? count : 1);
  char *text = SDL_malloc(size), *at = text;
  for (int i = 0; i < 5; i++)
    for (int n = 0; n < (i % 2 ? count : 1); n++) {
      size_t length = strlen(parts[i]);
      memcpy(at, parts[i], length);
      at += length;
    }
  *at = 0;
  return text;
}

TEST(endless_nesting_is_an_error_and_not_a_crash) {
  static const char *const deep[][5] = {
      {"return ", "(", "1", ")", "\n"},
      {"return ", "{", "", "}", "\n"},
      {"return ", "not ", "1", "", "\n"},
      {"return a", "..a", "", "", "\n"},
      {"return a", ".b", "", "", "\n"},
      {"", "do ", "", "end ", "return {}\n"},
      {"return ", "function() return ", "1", " end", "\n"},
      {"return ", "if a then b else ", "c", "", "\n"},
      {"type T = ", "{", "number", "}", "\nreturn {}\n"},
      {"local f = spfx.fields({ a = ", "spfx.hidden(", "1", ")", "})\nreturn {}\n"},
      {"local f = spfx.fields({ a = ", "-", "1", "", "})\nreturn {}\n"},
  };
  fixture *f = fixture_open();
  for (int i = 0; i < BAS_COUNT(deep); i++) {
    char *source = nested(deep[i], 20000);
    CHECK(!fixture_compile(f, source).len);
    if (!f->count) test_fail(__FILE__, __LINE__, "nothing was reported for %.40s", source);
    CHECK(spfx_script_check(f->env, SCRIPT_ID) > 0);
    SDL_free(source);
  }
  // Few enough levels for the parser, too many registers for the compiler.
  static const char *const sums[5] = {"return a", " + (a", "", ")", "\n"};
  char *source = nested(sums, 300);
  CHECK(!fixture_compile(f, source).len);
  CHECK_STR(f->seen[0].code, "script.too-complex");
  SDL_free(source);
  fixture_close(f);
}

TEST(the_component_type_matches_the_payload) {
  fixture *f = fixture_open();
  char *source = load_file("script_tools/scripts/walker.luau", NULL);
  spfx_bytes payload = fixture_compile(f, source);
  spfx_type type = spfx_script_declare_type(f->env, SCRIPT_ID, f->registry);
  CHECK(type != 0);
  const spfx_type_info *info = spfx_registry_type(f->registry, type);
  char name[SCR_TYPE_NAME_SIZE];
  scr_type_name(SCRIPT_ID, name);
  CHECK_STR(info->name, name);
  CHECK_INT(info->field_count, 3 + 13);
  CHECK_STR(info->fields[3].name, "speed");
  double speed;
  memcpy(&speed, (const char *)info->defaults + info->fields[3].offset, sizeof(speed));
  CHECK_NEAR(speed, 6, 0);
  // What the runtime declares when it loads the payload is the same type.
  scr_blob blob;
  CHECK(scr_blob_open(payload, fixture_sink(f), &blob));
  CHECK_INT(scr_declare_type(&blob, f->registry), type);
  CHECK_INT(spfx_script_declare_type(f->env, (spfx_id){99}, f->registry), 0);
  CHECK_INT(f->count, 0);
  spfx_script_free(f->env, payload);
  SDL_free(source);
  fixture_close(f);
}
