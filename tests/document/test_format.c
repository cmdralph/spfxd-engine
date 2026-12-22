// Reading and writing whole files: every byte is kept, and damage stays where it is.
#include "document/model.h"
#include "test.h"

#include <SDL3/SDL.h>

#define HEAD "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n"
#define A    "25b9ee0zbgj0"
#define B    "1hy43kwjrp1x"
#define C    "5a7z3dj8fssz"

// ---- A small schema and a sink that remembers ----

static bool knows_kind(void *user, const char *doc_type, const char *kind) {
  (void)user, (void)doc_type;
  return !strcmp(kind, "entity");
}

static bool knows_field(void *user, const char *doc_type, const char *kind, const char *key,
                        spfx_doc_field_rule *out) {
  static const struct {
    const char *kind, *key;
    spfx_doc_field_rule rule;
  } fields[] = {
      {"", "environment.ambient", {.type = SPFX_DOC_FIELD_COLOR, .order = 1}},
      {"entity", "transform.position", {.type = SPFX_DOC_FIELD_VEC3, .order = 1}},
      {"entity", "transform.scale", {.type = SPFX_DOC_FIELD_VEC3, .order = 2}},
      {"entity", "light.color", {.type = SPFX_DOC_FIELD_COLOR, .order = 3}},
      {"entity", "light.range", {.type = SPFX_DOC_FIELD_FLOAT, .order = 4, .min = 0, .max = 100}},
      {"entity", "light.radius", {.type = SPFX_DOC_FIELD_FLOAT, .order = 4, .current_key = "light.range"}},
      {"entity", "target", {.type = SPFX_DOC_FIELD_OBJECT, .order = 5}},
  };
  (void)user, (void)doc_type;
  for (int i = 0; i < BAS_COUNT(fields); i++) {
    if (!strcmp(kind, fields[i].kind) && !strcmp(key, fields[i].key)) {
      *out = fields[i].rule;
      return true;
    }
  }
  return false;
}

static const spfx_doc_schema schema = {.object_kind = knows_kind, .field = knows_field};

typedef struct seen {
  int count;
  struct {
    char code[48], message[200];
    int line;
    spfx_severity severity;
  } items[128];
} seen;

static void remember(void *user, const spfx_diag *diag) {
  seen *s = user;
  if (s->count == BAS_COUNT(s->items)) return;
  snprintf(s->items[s->count].code, sizeof(s->items[0].code), "%s", diag->code);
  snprintf(s->items[s->count].message, sizeof(s->items[0].message), "%s", diag->message);
  s->items[s->count].line = diag->line;
  s->items[s->count].severity = diag->severity;
  s->count++;
}

static const spfx_id fallback = {12345};

static doc_tree *parse(const char *path, const void *text, size_t size, seen *s) {
  *s = (seen){0};
  doc_context context = {.schema = &schema, .diag = {remember, s}};
  return doc_parse(&context, path, fallback, text, size);
}

static doc_tree *parse_text(const char *text, seen *s) {
  return parse("test.scene.toml", text, strlen(text), s);
}

static void check_seen(const seen *s, int index, const char *code, int line) {
  if (index >= s->count) {
    test_fail(__FILE__, __LINE__, "%s was never reported", code);
    return;
  }
  CHECK_STR(s->items[index].code, code);
  CHECK_INT(s->items[index].line, line);
}

static void check_written(const doc_tree *tree, const char *expected, size_t size) {
  doc_text out = {0};
  doc_tree_write(tree, &out);
  CHECK_INT(out.len, size);
  if (out.len == size && memcmp(out.ptr, expected, size) != 0) {
    test_fail(__FILE__, __LINE__, "the text differs:\n%s\nexpected:\n%s", out.ptr, expected);
  }
  doc_text_free(&out);
}

static const char *value_of(const doc_tree *tree, const char *id, const char *key) {
  const doc_object *object = doc_find(tree, spfx_id_parse(id));
  int entry = object ? doc_entry_find(object, key) : -1;
  return entry < 0 ? "(unset)" : object->entries.items[entry].value.ptr;
}

