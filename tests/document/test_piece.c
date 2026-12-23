// Single objects and fields: reading them from their exact lines, making new ones and placing them.
#include "document/model.h"
#include "test.h"

#define HEAD "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n"
#define A    "25b9ee0zbgj0"

static bool field_of(void *user, const char *doc_type, const char *kind, const char *key,
                     spfx_doc_field_rule *out) {
  static const char *const order[] = {"transform.position", "transform.scale", "light.color", "light.range",
                                      "size"};
  (void)user, (void)doc_type, (void)kind;
  if (!strcmp(key, "light.radius")) {
    *out = (spfx_doc_field_rule){.type = SPFX_DOC_FIELD_FLOAT, .order = 3, .current_key = "light.range"};
    return true;
  }
  for (int i = 0; i < BAS_COUNT(order); i++) {
    if (strcmp(key, order[i]) != 0) continue;
    *out = (spfx_doc_field_rule){.type = i == 3 ? SPFX_DOC_FIELD_FLOAT : SPFX_DOC_FIELD_ANY,
                                 .order = (uint32_t)i};
    return true;
  }
  return false;
}

static const spfx_doc_schema schema = {.field = field_of};
static const doc_context context = {.schema = &schema, .quiet = true};

static doc_tree *tree_of(const char *text) {
  return doc_parse(&context, "test.scene.toml", (spfx_id){1}, text, strlen(text));
}

static void check_tree(const doc_tree *tree, const char *expected) {
  doc_text out = {0};
  doc_tree_write(tree, &out);
  CHECK_STR(out.ptr, expected);
  doc_text_free(&out);
}

static void add_field(doc_tree *tree, doc_object *object, const char *key, const char *value) {
  int index = doc_entry_place(&context, tree, object, key);
  doc_entry_insert(tree, object, index, doc_entry_new(tree, object, index, key, bas_str(value)));
}

TEST(piece_keys) {
  static const struct {
    const char *key;
    size_t component;
  } keys[] = {
      {"name", 0},
      {"light.range", 5},
      {"light", 0},
      {"script.x.speed", 8},
      {"script.x", 0},
      {"inside.2penecfseczp.light.range", 25},
      {"inside.2penecfseczp.name", 0},
      {"inside.2penecfseczp.096q14dr9gpq.script.a.b", 41},
      {"\"a.b\".c", 5},
  };
  for (int i = 0; i < BAS_COUNT(keys); i++) CHECK_INT(doc_key_component(keys[i].key), keys[i].component);
  doc_text normal = {0};
  CHECK(doc_key_normalize(SPFX_STR("\"light\" . 'range'"), &normal));
  CHECK_STR(normal.ptr, "light.range");
  normal.len = 0;
  CHECK(doc_key_normalize(SPFX_STR("'a b'.\"\\u00e9\""), &normal));
  CHECK_STR(normal.ptr, "\"a b\".\"é\"");
  static const char *const bad[] = {"",   ".",  "a.",  ".a",  "a b", "a..b",
                                    " a", "a ", "a=1", "a\n", "\"a", "a.b.c.d.e.f.g.h.i.j.k"};
  normal.len = 0;
  for (int i = 0; i < BAS_COUNT(bad); i++) CHECK(!doc_key_normalize(bas_str(bad[i]), &normal));
  CHECK_INT(normal.len, 0);
  doc_text_free(&normal);
}

TEST(piece_conflicting_keys) {
  doc_tree *tree = tree_of(HEAD "[window]\na = 1\n[entity." A "]\nbody = {}\nlight.range = 1\n");
  doc_object *a = tree->root.first_child;
  CHECK_INT(doc_key_conflict(a, "body.mass", 0), 0);
  CHECK_INT(doc_key_conflict(a, "light", 0), 1);
  CHECK_INT(doc_key_conflict(a, "light.color", 0), -1);
  CHECK_INT(doc_key_conflict(a, "light.range", 0), -1);
  CHECK_INT(doc_key_conflict(a, "bodywork.x", 0), -1);
  CHECK_INT(doc_key_conflict(&tree->root, "window", 0), 2);
  CHECK_INT(doc_key_conflict(&tree->root, "window.b", 0), -1);
  doc_tree_free(tree);
}

