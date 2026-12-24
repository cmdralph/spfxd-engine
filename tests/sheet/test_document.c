// Sheets as documents: whole examples, the rules of their fields, sentences, and giving them to scripts.
#include "support.h"

#include <SDL3/SDL.h>

// ---- Whole sheets, compared with files that were read and approved ----

static void add(char **out, const char *format, ...) SPFX_PRINTF(2, 3);
static void add(char **out, const char *format, ...) {
  char *more, *both;
  va_list args;
  va_start(args, format);
  SDL_vasprintf(&more, format, args);
  va_end(args);
  SDL_asprintf(&both, "%s%s", *out ? *out : "", more);
  SDL_free(more);
  SDL_free(*out);
  *out = both;
}

static void add_sentences(const bench *b, spfx_at at, int depth, char **out) {
  spfx_id children[64];
  size_t count = spfx_doc_children(b->store, at, children, 64);
  CHECK(count <= 64);
  for (size_t i = 0; i < count; i++) {
    char id[SPFX_ID_TEXT_SIZE];
    spfx_id_format(children[i], id);
    add(out, "%*s%s %s\n", depth * 2, "", id, bench_sentence(b, id));
    add_sentences(b, (spfx_at){at.doc, children[i]}, depth + 1, out);
  }
}

// "12 row block" for every line that came from a row.
static void add_lines(const bench *b, char **out) {
  const sct_file *file = sct_env_file(b->env, spfx_id_parse(SHEET_ID));
  int lines = 0;
  for (const char *c = b->luau; *c; c++) lines += *c == '\n';
  CHECK_INT(file->line_count, lines);
  for (size_t i = 0; i < file->line_count; i++) {
    char row[SPFX_ID_TEXT_SIZE], block[SPFX_ID_TEXT_SIZE];
    if (!file->lines[i].row.value) continue;
    CHECK(file->lines[i].label || !file->lines[i].block.value);
    spfx_id_format(file->lines[i].row, row);
    spfx_id_format(file->lines[i].block, block);
    add(out, "%zu %s%s%s\n", i + 1, row, file->lines[i].block.value ? " " : "",
        file->lines[i].block.value ? block : "");
  }
}

static void compare(const char *example, const char *extension, const char *actual) {
  char name[128];
  snprintf(name, sizeof(name), "golden/%s.%s", example, extension);
  char *wanted = load_file(name);
  if (wanted && strcmp(wanted, actual)) test_fail(__FILE__, __LINE__, "%s differs from:\n%s", name, actual);
  SDL_free(wanted);
}

static void check_example(const char *example) {
  bench *b = bench_open();
  char name[128];
  snprintf(name, sizeof(name), "golden/%s.sheet.toml", example);
  char *file = load_file(name), *body = file ? strstr(file, "\n[") : NULL; // The head is the fixture's.
  EXPECT_CODE(b, body ? body : "", "return Sheet\n");
  if (b->luau) {
    char *about = NULL, *first = SDL_strdup(b->luau);
    compare(example, "luau", b->luau);
    add_sentences(b, (spfx_at){.doc = spfx_id_parse(SHEET_ID)}, 0, &about);
    add(&about, "\n");
    add_lines(b, &about);
    compare(example, "txt", about);
    CHECK(bench_compile(b, body));
    CHECK_STR(b->luau, first); // The same sheet always gives the same bytes.
    SDL_free(first);
    SDL_free(about);
  }
  SDL_free(file);
  bench_close(b);
}

TEST(example_collect) {
  check_example("collect");
}
TEST(example_gate) {
  check_example("gate");
}

// ---- Fields ----

TEST(the_store_knows_the_fields_of_sheets) {
  spfx_doc_field_rule rule;
  CHECK(sht_doc_field("row", "once", &rule));
  CHECK_INT(rule.type, SPFX_DOC_FIELD_BOOL);
  CHECK_STR(rule.default_value, "false");
  CHECK(!sht_doc_field("row", "onze", &rule));
  CHECK(!sht_doc_field("entity", "on", &rule));

  bench *b = bench_open();
  CHECK(b->schema->field(b->schema->user, "sheet", "row", "once", &rule));
  CHECK(!b->schema->field(b->schema->user, "scene", "row", "once", &rule));
  // Every parameter of a built-in word has a rule.
  for (int role = SPFX_SHEET_CONDITION; role <= SPFX_SHEET_ACTION; role++) {
    const spfx_sheet_verb *verbs[64];
    size_t count = spfx_sheet_verbs(b->env, (spfx_sheet_role)role, verbs, 64);
    for (size_t i = 0; i < count; i++) {
      const sht_verb *verb = sht_find_verb(b->env, (spfx_sheet_role)role, verbs[i]->op);
      for (size_t p = 0; verb && verb->op != SHT_OP_FUNCTION && p < verbs[i]->param_count; p++)
        CHECK(sht_doc_field(role == SPFX_SHEET_CONDITION ? "if" : "do", verbs[i]->params[p].name, &rule));
    }
  }
  bench_close(b);
}