// Reads text that must be fine, and checks that writing gives the same bytes.
static void check_same(const char *text) {
  seen s;
  doc_tree *tree = parse_text(text, &s);
  CHECK(tree != NULL);
  if (!tree) return;
  CHECK_INT(tree->state, SPFX_DOC_OK);
  CHECK_INT(s.count, 0);
  if (s.count) test_fail(__FILE__, __LINE__, "%s in:\n%s", s.items[0].message, text);
  CHECK(!tree->altered);
  check_written(tree, text, strlen(text));
  doc_tree_free(tree);
}

// ---- Keeping every byte ----

TEST(format_example_project_round_trips) {
  static const char root[] = "tests/data/projects/coin-cave";
  int count = 0, documents = 0, scripts = 0, prefab_keys = 0;
  char **files = SDL_GlobDirectory(root, NULL, 0, &count);
  for (int i = 0; i < count; i++) {
    const char *end = strrchr(files[i], '.');
    if (!end || (strcmp(end, ".toml") != 0 && strcmp(end, ".luau") != 0)) continue;
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", root, files[i]);
    size_t size = 0;
    void *data = SDL_LoadFile(path, &size);
    CHECK(data != NULL);
    if (!data) continue;
    seen s;
    doc_tree *tree = parse(files[i], data, size, &s);
    CHECK(tree != NULL);
    if (tree) {
      if (s.count) test_fail(__FILE__, __LINE__, "%s:%d: %s", path, s.items[0].line, s.items[0].message);
      CHECK_INT(tree->state, SPFX_DOC_OK);
      CHECK(tree->id_written && !tree->altered);
      check_written(tree, data, size);
      documents += !tree->script, scripts += tree->script;
      if (!strcmp(tree->type, "asset")) {
        // The file a sidecar describes is there and is the one it was written for.
        SDL_PathInfo info = {0};
        int64_t described = -1;
        path[strlen(path) - strlen(".meta.toml")] = 0;
        CHECK(SDL_GetPathInfo(path, &info));
        CHECK(doc_value_int(tree->root.entries.items[doc_entry_find(&tree->root, "size")].value, &described));
        CHECK_INT(described, info.size);
      }
      for (doc_object *o = &tree->root; o; o = doc_next(o)) {
        prefab_keys += doc_entry_find(o, "prefab") >= 0;
        prefab_keys += doc_entry_find(o, "inside.2penecfseczp.light.color") >= 0;
      }
      doc_tree_free(tree);
    }
    SDL_free(data);
  }
  SDL_free(files);
  CHECK_INT(documents, 10);
  CHECK_INT(scripts, 2);
  CHECK_INT(prefab_keys, 3);
}

TEST(format_keeps_hand_formatting) {
  check_same(HEAD);
  check_same("# A file starts with a comment\n\n  spfx   =  'scene 1'   # type\n\tid=\"2f5kznwj47ta\"\n");
  check_same(HEAD "\n\n\n  [ entity . " A " ]   # Player\n\n# above\n  name='x'\n\n\n");
  check_same(HEAD "[entity." A
                  "]\nlist = [\n  1, # one\n\n  2,\n] # end\ntable = { a = 1, \"b c\" = [ {} ] }\n");
  check_same(HEAD "[entity." A "]\ntext = \"\"\"\n[entity." B
                  "]\nname = \\\"\n\"\"\"\"\nraw = '''\n#'''''\n");
  check_same(HEAD "[entity." A "]\n\"quoted\".'key' . x = 1979-05-27 07:32:00Z\nk = +inf\n");
  check_same(HEAD "[entity." A "]\nname = \"no newline at the end\"");
  check_same(HEAD "[entity." A "]\n# only comments\n   ");
  check_same("\xef\xbb\xbf" HEAD);
  check_same(HEAD "[window]\nsize = [1, 2]\n[window.frame]\nwidth = 3\n\n[entity." A "]\nname = \"a\"\n");
}

