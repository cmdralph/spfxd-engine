#include "random_file.h"

#define HEAD   "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n"
#define A      "25b9ee0zbgj0"
#define B      "1hy43kwjrp1x"
#define C      "64f5v37e3s3e"
#define E(id)  "\n[entity." id "]\n"
#define IN(id) "parent = \"" id "\"\n"
#define BASE   HEAD E(A) "name = \"a\"\nlight.range = 6.0\n" E(B) "name = \"b\"\n" E(C) IN(B) "name = \"c\"\n"

static spfx_id open_base(fixture *f, const char *text) {
  fixture_start(f);
  return fixture_load(f, "a.scene.toml", text);
}
static int reload(fixture *f, spfx_id doc, const char *text) {
  fixture_clear(f);
  return spfx_store_reload(f->store, doc, text, strlen(text));
}

TEST(reload_of_a_clean_document_is_exact) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  const char *disk =
      "# New.\r\nspfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\r\n\r\n[entity." C "]\r\nname='c'";
  CHECK_INT(reload(&f, doc, disk), 0);
  CHECK_TEXT(&f, doc, disk);
  CHECK(!spfx_store_dirty(f.store, doc));
  CHECK_INT(f.reports, 0);
  CHECK(!spfx_doc_undo(f.store, doc));                            // What came from disk is not ours to undo.
  CHECK(spfx_doc_set(f.store, AT(doc, C), "light.range", "7.0")); // New lines end like the file's.
  char *text = spfx_store_write(f.store, doc, NULL);
  CHECK(strstr(text, "light.range = 7.0") != NULL && strstr(text, "name='c'\r\n") != NULL);
  spfx_store_free(f.store, text);
  fixture_stop(&f);
}

TEST(reload_keeps_unsaved_edits) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
  const char *disk = HEAD E(A) "# Hello.\nname = \"a\"\nlight.color = \"#ff0000\"\nlight.range = 6.0\n" E(
      B) "name = \"b\"\n";
  CHECK_INT(reload(&f, doc, disk), 0);
  CHECK_TEXT(&f, doc,
             HEAD E(A) "# Hello.\nname = \"a\"\nlight.color = \"#ff0000\"\nlight.range = 7.0\n" E(
                 B) "name = \"b\"\n");
  CHECK(spfx_store_dirty(f.store, doc));
  CHECK(spfx_doc_undo(f.store, doc)); // Our own step survived.
  CHECK_TEXT(&f, doc, disk);
  CHECK(!spfx_store_dirty(f.store, doc));
  fixture_stop(&f);
}

TEST(reload_conflicts_on_the_same_field) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 8.0 # Eight.\n"), 1);
  CHECK(fixture_reported(&f, "document.conflict"));
  CHECK(strstr(f.message, "light.range") && strstr(f.message, "8.0") && strstr(f.message, "7.0"));
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 7.0 # Eight.\n");
  // The same value on both sides is no conflict.
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 7.00\n"), 0);
  CHECK_INT(f.reports, 0);
  fixture_stop(&f);
}

TEST(reload_puts_an_edited_object_back) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, C), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(doc, C), "body.mass", "7.0"));
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"a\"\n"), 1); // Its parent comes back with it.
  CHECK_TEXT(&f, doc,
             HEAD E(A) "name = \"a\"\n" E(B) "name = \"b\"\n" E(C) IN(B) "name = \"c\"\nlight.range = 7.0\n"
                                                                         "body.mass = 7.0\n");
  fixture_stop(&f);
}

TEST(reload_keeps_a_field_of_a_removed_component) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.color", "\"#ff0000\""));
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"a\"\n"), 1);
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\nlight.color = \"#ff0000\"\n");
  fixture_stop(&f);
}

TEST(reload_leaves_a_component_in_one_form) {
  fixture f;
  spfx_id doc = open_base(&f, HEAD E(A) "name = \"a\"\n");
  CHECK(spfx_doc_add_component(f.store, AT(doc, A), "light"));
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 7.0\n"), 0);
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 7.0\n");
  fixture_stop(&f);
}