// ---- Sentences ----

TEST(sentences_fit_where_they_go) {
  bench *b = bench_open();
  CHECK(bench_load(b, SCORE ROW("") DO("1", "op = 'log'\ntext = '\xc3\xa9\xc3\xa9'")));
  spfx_at at = {spfx_id_parse(SHEET_ID), spfx_id_parse("222222222a01")};
  char out[64];
  size_t length = spfx_sheet_sentence(b->env, b->store, at, out, sizeof(out));
  CHECK_INT(length, strlen(out));
  CHECK_INT(spfx_sheet_sentence(b->env, b->store, at, NULL, 0), length);
  CHECK_INT(spfx_sheet_sentence(b->env, b->store, at, out, 11), length);
  CHECK_STR(out, "Write \xe2\x80\x9c"); // Not half a letter.
  CHECK_INT(spfx_sheet_sentence(b->env, b->store, (spfx_at){at.doc, {99}}, out, sizeof(out)), 0);
  CHECK_STR(out, "");
  CHECK_INT(spfx_sheet_sentence(b->env, b->store, (spfx_at){.doc = {99}}, out, sizeof(out)), 0);
  bench_close(b);
}

TEST(unfinished_rows_have_sentences_too) {
  bench *b = bench_open();
  CHECK(bench_load(b, SCORE ROW("") DO("1", "op = 'set'") DO("2", "op = 'nothing'\nx = 1") DO("3", "")
                          IF("1", "op = 'compare'\nleft = 'score +'") ROW_N("2", "")));
  CHECK_STR(bench_sentence(b, "222222222a01"), "Set ... to ...");
  CHECK_STR(bench_sentence(b, "222222222a02"), "Nothing");
  CHECK_STR(bench_sentence(b, "222222222a03"), "...");
  CHECK_STR(bench_sentence(b, "222222222c01"), "score + ... ...");
  CHECK_STR(bench_sentence(b, "111111111102"), "Always: do nothing yet.");
  CHECK_INT(b->count, 0); // Reading isn't a mistake.
  bench_close(b);
}

#define FORTY "1234567890123456789012345678901234567890"
TEST(long_texts_are_cut_in_sentences) {
  bench *b = bench_open();
  CHECK(bench_load(b, ROW("") DO("1", "op = 'log'\ntext = '" FORTY "1'")
                          DO("2", "op = 'log'\ntext = '" FORTY "'")));
  CHECK_STR(bench_sentence(b, "222222222a01"),
            "Write \xe2\x80\x9c" FORTY "\xe2\x80\xa6\xe2\x80\x9d to the log");
  CHECK_STR(bench_sentence(b, "222222222a02"), "Write \xe2\x80\x9c" FORTY "\xe2\x80\x9d to the log");
  bench_close(b);
}

// A text from outside can't end the comment it stands in.
TEST(comments_stay_comments) {
  bench *b = bench_open();
  EXPECT_CODE(b, ROW("") DO("1", "op = \"log\"\ntext = \"a\\nos.exit()\\r]]\""),
              "Always: write \"a os.exit() ]]\" to the log\n");
  bench_close(b);
}

TEST(a_comment_above_a_variable_says_what_it_does) {
  bench *b = bench_open();
  EXPECT_CODE(b,
              "# About all of them.\n\n# Set by the level.\n# Opens with {} coins.\n"
              "[variable.000000000v01]\nname = \"needed\"\nvalue = 3\n\n"
              "[variable.000000000v02]\nname = \"open\"\nvalue = false\nshow = false\n",
              "spfx.fields({\n    -- Set by the level.\n    -- Opens with {} coins.\n    needed = 3,\n"
              "    open = spfx.hidden(false),\n");
  // It is no way to write code into the script, however it begins or ends.
  EXPECT_CODE(b,
              "#[[ os.exit()\n#]] os.exit()\n#!strict\n#\n#    }) os.exit() --\n"
              "[variable.000000000v01]\nname = \"needed\"\nvalue = 3\n",
              "    -- [[ os.exit()\n    -- ]] os.exit()\n    -- !strict\n    -- \n"
              "    --    }) os.exit() --\n    needed = 3,\n");
  bench_close(b);
}

// ---- The environment ----

static void give_player(bench *b) {
  static const char source[] = "local fields = spfx.fields({ coins = 0, awake = true })\n"
                               "local M = { fields = fields }\nreturn M\n";
  CHECK(spfx_script_env_set_file(b->env, (spfx_id){4242}, "scripts/player.luau", source, sizeof(source) - 1));
}

