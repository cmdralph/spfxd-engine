#include "fixture.h"

#define HEAD   "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n"
#define A      "25b9ee0zbgj0"
#define B      "1hy43kwjrp1x"
#define C      "64f5v37e3s3e"
#define NONE   "7zzzzzzzzzzz"
#define E(id)  "\n[entity." id "]\n"
#define IN(id) "parent = \"" id "\"\n"

static spfx_id open_scene(fixture *f, const char *text) {
  fixture_start(f);
  return fixture_load(f, "a.scene.toml", text);
}

TEST(the_comment_above_an_object_is_read_without_its_marks) {
  fixture f;
  spfx_id doc =
      open_scene(&f, HEAD "\n# About everything.\n\n  #Two trees,\t\r\n#\n#  a bird\xC3\xA9 \n"
                          "[entity." A "] # Not this.\nname = \"A\"\n" E(B) "# Nor this.\nname = \"B\"\n");
  spfx_at first = AT(doc, A), second = AT(doc, B);
  static const char wanted[] = "Two trees,\n\n a bird\xC3\xA9";
  const size_t length = sizeof(wanted) - 1;
  char out[64];
  CHECK_INT(spfx_doc_comment(f.store, first, out, sizeof(out)), length);
  CHECK_STR(out, wanted);
  // Whatever room there is, it ends in a zero byte and never inside a letter.
  for (size_t size = 1; size <= length + 1; size++) {
    memset(out, 'x', sizeof(out));
    CHECK_INT(spfx_doc_comment(f.store, first, out, size), length);
    size_t cut = size - 1 - (size == length);
    CHECK_INT(strlen(out), cut);
    CHECK(!memcmp(out, wanted, cut));
    CHECK(out[size] == 'x');
  }
  CHECK_INT(spfx_doc_comment(f.store, first, NULL, 0), length);
  CHECK_INT(spfx_doc_comment(f.store, second, out, sizeof(out)), 0);
  CHECK_STR(out, "");
  CHECK_INT(spfx_doc_comment(f.store, AT(doc, C), out, sizeof(out)), 0);
  CHECK_INT(spfx_doc_comment(f.store, (spfx_at){doc}, out, sizeof(out)), 0);
  fixture_stop(&f);
}

TEST(edit_set_replaces_only_the_value) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "# Far.\nlight.range   =  6.0   # metres\nother = 1\n");
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7"));
  CHECK_TEXT(&f, doc, HEAD E(A) "# Far.\nlight.range   =  7.0   # metres\nother = 1\n");
  CHECK(spfx_store_dirty(f.store, doc));
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "# Far.\nlight.range   =  6.0   # metres\nother = 1\n");
  // The same number in another spelling is no change.
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "6.000"));
  CHECK(!spfx_store_dirty(f.store, doc));
  CHECK_INT(f.reports, 0);
  fixture_stop(&f);
}

TEST(edit_new_fields_go_where_the_schema_says) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "name = \"a\"\nbody.mass = 2.0\n");
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(doc, A), "transform.position", "[1, 2, 3]"));
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.color", "\"#FF0000\""));
  CHECK_TEXT(&f, doc,
             HEAD E(A) "name = \"a\"\ntransform.position = [1.0, 2.0, 3.0]\nlight.color = \"#ff0000\"\n"
                       "light.range = 7.0\nbody.mass = 2.0\n");
  for (int i = 0; i < 3; i++) CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\nbody.mass = 2.0\n");
  fixture_stop(&f);
}

TEST(edit_a_default_removes_the_line_and_keeps_the_component) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "# Gone with it.\nlight.range = 6.0\nlight.color = \"#ff0000\"\n");
  spfx_at a = AT(doc, A);
  CHECK(spfx_doc_set(f.store, a, "light.range", "5.0"));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.color = \"#ff0000\"\n");
  CHECK(spfx_doc_set(f.store, a, "light.color", NULL));
  CHECK_TEXT(&f, doc, HEAD E(A) "light = {}\n");
  CHECK(spfx_doc_has_component(f.store, a, "light"));
  CHECK(spfx_doc_set(f.store, a, "light.range", "8.0"));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 8.0\n");
  for (int i = 0; i < 3; i++) CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "# Gone with it.\nlight.range = 6.0\nlight.color = \"#ff0000\"\n");
  for (int i = 0; i < 3; i++) CHECK(spfx_doc_redo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 8.0\n");
  CHECK(spfx_doc_set(f.store, a, "body.mass", "1.0")); // A default still brings its component.
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 8.0\nbody = {}\n");
  fixture_stop(&f);
}