TEST(piece_new_fields_go_in_schema_order) {
  doc_tree *tree = tree_of(HEAD "[entity." A "]\nname = \"A\"\nlight.color = 1\nother.x = 1\n");
  doc_object *a = tree->root.first_child;
  add_field(tree, a, "other.y", "2");
  add_field(tree, a, "light.range", "2.0");
  add_field(tree, a, "transform.scale", "3");
  add_field(tree, a, "transform.position", "4");
  add_field(tree, a, "parent", "\"5a7z3dj8fssz\"");
  add_field(tree, a, "last", "5");
  check_tree(tree, HEAD
             "[entity." A "]\nname = \"A\"\nparent = \"5a7z3dj8fssz\"\ntransform.position = 4\n"
             "transform.scale = 3\nlight.color = 1\nlight.range = 2.0\nother.x = 1\nother.y = 2\nlast = 5\n");
  doc_tree_free(tree);
}

TEST(piece_new_fields_respect_groups) {
  doc_tree *tree = tree_of(HEAD "[window]\nw = 1\n[window.frame]\nf = 1\n[audio]\n");
  add_field(tree, &tree->root, "gravity", "9.8");
  add_field(tree, &tree->root, "window.x", "2");
  add_field(tree, &tree->root, "window.frame.y", "3");
  add_field(tree, &tree->root, "audio.volume", "4");
  static const char expected[] =
      HEAD "gravity = 9.8\n[window]\nw = 1\nx = 2\n[window.frame]\nf = 1\ny = 3\n[audio]\n"
           "volume = 4\n";
  check_tree(tree, expected);
  doc_tree *again = tree_of(expected);
  CHECK_INT(again->state, SPFX_DOC_OK);
  CHECK(doc_entry_find(&again->root, "window.frame.y") >= 0);
  doc_tree_free(again);
  doc_tree_free(tree);
}

TEST(piece_new_objects_and_moves) {
  doc_tree *tree = tree_of("spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\r\n[entity." A "]\r\nname = \"A\"");
  doc_object *a = tree->root.first_child;
  doc_object *b = doc_object_new(tree, "entity", spfx_id_parse("1hy43kwjrp1x"));
  doc_object *c = doc_object_new(tree, "entity", spfx_id_parse("5a7z3dj8fssz"));
  doc_object_set_name(tree, b, SPFX_STR("two\nlines"));
  doc_attach(tree, b, &tree->root, a);
  doc_attach(tree, c, a, NULL);
  add_field(tree, b, "name", "\"B\"");
  static const char text[] =
      "spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\r\n[entity." A "]\r\nname = \"A\"\r\n"
      "\r\n[entity.5a7z3dj8fssz]\r\n\r\n[entity.1hy43kwjrp1x] # two lines\r\nname = \"B\"";
  check_tree(tree, text);
  doc_move(a, b, NULL);
  CHECK(tree->root.first_child == b && tree->root.last_child == b && b->first_child == a && c->parent == a);
  doc_move(c, b, a);
  CHECK(b->last_child == c && a->next == c && c->previous == a && !a->first_child);
  doc_move(c, b, NULL);
  CHECK(b->first_child == c && c->next == a && !a->next);
  doc_detach(tree, c);
  CHECK(!doc_find(tree, spfx_id_parse("5a7z3dj8fssz")) && b->first_child == a && !a->previous);
  doc_object_free(tree, c);
  // Back to where it was, the file is the same again, without a line ending at the end.
  doc_move(a, &tree->root, NULL);
  doc_detach(tree, b);
  doc_object_free(tree, b);
  check_tree(tree, "spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\r\n[entity." A "]\r\nname = \"A\"");
  doc_tree_free(tree);
}

TEST(piece_last_line_ending_goes_whatever_kind_it_is) {
  // An edit can carry CRLF lines into a file that has LF ones and no line ending at its end.
  char why[DOC_WHY_SIZE];
  doc_tree *tree = tree_of(HEAD "note = 1");
  CHECK_STR(tree->eol, "\n");
  doc_object *a =
      doc_object_parse(&context, tree, SPFX_STR("\r\n[entity." A "] # a\r\nname = \"a\"\r\n"), why);
  CHECK(a != NULL);
  doc_attach(tree, a, &tree->root, NULL);
  static const char expected[] = HEAD "note = 1\n\r\n[entity." A "] # a\r\nname = \"a\"";
  check_tree(tree, expected);
  doc_tree *again = tree_of(expected);
  CHECK_INT(again->state, SPFX_DOC_OK);
  check_tree(again, expected);
  doc_tree_free(again);
  doc_tree_free(tree);
}