TEST(reload_keeps_a_removal) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_remove(f.store, AT(doc, B))); // With C below it.
  // On disk C moved out and changed, A moved in, and there is a new object below B.
  const char *disk = HEAD E(B) "name = \"b\"\n" E(A)
      IN(B) "name = \"a\"\nlight.range = 6.0\n"
            "\n[entity.7s3c4dwa7n36]\n" IN(B) "name = \"new\"\n" E(C) "name = \"changed\"\n";
  CHECK_INT(reload(&f, doc, disk), 2);
  CHECK(fixture_reported(&f, "document.conflict"));
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 6.0\n"); // A was never removed here.
  fixture_stop(&f);
}

TEST(reload_keeps_a_move) {
  fixture f;
  spfx_id doc = open_base(&f, HEAD E(A) E(B) E(C));
  CHECK(spfx_doc_move(f.store, AT(doc, A), spfx_id_parse(B), (spfx_id){0}));
  CHECK_INT(reload(&f, doc, HEAD E(B) E(C) E(A) IN(C)), 1); // Moved elsewhere on disk.
  CHECK_TEXT(&f, doc, HEAD E(B) E(A) IN(B) E(C));
  spfx_store_saved(f.store, doc, HEAD E(B) E(A) IN(B) E(C), strlen(HEAD E(B) E(A) IN(B) E(C)));
  fixture_stop(&f);

  // Together the two moves would put each below the other.
  doc = open_base(&f, HEAD E(A) E(B) E(C));
  CHECK(spfx_doc_move(f.store, AT(doc, A), spfx_id_parse(B), (spfx_id){0}));
  CHECK_INT(reload(&f, doc, HEAD E(A) E(C) IN(A) E(B) IN(C)), 1);
  CHECK(spfx_doc_parent(f.store, AT(doc, A)).value == spfx_id_parse(B).value);
  CHECK(!spfx_doc_parent(f.store, AT(doc, B)).value);
  CHECK(spfx_doc_parent(f.store, AT(doc, C)).value == spfx_id_parse(A).value);
  fixture_stop(&f);

  doc = open_base(&f, HEAD E(A) E(B) E(C));
  CHECK(spfx_doc_move(f.store, AT(doc, A), spfx_id_parse(B), (spfx_id){0}));
  CHECK_INT(reload(&f, doc, HEAD E(C)), 1); // Both are gone on disk.
  CHECK_TEXT(&f, doc, HEAD E(B) E(A) IN(B) E(C));
  fixture_stop(&f);
}

TEST(reload_keeps_additions_from_both_sides) {
  fixture f;
  spfx_id doc = open_base(&f, HEAD E(A));
  spfx_at made = spfx_doc_add(f.store, (spfx_at){doc, {0}}, "entity", spfx_id_parse(A));
  CHECK_INT(reload(&f, doc, HEAD E(A) E(B)), 0);
  spfx_id children[4];
  CHECK_INT(spfx_doc_children(f.store, (spfx_at){doc, {0}}, children, 4), 3);
  CHECK(children[1].value == made.object.value && children[2].value == spfx_id_parse(B).value); // Ours first.
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD E(A) E(B));
  // Added here below something that is gone on disk.
  made = spfx_doc_add(f.store, AT(doc, B), "entity", (spfx_id){0});
  CHECK_INT(reload(&f, doc, HEAD E(A)), 1);
  CHECK(spfx_doc_parent(f.store, made).value == spfx_id_parse(B).value);
  // The same object added on both sides with different fields.
  char *mine = spfx_store_write(f.store, doc, NULL);
  char *line = strstr(mine, "\n[entity." B);
  CHECK(line != NULL);
  CHECK_INT(reload(&f, doc, HEAD E(A) E(B) "light.range = 3.0\n"), 1);
  CHECK_STR(spfx_doc_get(f.store, AT(doc, B), "light.range"), "3.0");
  spfx_store_free(f.store, mine);
  fixture_stop(&f);
}