TEST(edit_overrides_of_a_prefab_keep_default_values) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "prefab = \"@59s346q3d25v lamp.prefab.toml\"\n");
  const char *lamp =
      "spfx = \"prefab 1\"\nid = \"59s346q3d25v\"\n\n[entity.64f5v37e3s3e] # Glow\nname = \"Glow\"\n";
  CHECK(fixture_load(&f, "lamp.prefab.toml", lamp).value != 0);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "5.0"));
  CHECK(spfx_doc_set(f.store, AT(doc, A), "inside." C ".light.range", "4.0"));
  CHECK_TEXT(&f, doc,
             HEAD E(A) "prefab = \"@59s346q3d25v lamp.prefab.toml\"\nlight.range = 5.0\n"
                       "inside." C ".light.range = 4.0 # Glow\n");
  fixture_stop(&f);
}

TEST(edit_refuses_what_makes_no_sense) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "name = \"a\"\nthing = 5\n");
  spfx_at a = AT(doc, A);
  const char *const bad[][3] = {
      {"light.range", "\"far\"", "document.bad-value"},
      {"light.range", "6.0 # no", "document.bad-value"},
      {"light.range", "101.0", "document.bad-value"},
      {"light.range", "", "document.bad-value"},
      {"light.range", "[1.0", "document.bad-value"},
      {"note", "1\nname = \"b\"", "document.bad-value"},
      {"a b", "1", "document.bad-key"},
      {"", "1", "document.bad-key"},
      {"parent", "\"" B "\"", "document.reserved-key"},
      {"thing.part", "1", "document.edit-refused"},
      {"[group]", "1", "document.bad-key"},
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    fixture_clear(&f);
    CHECK(!spfx_doc_set(f.store, a, bad[i][0], bad[i][1]));
    if (!fixture_reported(&f, bad[i][2])) printf("%s = %s gave %s\n", bad[i][0], bad[i][1], f.codes);
    CHECK(fixture_reported(&f, bad[i][2]));
  }
  CHECK(!spfx_doc_set(f.store, a, NULL, "1"));
  CHECK(!spfx_doc_set(f.store, (spfx_at){doc, {0}}, "id", "\"" A "\""));
  CHECK(!spfx_doc_set(f.store, (spfx_at){doc, {0}}, "spfx", "\"scene 2\""));
  CHECK(!spfx_doc_set(f.store, AT(doc, B), "name", "\"x\"")); // No such object.
  CHECK(fixture_reported(&f, "document.no-object"));
  CHECK(!spfx_doc_set(f.store, (spfx_at){{5}, {0}}, "name", "\"x\"")); // No such document.
  CHECK(!spfx_doc_set_float(f.store, a, "light.range", INFINITY));
  CHECK(!spfx_doc_set_floats(f.store, a, "transform.position", (float[]){1, NAN, 2}, 3));
  CHECK(!spfx_doc_set_string(f.store, a, "name", "\xff"));
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\nthing = 5\n");
  CHECK(!spfx_doc_undo_label(f.store, doc));
  fixture_stop(&f);
}