TEST(piece_objects_from_their_lines) {
  static const char lines[] = "\n# note\n[entity." A "] # A\nname = \"A\"\n# old name\nlight.radius = 1\n";
  char why[DOC_WHY_SIZE];
  doc_tree *tree = tree_of(HEAD);
  doc_object *a = doc_object_parse(&context, tree, bas_str(lines), why);
  CHECK(a != NULL);
  CHECK(doc_entry_find(a, "light.range") == 1);
  doc_text out = {0};
  doc_object_write(a, &out);
  CHECK_STR(out.ptr, lines);
  doc_text_free(&out);
  CHECK(doc_object_set_header(&context, tree, a, SPFX_STR("[entity." A "] # B\n"), why));
  CHECK_STR(a->above.ptr, "");
  CHECK_STR(a->header.ptr, "[entity." A "] # B\n");
  CHECK(!doc_object_set_header(&context, tree, a, SPFX_STR("[entity.1hy43kwjrp1x]\n"), why));
  CHECK(!doc_object_set_header(&context, tree, a, SPFX_STR("[entity." A "]\nname = 1\n"), why));
  CHECK(!doc_object_set_header(&context, tree, a, SPFX_STR("# \xff\n[entity." A "]\n"), why));
  CHECK_STR(a->header.ptr, "[entity." A "] # B\n");
  doc_object_free(tree, a);

  static const char *const bad[] = {
      "",
      "name = 1\n",
      "[entity]\n",
      "[window]\n",
      "[entity." A "]",
      "[entity." A "]\nname = \n",
      "[entity." A "]\n[entity.1hy43kwjrp1x]\n",
      "[entity." A "]\n# trailing\n",
      "[entity." A "]\na = 1\na = 2\n",
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    CHECK(!doc_object_parse(&context, tree, bas_str(bad[i]), why));
    CHECK(why[0] != 0);
  }
  CHECK_INT(tree->state, SPFX_DOC_OK);
  CHECK(doc_object_set_header(&context, tree, &tree->root, SPFX_STR("\n# end\n"), why));
  check_tree(tree, HEAD "\n# end\n");
  CHECK(!doc_object_set_header(&context, tree, &tree->root, SPFX_STR("x = 1\n"), why));
  CHECK(doc_object_set_header(&context, tree, &tree->root, SPFX_STR(""), why));
  check_tree(tree, HEAD);
  doc_tree_free(tree);
}

static void check_entry(const doc_tree *tree, const doc_object *object, int index, const char *key,
                        const char *lines, const char *expected) {
  char why[DOC_WHY_SIZE];
  doc_entry entry;
  bool ok = doc_entry_parse(&context, tree, object, index, key, bas_str(lines), &entry, why);
  if (ok != (expected != NULL)) test_fail(__FILE__, __LINE__, "%s: %s", lines, ok ? "was accepted" : why);
  if (!ok) return;
  doc_text out = {0};
  doc_entry_write(&entry, &out);
  if (expected) CHECK_STR(out.ptr, expected);
  CHECK_STR(entry.key.ptr, key);
  doc_text_free(&out);
  doc_entry_free(tree, &entry);
}

TEST(piece_fields_from_their_lines) {
  doc_tree *tree = tree_of(HEAD "[window]\nw = 1\n[entity." A "]\nname = \"A\"\n");
  doc_object *root = &tree->root, *a = root->first_child;
  static const char lines[] = "\n# why\n  light.range   = 2 # c\n";
  check_entry(tree, a, 1, "light.range", lines, lines);
  check_entry(tree, a, 1, "light.range", "light.radius = 2\n", "light.radius = 2\n");
  check_entry(tree, root, 4, "window.x", "x = 2\n", "x = 2\n");
  // Lines from elsewhere are spelled for where they go.
  check_entry(tree, root, 2, "window.x", "x = 2 # c\n", "window.x = 2 # c\n");
  check_entry(tree, root, 4, "window.x", "window.x = 2\n", "x = 2\n");
  check_entry(tree, root, 4, "[audio]", "\n[audio] # c\n", "\n[audio] # c\n");
  check_entry(tree, a, 1, "light.range", "light.color = 2\n", NULL);
  check_entry(tree, a, 1, "light.range", "light.range = 2", NULL);
  check_entry(tree, a, 1, "light.range", "light.range = \n", NULL);
  check_entry(tree, a, 1, "light.range", "light.range = 01\n", NULL);
  check_entry(tree, a, 1, "light.range", "light.range = 1\nx = 2\n", NULL);
  check_entry(tree, a, 1, "light.range", "# only\n", NULL);
  check_entry(tree, a, 1, "light.range", "", NULL);
  check_entry(tree, root, 4, "[audio]", "[video]\n", NULL);
  check_entry(tree, root, 4, "[audio]", "audio = 1\n", NULL);
  char why[DOC_WHY_SIZE];
  doc_entry entry;
  CHECK(
      doc_entry_parse(&context, tree, a, 1, "light.range", SPFX_STR("light.range = \"far\"\n"), &entry, why));
  CHECK(entry.invalid);
  doc_entry_free(tree, &entry);
  doc_tree_free(tree);
}