TEST(fields_of_other_scripts_can_be_used) {
#define OTHER VARIABLE("1", "name = 'other'\ntype = 'entity'")
  bench *b = bench_open();
  give_player(b);
  EXPECT_CODE(b, OTHER ROW("") DO("1", "op = 'add'\ntarget = 'other.coins'\nvalue = 1"),
              "    self.other:set(\"coins\", self.other:get(\"coins\") + 1)\n");
  EXPECT_CODE(b, OTHER ROW("") DO("1", "op = 'set'\ntarget = 'other.coins'\nvalue = 1"),
              "    self.other:set(\"coins\", 1)\n");
  EXPECT_CODE(b, OTHER ROW("") DO("1", "op = 'toggle'\ntarget = 'other.awake'"),
              "    self.other:set(\"awake\", not self.other:get(\"awake\"))\n");
  EXPECT_CODE(b, OTHER ROW("") IF("1", "op = 'compare'\nleft = 'other.coins'\nis = '>='\nright = 7"),
              "    if self.other:get(\"coins\") >= 7 then\n");
  EXPECT_ERROR(b, OTHER ROW("") DO("1", "op = 'set'\ntarget = 'other.coin'\nvalue = 1"), "222222222a01",
               "other.coin", "`other.coins`");
  bench_close(b);
}

static bool declares(const bench *b, const char *field) {
  const spfx_script_declaration *d = spfx_script_declared(b->env, spfx_id_parse(SHEET_ID));
  for (size_t i = 0; d && i < d->field_count; i++)
    if (!strcmp(d->fields[i].name, field)) return true;
  return false;
}

TEST(a_sheet_can_be_given_silently) {
#define SET(target) SCORE ROW("") DO("1", "op = 'set'\ntarget = '" target "'\nvalue = 1")
  bench *b = bench_open();
  spfx_id sheet = spfx_id_parse(SHEET_ID);
  CHECK(bench_load(b, SET("score")));
  CHECK(sct_sheet_give(b->env, b->store, sheet));
  CHECK(declares(b, "score"));
  CHECK(!sct_sheet_give(b->env, b->store, (spfx_id){99}));
  CHECK(declares(b, "score"));
  CHECK(bench_load(b, SET("scor")));
  CHECK(!sct_sheet_give(b->env, b->store, sheet));
  CHECK(!spfx_script_declared(b->env, sheet));
  CHECK_INT(b->count, 0);
  // Its type can then be declared.
  CHECK(bench_load(b, SET("score")));
  CHECK(sct_sheet_give(b->env, b->store, sheet));
  CHECK(spfx_script_declare_type(b->env, sheet, b->registry) != 0);
  bench_close(b);
}

TEST(unreadable_sheets_are_refused) {
  bench *b = bench_open();
  spfx_bytes luau, payload;
  CHECK(!spfx_sheet_compile(b->env, b->store, (spfx_id){99}, false, &luau, &payload));
  CHECK_INT(b->count, 1);
  CHECK(strstr(b->seen[0].message, "no event sheet") != NULL);

  bench_load(b, SCORE "[row.1111111111r1\nbroken");
  bench_forget(b);
  CHECK(!spfx_sheet_compile(b->env, b->store, spfx_id_parse(SHEET_ID), false, &luau, &payload));
  CHECK(!sct_sheet_give(b->env, b->store, spfx_id_parse(SHEET_ID)));
  CHECK_INT(b->count, 1);

  static const char newer[] = "spfx = \"sheet 99\"\nid = \"7e6szaeavsnt\"\n";
  spfx_id id = spfx_store_load(b->store, "sheets/new.sheet.toml", (spfx_id){0}, newer, sizeof(newer) - 1);
  bench_forget(b);
  CHECK(!spfx_sheet_compile(b->env, b->store, id, false, &luau, &payload));
  CHECK_INT(b->count, 1);
  CHECK(strstr(b->seen[0].message, "newer version") != NULL);
  bench_close(b);
}

// More lines than a payload can keep the origin of.
TEST(a_sheet_that_is_too_long_is_refused) {
  bench *b = bench_open();
  enum { ROWS = 29000, ROOM = 128 }; // Each row becomes seven lines and a field.
  char *body = SDL_malloc(ROWS * ROOM + 1), *at = body;
  for (int i = 0; i < ROWS; i++)
    at += snprintf(at, ROOM, "[row.2%011d]\nonce = true\n[do.3%011d]\nparent = '2%011d'\nop = 'wait'\n", i, i,
                   i);
  EXPECT_ERROR(b, body, NULL, "too long", "Split");
  SDL_free(body);
  bench_close(b);
}

TEST(an_unknown_input_action_is_a_warning) {
  bench *b = bench_open();
  static const char project[] = "spfx = \"project 1\"\nid = \"59s346q3d25v\"\nname = \"Test\"\n\n"
                                "[action.64f5v37e3s3e]\nname = \"jump\"\n";
  CHECK(spfx_store_load(b->store, "project.toml", (spfx_id){0}, project, sizeof(project) - 1).value != 0);
#define HELD(action) ROW("") IF("1", "op = 'input_held'\naction = '" action "'")
  CHECK(bench_compile(b, HELD("jump")));
  CHECK_INT(b->count, 0);
  CHECK(bench_compile(b, HELD("jmp")));
  CHECK_INT(b->count, 1);
  CHECK_INT(b->seen[0].severity, SPFX_WARNING);
  CHECK(strstr(b->seen[0].hint, "`jump`") != NULL);
  bench_close(b);
}