TEST(edit_typed_values_come_back) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "light.range = \"wrong\"\nbody.fixed = true\n");
  spfx_at a = AT(doc, A);
  float number = 9, position[3] = {0};
  bool flag = false;
  int64_t count = 0;
  char text[16];
  spfx_ref ref = {.asset = spfx_id_parse("59s346q3d25v")}, back;
  CHECK(!spfx_doc_get_float(f.store, a, "light.range", &number)); // Of the wrong type, so unset.
  CHECK(number == 9);
  CHECK(!spfx_doc_get_float(f.store, a, "body.mass", &number));
  CHECK(spfx_doc_get_bool(f.store, a, "body.fixed", &flag) && flag);
  CHECK(spfx_doc_set_float(f.store, a, "light.range", 0.1f));
  CHECK_STR(spfx_doc_get(f.store, a, "light.range"), "0.1");
  CHECK(spfx_doc_get_float(f.store, a, "light.range", &number) && number == 0.1f);
  CHECK(spfx_doc_set_floats(f.store, a, "transform.position", (float[]){1, -2, 3}, 3));
  CHECK(spfx_doc_get_floats(f.store, a, "transform.position", position, 3) && position[1] == -2);
  CHECK(!spfx_doc_get_floats(f.store, a, "transform.position", position, 2));
  CHECK(spfx_doc_set_int(f.store, a, "count", 16));
  CHECK(spfx_doc_get_float(f.store, a, "count", &number) && number == 16); // A whole number is a number.
  CHECK(spfx_doc_set_int(f.store, a, "count", INT64_MIN));
  CHECK(spfx_doc_get_int(f.store, a, "count", &count) && count == INT64_MIN);
  CHECK(spfx_doc_set_bool(f.store, a, "body.fixed", false)); // The default.
  CHECK(!spfx_doc_get(f.store, a, "body.fixed"));
  CHECK(spfx_doc_set_string(f.store, a, "name", "a \"b\"\n\xc3\xa9"));
  CHECK(spfx_doc_get_string(f.store, a, "name", text, sizeof(text)));
  CHECK_STR(text, "a \"b\"\n\xc3\xa9");
  CHECK(spfx_doc_get_string(f.store, a, "name", text, 8)); // The last letter needs two bytes.
  CHECK_STR(text, "a \"b\"\n");
  CHECK(spfx_doc_set_ref(f.store, a, "prefab", &ref, "lamp.prefab.toml"));
  CHECK_STR(spfx_doc_get(f.store, a, "prefab"), "\"@59s346q3d25v lamp.prefab.toml\"");
  CHECK(spfx_doc_get_ref(f.store, a, "prefab", &back) && back.asset.value == ref.asset.value);
  CHECK(!spfx_doc_get_ref(f.store, a, "name", &back));
  fixture_stop(&f);
}

TEST(edit_a_renamed_field_goes_by_its_new_name) {
  fixture f;
  const char *old = HEAD E(A) "light.reach = 6.0 # metres\n";
  spfx_id doc = open_scene(&f, old);
  spfx_at a = AT(doc, A);
  CHECK_STR(spfx_doc_get(f.store, a, "light.range"), "6.0");
  CHECK_STR(spfx_doc_get(f.store, a, "light.reach"), "6.0");
  CHECK_TEXT(&f, doc, old); // The line is only rewritten when it changes.
  CHECK(spfx_doc_set(f.store, a, "light.reach", "7.0"));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 7.0 # metres\n");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, old);
  fixture_stop(&f);
}

TEST(edit_components_come_and_go_whole) {
  fixture f;
  const char *old = HEAD E(A) "light.range = 6.0\nname = \"a\"\nlight.color = \"#ff0000\"\n";
  spfx_id doc = open_scene(&f, old);
  spfx_at a = AT(doc, A);
  CHECK(spfx_doc_add_component(f.store, a, "light")); // It is there.
  CHECK(!spfx_store_dirty(f.store, doc));
  CHECK(spfx_doc_remove_component(f.store, a, "light"));
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\n");
  CHECK(!spfx_doc_has_component(f.store, a, "light"));
  CHECK(spfx_doc_remove_component(f.store, a, "light")); // It is gone.
  CHECK(spfx_doc_add_component(f.store, a, "script.player"));
  CHECK(spfx_doc_has_component(f.store, a, "script.player"));
  CHECK(!spfx_doc_has_component(f.store, a, "script.play"));
  CHECK(!spfx_doc_add_component(f.store, a, "light.range"));
  CHECK(!spfx_doc_add_component(f.store, a, "not one"));
  CHECK(!spfx_doc_add_component(f.store, a, NULL));
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, old);
  fixture_stop(&f);
}