TEST(reload_of_an_object_added_twice_keeps_components_whole) {
  fixture f;
  spfx_id doc = open_base(&f, HEAD);
  const char *mine = E(A) "light.range = 7.0\n", *theirs = HEAD E(A) "light = {}\nbody.mass = 3.0\n";
  spfx_doc_edit add = {.kind = SPFX_DOC_EDIT_INSERT, .at = AT(doc, A), .block = mine};
  CHECK_INT(spfx_doc_apply(f.store, &add, 1, "Add", NULL, 0), 0);
  CHECK_INT(reload(&f, doc, theirs), 1);
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 7.0\nbody.mass = 3.0\n");
  CHECK(spfx_doc_remove(f.store, AT(doc, A)));
  spfx_store_saved(f.store, doc, HEAD, strlen(HEAD));
  add.block = E(A) "light = {}\n";
  CHECK_INT(spfx_doc_apply(f.store, &add, 1, "Add", NULL, 0), 0);
  CHECK_INT(reload(&f, doc, HEAD E(A) "light.range = 7.0\n"), 1);
  CHECK_TEXT(&f, doc, HEAD E(A) "light.range = 7.0\n");
  fixture_stop(&f);
}

TEST(reload_of_damaged_text_changes_nothing) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
  char *before = spfx_store_write(f.store, doc, NULL);
  const char *const bad[] = {HEAD E(A) "name = \n", "", HEAD "<<<<<<< ours\n",
                             "spfx = \"scene 99\"\nid = \"2f5kznwj47ta\"\n"};
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    CHECK_INT(reload(&f, doc, bad[i]), -1);
    CHECK(f.reports > 0);
    CHECK_TEXT(&f, doc, before);
    CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
  }
  spfx_doc_begin(f.store, "Drag");
  CHECK_INT(reload(&f, doc, BASE), -1); // It waits while a step is open.
  CHECK(fixture_reported(&f, "document.step-open"));
  spfx_doc_cancel(f.store);
  CHECK_INT(reload(&f, (spfx_id){5}, BASE), -1);
  spfx_store_free(f.store, before);
  fixture_stop(&f);
}

TEST(reload_repairs_a_damaged_document) {
  fixture f;
  spfx_id doc = open_base(&f, HEAD E(A) "name = \"a\nlight.range = 3.0\n" E(B) "name = \"b\"\n");
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_DAMAGED);
  CHECK(!spfx_doc_set(f.store, AT(doc, B), "name", "\"x\""));
  CHECK_INT(reload(&f, doc, BASE), 0);
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
  CHECK_TEXT(&f, doc, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, B), "name", "\"x\""));
  fixture_stop(&f);
}

TEST(reload_brings_a_missing_file_back) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
  CHECK(!spfx_store_removed(f.store, doc)); // Not closed: there is unsaved work.
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_MISSING);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "body.mass", "2.0")); // It can still be edited.
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"z\"\nlight.range = 6.0\n"), 0);
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"z\"\nlight.range = 7.0\nbody.mass = 2.0\n");
  fixture_stop(&f);
}

typedef struct heard {
  int edits, ends;
  char keys[256];
  bool only_disk;
} heard;
static void hear(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  heard *h = user;
  h->only_disk = h->only_disk && origin == SPFX_DOC_ORIGIN_DISK;
  if (!edit) {
    h->ends++;
    return;
  }
  h->edits++;
  size_t used = strlen(h->keys);
  snprintf(h->keys + used, sizeof(h->keys) - used, "%d:%s ", (int)edit->kind, edit->key ? edit->key : "");
}

TEST(reload_tells_listeners_only_the_difference) {
  fixture f;
  spfx_id doc = open_base(&f, BASE);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "body.mass", "7.0"));
  heard h = {.only_disk = true};
  CHECK(spfx_store_listen(f.store, hear, &h) != 0);
  CHECK_INT(reload(&f, doc, HEAD E(A) "name = \"a\"\nlight.range = 9.0\n" E(B) "name = \"b\"\n"), 0);
  CHECK(h.only_disk);
  CHECK_INT(h.ends, 1);
  CHECK_INT(h.edits, 2);
  CHECK_STR(h.keys, "1:light.range 3: ");
  fixture_stop(&f);
}