TEST(format_keeps_line_endings) {
  static const char crlf[] =
      "spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\r\n\r\n# c\r\n[entity." A "] # P\r\n"
      "name = \"P\" # c\r\nlist = [\r\n1,\r\n]\r\ntext = '''a\r\nb'''\r\n\r\n# end\r\n";
  check_same(crlf);
  check_same("spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\n\n[entity." A "]\r\nname = \"mixed\"\n");
  check_same("spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"");
  seen s;
  doc_tree *tree = parse_text(crlf, &s);
  CHECK_STR(tree->eol, "\r\n");
  CHECK_STR(tree->footer.ptr, "\r\n# end\r\n");
  doc_tree_free(tree);
}

TEST(format_reads_the_tree) {
  seen s;
  doc_tree *tree =
      parse_text(HEAD "[entity." A "] # A\nname = \"A\"\n"
                      "[entity." B "]\nparent = \"" A "\"\n[entity." C "]\nparent = \"" B "/2penecfseczp\"\n",
                 &s);
  CHECK_STR(tree->type, "scene");
  CHECK_INT(tree->id.value, spfx_id_parse("2f5kznwj47ta").value);
  doc_object *a = doc_find(tree, spfx_id_parse(A)), *b = doc_find(tree, spfx_id_parse(B));
  doc_object *c = doc_find(tree, spfx_id_parse(C));
  CHECK(a->parent == &tree->root && b->parent == a && c->parent == b);
  CHECK(doc_next(&tree->root) == a && doc_next(a) == b && doc_next(b) == c && !doc_next(c));
  CHECK_STR(a->kind.ptr, "entity");
  CHECK_INT(a->line, 3);
  CHECK_INT(a->entries.items[0].line, 4);
  CHECK(!doc_find(tree, (spfx_id){99}));
  CHECK(!tree->altered);
  doc_tree_free(tree);
}

TEST(format_reorders_to_tree_order_and_keeps_the_blocks) {
  seen s;
  static const char first[] = HEAD "\n# child\n[entity." B "]\nparent = \"" A "\"\n",
                    second[] = "\n[entity." C "]\nname = \"C\"\n\n[entity." A "]\nname = \"A\"";
  char text[512], expected[512];
  snprintf(text, sizeof(text), "%s%s", first, second);
  // The last line had no line ending. It gets one where it lands, and the new last line has none.
  snprintf(expected, sizeof(expected), "%s",
           HEAD "\n[entity." C "]\nname = \"C\"\n\n[entity." A "]\nname = \"A\"\n"
                "\n# child\n[entity." B "]\nparent = \"" A "\"");
  doc_tree *tree = parse_text(text, &s);
  CHECK_INT(s.count, 0);
  CHECK(tree->altered);
  check_written(tree, expected, strlen(expected));
  doc_tree_free(tree);
}

TEST(format_groups_and_quotes_give_plain_keys) {
  seen s;
  doc_tree *tree =
      parse_text(HEAD "[window]\nsize = 1\n'frame'.\"wi\\u0064th\" = 2\n[a.\"b.c\"]\nx = 3\n", &s);
  CHECK_INT(s.count, 0);
  CHECK_STR(value_of(tree, "", "window.size"), "1");
  CHECK_STR(value_of(tree, "", "window.frame.width"), "2");
  CHECK_STR(value_of(tree, "", "a.\"b.c\".x"), "3");
  int group = doc_entry_find(&tree->root, "[window]");
  CHECK_INT(group, 2);
  CHECK(!tree->root.entries.items[group].value.ptr);
  doc_tree_free(tree);
}

TEST(format_scripts_are_one_text) {
  static const char script[] =
      "-- spfx:id 5th82f7ag3bc\r\nlocal s = \"a\\n\"\n\tprint(s) \x01\n-- no newline";
  seen s;
  doc_tree *tree = parse("scripts/player.luau", script, strlen(script), &s);
  CHECK_INT(s.count, 0);
  CHECK_STR(tree->type, "script");
  CHECK(tree->id_written && tree->id.value == spfx_id_parse("5th82f7ag3bc").value);
  CHECK_INT(tree->root.entries.count, 1);
  check_written(tree, script, strlen(script));
  doc_tree_free(tree);

  tree = parse("look.slang", "", 0, &s);
  CHECK_STR(tree->type, "shader");
  CHECK(!tree->id_written && tree->id.value == fallback.value);
  check_written(tree, "", 0);
  doc_tree_free(tree);

  tree = parse("bad.luau", "ok\n\xff", 4, &s);
  CHECK_INT(tree->state, SPFX_DOC_DAMAGED);
  check_seen(&s, 0, "document.syntax", 2);
  doc_tree_free(tree);
}

TEST(format_same_bytes_give_the_same_tree) {
  static const char text[] = HEAD "[entity]\nname = \"a\"\n[entity." A "]\n[entity." A "]\n[entity." A "]\n";
  seen s;
  doc_tree *one = parse_text(text, &s), *two = parse_text(text, &s);
  doc_object *b = &two->root;
  for (doc_object *a = &one->root; a; a = doc_next(a), b = doc_next(b))
    CHECK(b && a->id.value == b->id.value);
  CHECK(!b);
  doc_tree_free(one);
  doc_tree_free(two);
}

TEST(format_more_objects_than_tomlc17_allows) {
  doc_text text = {0};
  char line[160], id[SPFX_ID_TEXT_SIZE], parent[SPFX_ID_TEXT_SIZE] = A;
  doc_text_add(&text, SPFX_STR(HEAD "[entity." A "]\n"));
  // One chain: each object is inside the one before, so nothing may recurse.
  for (int i = 1; i <= 50000; i++) {
    spfx_id_format(doc_id_fold(bas_hash_u64((uint64_t)i)), id);
    snprintf(line, sizeof(line),
             "\n[entity.%s] # E%d\nparent = \"%s\"\ntransform.position = [%d.0, 0.5, 0.0]\n", id, i, parent,
             i);
    memcpy(parent, id, sizeof(id));
    doc_text_add(&text, bas_str(line));
  }
  seen s;
  doc_tree *tree = parse("big.scene.toml", text.ptr, text.len, &s);
  CHECK_INT(s.count, 0);
  CHECK_INT(tree->index.count, 50001);
  check_written(tree, text.ptr, text.len);
  doc_tree_free(tree);
  doc_text_free(&text);
}

// ---- Section 7: invalid, newer and hostile files ----

TEST(damage_stays_in_its_object) {
  seen s;
  doc_tree *tree =
      parse_text(HEAD "[entity." A "]\nname = \"A\"\nlight.range = [1, 2\nlight.color = \"#ffffff\"\n"
                      "[entity." B "]\nparent = \"" A "\"\nname = \"B\"\n",
                 &s);
  CHECK_INT(tree->state, SPFX_DOC_DAMAGED);
  CHECK_INT(s.count, 1);
  check_seen(&s, 0, "document.syntax", 6);
  doc_object *a = doc_find(tree, spfx_id_parse(A)), *b = doc_find(tree, spfx_id_parse(B));
  CHECK(a && a->damaged && b && !b->damaged && b->parent == a);
  CHECK_STR(value_of(tree, A, "name"), "\"A\"");
  CHECK_STR(value_of(tree, A, "light.range"), "(unset)");
  CHECK_STR(value_of(tree, A, "light.color"), "\"#ffffff\"");
  doc_tree_free(tree);
}

TEST(damage_of_every_kind_names_its_line) {
  static const struct {
    const char *text;
    int line;
  } cases[] = {
      {HEAD "[entity." A "]\nname\n", 4},
      {HEAD "[entity." A "]\n= 1\n", 4},
      {HEAD "[entity." A "]\nname = \n", 4},
      {HEAD "[entity." A "]\nname = \"a\n", 4},
      {HEAD "[entity." A "]\nname = 1 2\n", 4},
      {HEAD "[entity." A "]\n\n# c\nname = 01\n", 6},
      {HEAD "[entity." A "]\nname = 1\nname = 2\n", 5},
      {HEAD "[entity." A "]\na = 1\na.b = 2\n", 5},
      {HEAD "[entity." A "]\nname = \"\xff\"\n", 4},
      {HEAD "# \xff\n[entity." A "]\n", 3},
      {HEAD "[entity." A "]\n# \x01\n", 4},
      {HEAD "[entity." A "]\n[[row]]\n", 4},
      {HEAD "[entity." A "]\n[window]\n", 4},
      {HEAD "[entity." A ".sub]\n[entity." B "]\n[entity." A ".sub]\n", 5},
      {HEAD "[entity." A "\n", 3},
      {HEAD "[entity." A "] x\n", 3},
      {HEAD "id = \"2f5kznwj47ta\"\n", 3},
      {HEAD "a.b.c.d.e.f.g.h.i.j.k = 1\n", 3},
      // Half a line ending at the end of the file is none.
      {HEAD "name = 1\r", 3},
      {HEAD "# comment\r", 3},
      {HEAD "\r", 3},
      {HEAD "text = \"\"\"never closed\n[entity." A "]\n", 5},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    seen s;
    doc_tree *tree = parse_text(cases[i].text, &s);
    CHECK(tree != NULL);
    if (!tree) continue;
    if (tree->state != SPFX_DOC_DAMAGED || !s.count || s.items[0].line != cases[i].line) {
      test_fail(__FILE__, __LINE__, "case %d: state %d, %d reports, line %d: %s", i, (int)tree->state,
                s.count, s.items[0].line, s.items[0].message);
    }
    doc_tree_free(tree);
  }
}

TEST(damage_reports_end_somewhere) {
  doc_text text = {0};
  char line[64], id[SPFX_ID_TEXT_SIZE];
  doc_text_add(&text, SPFX_STR(HEAD));
  for (int i = 1; i <= 300; i++) {
    spfx_id_format((spfx_id){(uint64_t)i}, id);
    snprintf(line, sizeof(line), "[entity.%s]\nbroken\n", id);
    doc_text_add(&text, bas_str(line));
  }
  seen s;
  doc_tree *tree = parse("bad.scene.toml", text.ptr, text.len, &s);
  CHECK_INT(s.count, 101);
  CHECK_STR(s.items[100].code, "document.more");
  CHECK_STR(s.items[100].message, "There are 200 more problems in this file.");
  doc_tree_free(tree);
  doc_text_free(&text);
}

TEST(merge_markers_make_a_file_read_only) {
  static const char conflict[] = HEAD "[entity." A "]\nname = \"A\"\n<<<<<<< ours\nx = 1\n=======\nx = 2\n"
                                      ">>>>>>> theirs\n[entity." B "]\nname = \"B\"\n";
  seen s;
  doc_tree *tree = parse_text(conflict, &s);
  CHECK_INT(tree->state, SPFX_DOC_DAMAGED);
  CHECK_INT(s.count, 1);
  check_seen(&s, 0, "document.merge-conflict", 5);
  CHECK_STR(value_of(tree, A, "name"), "\"A\"");
  CHECK_STR(value_of(tree, B, "name"), "\"B\"");
  doc_tree_free(tree);

  static const char script[] = "<<<<<<< a\r\nx\r\n=======\r\ny\r\n>>>>>>> b\r\n";
  tree = parse("a.luau", script, strlen(script), &s);
  CHECK_INT(tree->state, SPFX_DOC_DAMAGED);
  check_seen(&s, 0, "document.merge-conflict", 1);
  doc_tree_free(tree);

  // One mark alone is ordinary text.
  tree = parse("a.luau", "--[[\n=======\n]]\n", 16, &s);
  CHECK_INT(tree->state, SPFX_DOC_OK);
  CHECK_INT(s.count, 0);
  doc_tree_free(tree);
}

TEST(newer_formats_are_read_only) {
  seen s;
  doc_tree *tree =
      parse_text("spfx = \"scene 2\"\nid = \"2f5kznwj47ta\"\n[entity." A "]\nname = \"A\"\nnew syntax\n", &s);
  CHECK_INT(tree->state, SPFX_DOC_NEWER);
  CHECK_INT(tree->format, 2);
  CHECK_INT(s.count, 1);
  check_seen(&s, 0, "document.newer-format", 1);
  CHECK_STR(value_of(tree, A, "name"), "\"A\"");
  doc_tree_free(tree);
}

TEST(unknown_names_are_kept_without_complaint) {
  check_same("spfx = \"banana 1\"\nid = \"2f5kznwj47ta\"\n[peel." A "]\nripe = true\n");
  CHECK(doc_type_known("scene") && !doc_type_known("banana"));
  check_same(HEAD "future = 1\n[gadget." A "]\nspin.speed = 1.50\nlight.glow=true\n");
}

TEST(wrong_values_are_kept_and_reported) {
  static const char text[] =
      HEAD "environment.ambient = 5\n[entity." A "]\nname = \"A\"\nlight.color = \"red\"\n"
           "light.range = 500\ntransform.position = [1, 2, 3]\n";
  seen s;
  doc_tree *tree = parse_text(text, &s);
  CHECK_INT(tree->state, SPFX_DOC_OK);
  CHECK_INT(s.count, 3);
  check_seen(&s, 0, "document.value", 3);
  check_seen(&s, 1, "document.value", 6);
  check_seen(&s, 2, "document.value", 7);
  CHECK_INT(s.items[2].severity, SPFX_WARNING);
  CHECK_STR(s.items[2].message, "\"light.range\" must be between 0 and 100.");
  const doc_object *a = doc_find(tree, spfx_id_parse(A));
  CHECK(!a->entries.items[0].invalid && a->entries.items[1].invalid && a->entries.items[2].invalid);
  CHECK(!a->entries.items[3].invalid);
  check_written(tree, text, strlen(text));
  doc_tree_free(tree);
}

TEST(old_names_read_as_the_new_ones) {
  static const char text[] =
      HEAD "[entity." A "]\n  light.radius   = 3 # old\n[entity." B "]\nlight.radius = 1\nlight.range = 2\n";
  seen s;
  doc_tree *tree = parse_text(text, &s);
  CHECK_STR(value_of(tree, A, "light.range"), "3");
  CHECK_STR(value_of(tree, B, "light.range"), "2");
  CHECK_STR(value_of(tree, B, "light.radius"), "1");
  check_written(tree, text, strlen(text));
  // The line takes the new name only once its value changes.
  doc_object *a = doc_find(tree, spfx_id_parse(A));
  doc_entry_set_value(tree, a, 0, SPFX_STR("4.0"));
  doc_text line = {0};
  doc_entry_write(&a->entries.items[0], &line);
  CHECK_STR(line.ptr, "light.range = 4.0 # old\n");
  doc_text_free(&line);
  doc_tree_free(tree);
}

TEST(repeated_and_missing_ids_get_new_ones) {
  seen s;
  doc_tree *tree =
      parse_text(HEAD "[entity." A "] # A\n[entity." A "] # copy\nname = \"copy\"\n[entity] # none\n"
                      "[entity.Player]\n[entity." B "]\nparent = \"" A "\"\n",
                 &s);
  CHECK_INT(tree->state, SPFX_DOC_OK);
  CHECK(tree->altered);
  CHECK_INT(s.count, 3);
  check_seen(&s, 0, "document.repeated-id", 4);
  check_seen(&s, 1, "document.missing-id", 6);
  check_seen(&s, 2, "document.missing-id", 7);
  CHECK_INT(s.items[0].severity, SPFX_NOTE);
  CHECK_INT(tree->index.count, 5);
  // The first one keeps the ID and with it what refers to it.
  CHECK(doc_find(tree, spfx_id_parse(B))->parent == tree->root.first_child);
  CHECK_INT(tree->root.first_child->id.value, spfx_id_parse(A).value);

  doc_text out = {0};
  doc_tree_write(tree, &out);
  CHECK(strstr(out.ptr, "] # copy\nname = \"copy\"\n") && strstr(out.ptr, "] # none\n") &&
        !strstr(out.ptr, "[entity]"));
  doc_tree *again = parse("test.scene.toml", out.ptr, out.len, &s);
  CHECK_INT(s.count, 0);
  CHECK(!again->altered);
  for (doc_object *o = doc_next(&tree->root); o; o = doc_next(o)) CHECK(doc_find(again, o->id) != NULL);
  doc_tree_free(again);
  doc_text_free(&out);
  doc_tree_free(tree);
}

TEST(missing_parents_and_cycles_show_at_the_top) {
  static const char text[] =
      HEAD "[entity." A "]\nparent = \"" B "\"\n[entity." B "]\nparent = \"" A "\"\n[entity." C
           "]\nparent = \"0mmmmmmmmmmm\"\n[entity.2tqm83xssss6]\nparent = \"2tqm83xssss6\"\n";
  seen s;
  doc_tree *tree = parse_text(text, &s);
  CHECK_INT(tree->state, SPFX_DOC_OK);
  CHECK_INT(s.count, 3);
  check_seen(&s, 0, "document.missing-parent", 8);
  check_seen(&s, 1, "document.parent-cycle", 4);
  check_seen(&s, 2, "document.parent-cycle", 10);
  doc_object *a = doc_find(tree, spfx_id_parse(A)), *b = doc_find(tree, spfx_id_parse(B));
  CHECK(a->parent == &tree->root && a->misplaced && b->parent == a && !b->misplaced);
  CHECK(doc_find(tree, spfx_id_parse(C))->misplaced);
  check_written(tree, text, strlen(text));
  doc_tree_free(tree);
}

TEST(references_to_nothing_are_kept) {
  check_same(HEAD "[entity." A
                  "]\ntarget = \"#0mmmmmmmmmmm Gone\"\nprefab = \"@0mmmmmmmmmmm gone.prefab.toml\"\n");
}

TEST(over_a_limit_is_refused_by_name) {
  seen s;
  doc_text text = {0};
  char line[64];
  doc_text_add(&text, SPFX_STR(HEAD "[entity." A "]\n"));
  for (int i = 0; i <= DOC_MAX_FIELDS; i++) {
    snprintf(line, sizeof(line), "k%d = 1\n", i);
    doc_text_add(&text, bas_str(line));
  }
  doc_text_add(&text, SPFX_STR("[entity." B "]\nname = \"B\"\n"));
  doc_tree *tree = parse("many.scene.toml", text.ptr, text.len, &s);
  CHECK_INT(tree->state, SPFX_DOC_DAMAGED);
  check_seen(&s, 0, "document.limit", 4 + DOC_MAX_FIELDS);
  CHECK(strstr(s.items[0].message, "1024 fields"));
  CHECK_STR(value_of(tree, B, "name"), "\"B\"");
  doc_tree_free(tree);

  // An object just within its size, then one byte more.
  static const char start[] = "[entity." A "]\nname = \"", end[] = "\"\n";
  for (size_t extra = 0; extra < 2; extra++) {
    text.len = 0;
    doc_text_add(&text, SPFX_STR(HEAD));
    doc_text_add(&text, bas_str(start));
    size_t fill = DOC_MAX_BLOCK - strlen(start) - strlen(end) + extra;
    for (size_t i = 0; i < fill; i++) doc_text_add(&text, SPFX_STR("x"));
    doc_text_add(&text, bas_str(end));
    tree = parse("long.scene.toml", text.ptr, text.len, &s);
    CHECK_INT(tree->state, extra ? SPFX_DOC_DAMAGED : SPFX_DOC_OK);
    CHECK_INT(s.count, extra);
    if (extra)
      CHECK(strstr(s.items[0].message, "1 MiB"));
    else
      CHECK(doc_object_fits(tree->root.first_child));
    doc_tree_free(tree);
  }
  doc_text_free(&text);

  size_t size = DOC_MAX_FILE + 1;
  char *huge = SDL_malloc(size);
  memset(huge, '\n', size);
  memcpy(huge, HEAD, strlen(HEAD));
  tree = parse("huge.scene.toml", huge, size, &s);
  CHECK_INT(tree->state, SPFX_DOC_DAMAGED);
  CHECK_INT(s.count, 1);
  check_seen(&s, 0, "document.limit", 0);
  CHECK_STR(tree->type, "scene");
  doc_tree_free(tree);
  SDL_free(huge);
}

TEST(other_files_are_no_project_files) {
  static const char *const others[] = {"",
                                       "\n",
                                       "# comment\n",
                                       "name = \"x\"\n",
                                       "spfx = 1\n",
                                       "spfx = \"scene\"\n",
                                       "spfx = \"scene 0\"\n",
                                       "spfx = \"scene 1 \"\n",
                                       "[window]\nspfx = \"scene 1\"\n",
                                       "\xff\xfe\x00",
                                       "[entity." A "]\nspfx = \"scene 1\"\n"};
  for (int i = 0; i < BAS_COUNT(others); i++) {
    seen s;
    CHECK(!parse_text(others[i], &s));
    CHECK(s.count >= 1);
    if (s.count) CHECK_STR(s.items[s.count - 1].code, "document.not-a-project-file");
  }
}

TEST(documents_without_an_id_take_the_given_one) {
  seen s;
  static const char none[] = "spfx = \"scene 1\"\n", bad[] = "spfx = \"scene 1\"\nid = \"nope\"\n";
  doc_tree *tree = parse_text(none, &s);
  CHECK(!tree->id_written && tree->id.value == fallback.value);
  CHECK_INT(s.count, 0);
  check_written(tree, none, strlen(none));
  doc_tree_free(tree);
  tree = parse_text(bad, &s);
  CHECK(!tree->id_written && tree->id.value == fallback.value);
  check_seen(&s, 0, "document.bad-id", 2);
  doc_tree_free(tree);
}