TEST(edit_adds_and_removes_objects) {
  fixture f;
  const char *old = HEAD E(A) "name = \"a\"\n" E(B) "# Kept.\nname = \"b\"\n" E(C) IN(B) "name = \"c\"\n";
  spfx_id doc = open_scene(&f, old);
  spfx_at root = {doc, {0}};
  spfx_at made = spfx_doc_add(f.store, AT(doc, B), "entity", SPFX_DOC_FIRST);
  spfx_id children[4];
  CHECK_INT(spfx_doc_children(f.store, AT(doc, B), children, 4), 2);
  CHECK(children[0].value == made.object.value);
  CHECK(spfx_doc_set_string(f.store, made, "name", "New"));
  char id[SPFX_ID_TEXT_SIZE], expected[512];
  spfx_id_format(made.object, id);
  snprintf(expected, sizeof(expected),
           HEAD E(A) "name = \"a\"\n" E(B) "# Kept.\nname = \"b\"\n\n[entity.%s] # New\nname = \"New\"\n" IN(
               B) E(C) IN(B) "name = \"c\"\n",
           id);
  CHECK_TEXT(&f, doc, expected);
  CHECK(!spfx_doc_add(f.store, root, "row", (spfx_id){0}).object.value);
  CHECK(!spfx_doc_add(f.store, root, "a]\n[b", (spfx_id){0}).object.value);
  CHECK(!spfx_doc_add(f.store, AT(doc, NONE), "entity", (spfx_id){0}).doc.value);
  CHECK(spfx_doc_remove(f.store, AT(doc, B))); // And both below it.
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\n");
  CHECK(!spfx_doc_remove(f.store, root));
  CHECK(!spfx_doc_remove(f.store, AT(doc, B)));
  for (int i = 0; i < 3; i++) CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, old);
  fixture_stop(&f);
}

TEST(edit_moves_objects_with_everything_below) {
  fixture f;
  const char *old = HEAD E(A) "name = \"a\"\n" E(B) "# Kept.\nname = \"b\"\n" E(C) IN(B) "name = \"c\"\n";
  spfx_id doc = open_scene(&f, old);
  CHECK(spfx_doc_move(f.store, AT(doc, B), spfx_id_parse(A), (spfx_id){0}));
  CHECK_TEXT(&f, doc,
             HEAD E(A) "name = \"a\"\n" E(B) "# Kept.\nname = \"b\"\n" IN(A) E(C) IN(B) "name = \"c\"\n");
  CHECK(!spfx_doc_move(f.store, AT(doc, A), spfx_id_parse(C), (spfx_id){0})); // Below itself.
  CHECK(!spfx_doc_move(f.store, AT(doc, A), spfx_id_parse(A), (spfx_id){0}));
  CHECK(!spfx_doc_move(f.store, AT(doc, A), spfx_id_parse(NONE), (spfx_id){0}));
  CHECK(!spfx_doc_move(f.store, (spfx_at){doc, {0}}, spfx_id_parse(A), (spfx_id){0}));
  CHECK_INT(f.reports, 4);
  CHECK(spfx_doc_move(f.store, AT(doc, B), (spfx_id){0}, SPFX_DOC_FIRST));
  CHECK_TEXT(&f, doc, HEAD E(B) "# Kept.\nname = \"b\"\n" E(C) IN(B) "name = \"c\"\n" E(A) "name = \"a\"\n");
  CHECK(spfx_doc_undo(f.store, doc) && spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, old);
  fixture_stop(&f);
}

TEST(edit_a_name_is_repeated_after_the_header) {
  fixture f;
  const char *old = HEAD "\n# Mine.\n[entity." A "]   # By hand\nname = \"By hand\"\n";
  spfx_id doc = open_scene(&f, old);
  CHECK(spfx_doc_set_string(f.store, AT(doc, A), "name", "Two\nlines"));
  char *text = spfx_store_write(f.store, doc, NULL);
  CHECK(strstr(text, "# Mine.\n[entity." A "]") != NULL && !strstr(text, "By hand"));
  spfx_store_free(f.store, text);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, old);
  fixture_stop(&f);
}

TEST(edit_find_by_name_or_id) {
  fixture f;
  spfx_id doc =
      open_scene(&f, HEAD E(A) "name = \"a\"\n" E(B) IN(A) "name = \"b\"\n" E(C) IN(A) "name = \"b\"\n");
  CHECK(spfx_doc_find(f.store, doc, "a").object.value == spfx_id_parse(A).value);
  CHECK(spfx_doc_find(f.store, doc, "#" C).object.value == spfx_id_parse(C).value);
  CHECK(!spfx_doc_find(f.store, doc, "a/b").object.value);
  CHECK(fixture_reported(&f, "document.ambiguous"));
  CHECK(!spfx_doc_find(f.store, doc, "b").object.value);
  CHECK(fixture_reported(&f, "document.not-found"));
  CHECK_STR(spfx_doc_kind(f.store, AT(doc, A)), "entity");
  CHECK(!spfx_doc_kind(f.store, AT(doc, NONE)));
  const char *keys[4];
  CHECK_INT(spfx_doc_keys(f.store, AT(doc, B), keys, 1), 2);
  CHECK_STR(keys[0], "parent");
  fixture_stop(&f);
}