// The first line may be what was wrong. Listeners follow all the same, so what they built is right again.
TEST(reload_mends_the_first_line) {
  static const struct {
    const char *text;
    spfx_doc_state state;
  } bad[] = {
      {"spfx = \"scene 99\"\nid = \"2f5kznwj47ta\"\n" E(A) "name = \"a\"\n", SPFX_DOC_NEWER},
      {"spfx = 'scene 1' # Mine.\nid = \"2f5kznwj47ta\"\n" E(A) "name = \"a\n", SPFX_DOC_DAMAGED},
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    fixture f;
    spfx_id doc = open_base(&f, bad[i].text);
    CHECK_INT(spfx_store_state(f.store, doc), bad[i].state);
    heard h = {.only_disk = true};
    CHECK(spfx_store_listen(f.store, hear, &h) != 0);
    CHECK_INT(reload(&f, doc, BASE), 0);
    CHECK_INT(f.reports, 0);
    CHECK_TEXT(&f, doc, BASE);
    CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
    CHECK(!spfx_store_dirty(f.store, doc));
    CHECK(h.only_disk);
    CHECK_INT(h.ends, 1);
    CHECK(strstr(h.keys, "1:spfx ") != NULL);
    CHECK(strstr(h.keys, "1:light.range ") != NULL); // And everything else that is new.
    CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
    fixture_stop(&f);
  }
}

// Whatever changed on the two sides, the result is a file that reads back as itself.
TEST(reload_merges_random_files) {
  fixture f;
  fixture_start(&f);
  random_source random = {7};
  char *base = malloc(RANDOM_FILE_SIZE), *ours = malloc(RANDOM_FILE_SIZE), *theirs = malloc(RANDOM_FILE_SIZE);
  bool good = true;
  int conflicts = 0;
  for (int i = 0; i < 600 && good; i++) {
    random_scene(&random, base);
    random_scene(&random, ours);
    random_scene(&random, theirs);
    if (i % 10 == 0) strcpy(theirs, base);
    if (i % 10 == 1) strcpy(ours, base);
    if (i % 10 == 2) strcpy(theirs, ours);
    spfx_id doc = fixture_load(&f, "a.scene.toml", base);
    spfx_doc_edits edits;
    good = spfx_doc_diff(f.store, doc, ours, strlen(ours), &edits) &&
           spfx_doc_apply(f.store, edits.items, edits.count, "Ours", NULL, 0) == 0;
    spfx_doc_edits_free(&edits);
    int count = spfx_store_reload(f.store, doc, theirs, strlen(theirs));
    good = good && count >= 0 && (i % 10 > 2 || count == 0);
    conflicts += count;
    size_t size = 0;
    char *merged = spfx_store_write(f.store, doc, &size);
    if (i % 10 == 0 || i % 10 == 2) good = good && random_same(merged, ours);
    if (i % 10 == 1) good = good && strcmp(merged, theirs) == 0;
    spfx_store_saved(f.store, doc, merged, size);
    good = spfx_store_removed(f.store, doc) && good;
    spfx_id again = fixture_load(&f, "a.scene.toml", merged);
    good = good && spfx_store_state(f.store, again) == SPFX_DOC_OK && !spfx_store_dirty(f.store, again) &&
           spfx_store_removed(f.store, again);
    if (!good)
      printf("Merge %d.\n--- base\n%s--- ours\n%s--- theirs\n%s--- merged (%d)\n%s", i, base, ours, theirs,
             count, merged);
    spfx_store_free(f.store, merged);
    fixture_clear(&f);
  }
  CHECK(good);
  CHECK(conflicts > 0);
  free(base);
  free(ours);
  free(theirs);
  fixture_stop(&f);
}