// ---- Edits as data: every way each of the four can be refused, or found done already ----

static bool applies(fixture *f, spfx_doc_edit edit) {
  size_t refused = 9;
  bool done = spfx_doc_apply(f->store, &edit, 1, "Apply", &refused, 1) == 0;
  if (!done) CHECK_INT(refused, 0);
  return done;
}

TEST(edit_apply_set) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "name = \"a\"\nlight.range = 6.0\nthing = 1\n");
  spfx_doc_edit set = {.kind = SPFX_DOC_EDIT_SET, .at = AT(doc, A), .key = "light.range"};
  set.before = "7.0", set.after = "8.0";
  CHECK(!applies(&f, set)); // It is neither.
  set.after = "6";
  CHECK(applies(&f, set)); // It holds already, in another spelling.
  CHECK(!spfx_store_dirty(f.store, doc));
  set.before = "6.00", set.after = "8.0";
  CHECK(applies(&f, set));
  CHECK_STR(spfx_doc_get(f.store, set.at, "light.range"), "8.0");
  set = (spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET, .at = set.at, .key = "body.mass", .after = "2.0"};
  set.had_component = true;
  CHECK(!applies(&f, set)); // Its component is gone.
  set.had_component = false;
  CHECK(applies(&f, set));
  set.at = AT(doc, B);
  CHECK(!applies(&f, set)); // Its object is gone.
  fixture_stop(&f);
}

TEST(edit_apply_set_with_hostile_data) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "thing = 1\n");
  spfx_doc_edit bad = {.kind = SPFX_DOC_EDIT_SET, .at = AT(doc, A), .key = "extra", .after = "1\n[entity.x]"};
  CHECK(!applies(&f, bad));
  bad.after = "1", bad.key = "ex tra";
  CHECK(!applies(&f, bad));
  bad.key = "thing.part";
  CHECK(!applies(&f, bad));
  bad.key = "parent", bad.after = "\"" A "\"";
  CHECK(!applies(&f, bad));
  bad.key = NULL;
  CHECK(!applies(&f, bad));
  bad.kind = SPFX_DOC_EDIT_NONE;
  CHECK(!applies(&f, bad));
  bad = (spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET, .at = {doc, {0}}, .key = "id"};
  bad.before = "\"2f5kznwj47ta\"", bad.after = "\"59s346q3d25v\"";
  CHECK(!applies(&f, bad));
  CHECK(!spfx_store_dirty(f.store, doc));
  // A line that says something else than the edit is not used.
  bad = (spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET, .at = AT(doc, A), .key = "extra", .after = "1"};
  bad.after_line = "other = 1\n";
  CHECK(applies(&f, bad));
  CHECK_TEXT(&f, doc, HEAD E(A) "thing = 1\nextra = 1\n");
  fixture_stop(&f);
}

TEST(edit_apply_insert) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "name = \"a\"\n" E(B) IN(A) "name = \"b\"\n");
  spfx_doc_edit add = {.kind = SPFX_DOC_EDIT_INSERT, .at = AT(doc, C), .block = E(C) "name = \"c\"\n"};
  add.to.parent = spfx_id_parse(NONE);
  CHECK(!applies(&f, add)); // Its parent is gone.
  add.to = (spfx_doc_place){spfx_id_parse(A), spfx_id_parse(NONE)};
  CHECK(applies(&f, add)); // The sibling is only advice: it goes last, and its parent line follows.
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\n" E(B) IN(A) "name = \"b\"\n" E(C) "name = \"c\"\n" IN(A));
  add.block = E(C) IN(A) "name = 'c' # Same thing.\n";
  CHECK(applies(&f, add)); // It is there already.
  add.block = E(C) IN(A) "name = \"d\"\n";
  CHECK(!applies(&f, add)); // The ID is taken.
  CHECK(spfx_doc_remove(f.store, AT(doc, C)));
  const char *const blocks[] = {NULL, "", "name = \"c\"\n", E(B) "", E(C) E(B) "", E(C) "name = \n"};
  for (size_t i = 0; i < sizeof(blocks) / sizeof(blocks[0]); i++) {
    add.block = blocks[i];
    CHECK(!applies(&f, add));
  }
  fixture_stop(&f);
}

TEST(edit_apply_remove) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "name = \"a\"\n" E(B) IN(A) "name = \"b\"\n");
  spfx_doc_edit remove = {.kind = SPFX_DOC_EDIT_REMOVE, .at = AT(doc, A), .block = E(A) "name = \"a\"\n"};
  CHECK(!applies(&f, remove)); // It has a child.
  remove.at = AT(doc, B), remove.block = E(B) IN(A) "name = \"x\"\n";
  CHECK(!applies(&f, remove)); // It has changed.
  remove.block = NULL;
  CHECK(!applies(&f, remove));
  remove.block = E(B) "# Other spacing and order.\nname   = 'b'\n" IN(A);
  CHECK(applies(&f, remove));
  CHECK(applies(&f, remove)); // It is gone already.
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\n");
  fixture_stop(&f);
}

TEST(edit_apply_move) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) E(B) IN(A) E(C));
  spfx_id a = spfx_id_parse(A), b = spfx_id_parse(B), c = spfx_id_parse(C);
  spfx_doc_edit move = {.kind = SPFX_DOC_EDIT_MOVE, .at = {doc, b}};
  move.from.parent = c;
  CHECK(!applies(&f, move)); // It is elsewhere.
  move.to.parent = a;
  CHECK(applies(&f, move)); // It is there already.
  CHECK(!spfx_store_dirty(f.store, doc));
  move.from.parent = a, move.to.parent = b;
  CHECK(!applies(&f, move)); // A cycle.
  move.to.parent = spfx_id_parse(NONE);
  CHECK(!applies(&f, move)); // The new parent is gone.
  move.to = (spfx_doc_place){c, {0}};
  CHECK(applies(&f, move));
  CHECK_TEXT(&f, doc, HEAD E(A) E(C) E(B) IN(C));
  move.at.object = spfx_id_parse(NONE);
  CHECK(!applies(&f, move));
  fixture_stop(&f);
}

TEST(edit_apply_reports_which_were_refused) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "light.range = 6.0\n");
  spfx_doc_edit edits[4];
  for (int i = 0; i < 4; i++) {
    edits[i] = (spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET, .at = AT(doc, i % 2 ? B : A), .after = "1"};
    edits[i].key = i ? "x" : "y";
  }
  size_t refused[1] = {9};
  CHECK_INT(spfx_doc_apply(f.store, edits, 4, "Some", refused, 1), 2);
  CHECK_INT(refused[0], 1);
  CHECK_STR(spfx_doc_undo_label(f.store, doc), "Some"); // The others are one step.
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 6.0\n");
  fixture_stop(&f);
}

// ---- Documents ----

TEST(edit_damaged_and_newer_documents_are_read_only) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "name = \"a\n" E(B) "name = \"b\"\n");
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_DAMAGED);
  CHECK_STR(spfx_doc_get(f.store, AT(doc, B), "name"), "\"b\"");
  CHECK(!spfx_doc_set(f.store, AT(doc, B), "name", "\"c\""));
  CHECK(fixture_reported(&f, "document.read-only"));
  CHECK(!spfx_store_write(f.store, doc, NULL));
  CHECK(!spfx_store_dirty(f.store, doc));
  doc =
      fixture_load(&f, "b.scene.toml", "spfx = \"scene 99\"\nid = \"59s346q3d25v\"\n" E(A) "name = \"a\"\n");
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NEWER);
  CHECK(!spfx_doc_remove(f.store, AT(doc, A)));
  CHECK(!spfx_store_write(f.store, doc, NULL));
  fixture_stop(&f);
}

TEST(edit_new_saved_and_removed_documents) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = spfx_store_new(f.store, "scene", "new.scene.toml");
  CHECK(doc.value != 0);
  CHECK_STR(spfx_store_type(f.store, doc), "scene");
  CHECK(spfx_store_dirty(f.store, doc)); // It is on no disk yet.
  size_t size = 0;
  char *text = spfx_store_write(f.store, doc, &size);
  CHECK_INT(size, strlen(text));
  spfx_store_saved(f.store, doc, text, size);
  CHECK(!spfx_store_dirty(f.store, doc));
  CHECK(!fixture_load(&f, "copy.scene.toml", text).value); // The same ID twice.
  CHECK(fixture_reported(&f, "document.already-open"));
  spfx_store_free(f.store, text);
  CHECK(spfx_store_removed(f.store, doc));
  CHECK(!spfx_store_removed(f.store, doc));
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
  CHECK(!spfx_store_new(f.store, "", "x").value);
  CHECK(!spfx_store_new(f.store, "Not a type", "x").value);
  CHECK(!spfx_store_new(f.store, NULL, "x").value);
  CHECK(!spfx_store_new(f.store, "banana", "x.toml").value);
  spfx_id script = spfx_store_new(f.store, "script", "scripts/new.luau");
  CHECK_STR(spfx_store_type(f.store, script), "script");
  CHECK(spfx_doc_set_string(f.store, (spfx_at){script, {0}}, "text", "local a = 1\n"));
  CHECK_TEXT(&f, script, "local a = 1\n");
  spfx_store_destroy(NULL);
  spfx_store_free(f.store, NULL);
  fixture_stop(&f);
}

TEST(edit_the_store_lists_its_documents) {
  fixture f;
  fixture_start(&f);
  spfx_id ids[3] = {{9}, {9}, {9}};
  CHECK_INT(spfx_store_documents(f.store, ids, 3), 0);
  spfx_id high = fixture_load(&f, "b.scene.toml", "spfx = \"scene 1\"\nid = \"59s346q3d25v\"\n");
  spfx_id low = fixture_load(&f, "a.scene.toml", HEAD);
  spfx_id middle = fixture_load(&f, "c.scene.toml", "spfx = \"scene 1\"\nid = \"3v7sqz8vye4w\"\n");
  CHECK_INT(spfx_store_documents(f.store, ids, 2), 3); // Only as many as there is room for.
  CHECK(ids[0].value == low.value && ids[1].value == middle.value && ids[2].value == 9);
  CHECK(spfx_store_removed(f.store, middle));
  CHECK_INT(spfx_store_documents(f.store, ids, 3), 2);
  CHECK(ids[0].value == low.value && ids[1].value == high.value);
  CHECK_INT(spfx_store_documents(f.store, NULL, 0), 2);

  CHECK_STR(spfx_store_path(f.store, low), "a.scene.toml");
  spfx_store_moved(f.store, low, "levels/a.scene.toml");
  CHECK_STR(spfx_store_path(f.store, low), "levels/a.scene.toml");
  CHECK_INT(spfx_store_reload(f.store, low, HEAD "note = 1\n", strlen(HEAD "note = 1\n")), 0);
  CHECK_STR(spfx_store_path(f.store, low), "levels/a.scene.toml"); // New text has the new path too.
  spfx_store_moved(f.store, low, NULL);
  spfx_store_moved(f.store, middle, "x");
  CHECK(!spfx_store_path(f.store, middle));
  fixture_stop(&f);
}

TEST(edit_a_step_is_open_until_its_outermost_end) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A));
  CHECK(!spfx_doc_step_open(f.store));
  spfx_doc_begin(f.store, "Outer");
  spfx_doc_begin(f.store, "Inner");
  CHECK(spfx_doc_commit(f.store));
  CHECK(spfx_doc_step_open(f.store));
  CHECK(!spfx_store_removed(f.store, doc)); // It waits.
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
  spfx_doc_cancel(f.store);
  CHECK(!spfx_doc_step_open(f.store));
  CHECK(spfx_store_removed(f.store, doc));
  fixture_stop(&f);
}

TEST(edit_a_store_without_a_description_has_defaults) {
  spfx_store *store = spfx_store_create(NULL);
  spfx_id a = spfx_store_new_id(store), b = spfx_store_new_id(store); // From the operating system.
  CHECK(a.value && b.value && a.value != b.value);
  spfx_id doc = spfx_store_load(store, "a.scene.toml", (spfx_id){0}, HEAD E(A), strlen(HEAD E(A)));
  CHECK(spfx_doc_set(store, AT(doc, A), "light.range", "5.0")); // Without a schema nothing has a default.
  CHECK_STR(spfx_doc_get(store, AT(doc, A), "light.range"), "5.0");
  spfx_store_destroy(store);
}

// ---- Listeners ----

typedef struct heard {
  fixture *f;
  spfx_at at;
  int edits, ends, refused;
  spfx_doc_origin last;
  uint32_t token;
  bool leave;
} heard;

static void hear(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  heard *h = user;
  h->last = origin;
  if (!edit) {
    h->ends++;
    return;
  }
  h->edits++;
  spfx_store *store = h->f->store;
  h->refused +=
      !spfx_doc_set(store, h->at, "note", "1") && !spfx_doc_begin(store, "No") && !spfx_doc_commit(store) &&
      !spfx_doc_undo(store, (spfx_id){0}) && spfx_doc_apply(store, edit, 1, "No", NULL, 0) == 1 &&
      spfx_store_reload(store, h->at.doc, HEAD, strlen(HEAD)) == -1 && !spfx_store_removed(store, h->at.doc);
  if (h->leave) spfx_store_unlisten(store, h->token);
}

TEST(edit_listeners_hear_every_edit_and_make_none) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A));
  heard h = {.f = &f, .at = AT(doc, A)}, once = {.f = &f, .at = AT(doc, A), .leave = true};
  once.token = spfx_store_listen(f.store, hear, &once);
  h.token = spfx_store_listen(f.store, hear, &h);
  CHECK(h.token && once.token && h.token != once.token);
  CHECK(!spfx_store_listen(f.store, NULL, NULL));
  spfx_doc_begin(f.store, "Drag");
  for (int i = 0; i < 10; i++) CHECK(spfx_doc_set_int(f.store, h.at, "count", i));
  CHECK_INT(h.edits, 10); // While the step is still open.
  CHECK_INT(h.ends, 0);
  CHECK(spfx_doc_commit(f.store)); // What the listener tried did not harm the step.
  CHECK_INT(h.ends, 1);
  CHECK_INT(h.refused, 10);
  CHECK(fixture_reported(&f, "document.edit-in-listener"));
  CHECK_INT(once.edits, 1); // It left while it was being called.
  CHECK_INT(h.last, SPFX_DOC_ORIGIN_EDIT);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_INT(h.last, SPFX_DOC_ORIGIN_UNDO);
  CHECK_INT(h.edits, 11);
  CHECK(spfx_doc_redo(f.store, doc));
  CHECK_INT(h.last, SPFX_DOC_ORIGIN_REDO);
  spfx_store_unlisten(f.store, h.token);
  spfx_store_unlisten(f.store, 99);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_INT(h.edits, 12);
  CHECK_TEXT(&f, doc, HEAD E(A));
  fixture_stop(&f);
}

TEST(edit_a_copied_value_keeps_its_fault) {
  fixture f;
  spfx_id doc = open_scene(&f, HEAD E(A) "light.range = -3.0\n" E(B) "light.range = 7.0\n");
  int reports = f.reports;
  CHECK(!spfx_doc_set(f.store, AT(doc, B), "light.range", "-3.0"));
  CHECK(f.reports > reports);
  CHECK(spfx_doc_copy_value(f.store, AT(doc, B), "light.range",
                            spfx_doc_get(f.store, AT(doc, A), "light.range")));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = -3.0\n" E(B) "light.range = -3.0\n");
  float range = 0;
  CHECK(!spfx_doc_get_float(f.store, AT(doc, B), "light.range", &range)); // Like the original, it isn't used.
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = -3.0\n" E(B) "light.range = 7.0\n");
  CHECK(spfx_doc_redo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = -3.0\n" E(B) "light.range = -3.0\n");
  // Good values are written as always, and what is no value at all is still refused.
  CHECK(spfx_doc_copy_value(f.store, AT(doc, B), "light.range", "7"));
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = -3.0\n" E(B) "light.range = 7.0\n");
  CHECK(!spfx_doc_copy_value(f.store, AT(doc, B), "light.range", "7 metres"));
  CHECK(!spfx_doc_copy_value(f.store, AT(doc, B), "parent", "\"" A "\""));
  fixture_stop(&f);
}
