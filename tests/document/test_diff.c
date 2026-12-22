#include "random_file.h"

#define HEAD   "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n"
#define A      "25b9ee0zbgj0"
#define B      "1hy43kwjrp1x"
#define C      "64f5v37e3s3e"
#define E(id)  "\n[entity." id "]\n"
#define IN(id) "parent = \"" id "\"\n"

// Each differs from the others in its own way. Every one is turned into every other.
static const char *const variants[] = {
    HEAD E(A) "name = \"a\"\n" E(B) "name = \"b\"\n" E(C) "name = \"c\"\n",
    HEAD E(A) "name = \"a\" # Said something.\n" E(B) "# Above a field.\nname = \"b\"\n" E(
        C) "name = \"c\"\n",
    HEAD E(C) "name = \"c\"\n" E(A) "name = \"a\"\n" E(B) "name = \"b\"\n",
    HEAD E(A) "name = \"a\"\n" E(B) IN(A) "name = \"b\"\n" E(C) IN(B) "name = \"c\"\n",
    HEAD E(C) "name = \"c\"\n" E(B) IN(C) "name = \"b\"\n" E(A) IN(B) "name = \"a\"\n", // Turned over.
    HEAD E(A) "name = \"a\"\n" E(B) "name = \"b\"\nparent = \"" A "\" # Last.\n",
    HEAD E(B) "name = \"b\"\nlight = {}\n",
    HEAD E(B) "light.color = \"#ff0000\"\nlight.range = 6.0\nname = \"b\"\n",
    HEAD E(B) "name = \"b\"\nlight.range = 6.0\nlight.color = \"#ff0000\"\n",
    HEAD E(B) "name = \"b\"\nlight = { range = 6.0 }\n",
    HEAD E(B) "name = \"b\"\nthing = 5\n",
    HEAD E(B) "name = \"b\"\nthing.part = 5\nthing.other.part = 6\n",
    HEAD,
    HEAD "\n# Only a comment.\n",
    HEAD "environment.ambient = \"#101010\"\nnote = 1",
    HEAD "note = 1\n\n# Groups.\n[window]\nsize = [1, 2]\ntitle = \"x\"\n\n[other]\na = 1\n",
    HEAD "window.size = [1, 2]\n\n[other]\nb = 1\na = 1\n",
    HEAD "note = 2\n\n[window]\ntitle = \"x\"\nsize = [1, 3]\n",
    "# On top.\nspfx = \"scene 1\"\nid = \"2f5kznwj47ta\" # Do not touch.\n" E(A) "name = \"a\"",
    "spfx = \"scene 1\"\r\nid = \"2f5kznwj47ta\"\r\n\r\n[entity." A "] # a\r\nname = \"a\"\r\n",
    "spfx = \"scene 1\"\n" E(A) "name = \"a\"\n",
    HEAD E(C) "parent = \"7zzzzzzzzzzz\"\nname = \"c\"\n\n\n# The end.\n",
    HEAD "\n# Above.\n[entity." C "] # c\nname = \"c\"\n",
};

// Applying the difference gives the target, and undoing it gives the start back byte for byte.
static bool turns_into(fixture *f, const char *from, const char *to) {
  spfx_id doc = spfx_store_load(f->store, "a.scene.toml", spfx_id_parse("2f5kznwj47ta"), from, strlen(from));
  spfx_doc_edits edits = {0};
  bool good = spfx_doc_diff(f->store, doc, to, strlen(to), &edits);
  size_t refused = spfx_doc_apply(f->store, edits.items, edits.count, "Take over", NULL, 0);
  char *text = spfx_store_write(f->store, doc, NULL);
  good = good && !refused && text && random_same(text, to);
  if (!good) printf("--- from\n%s--- to\n%s--- became (%d refused)\n%s---\n", from, to, (int)refused, text);
  spfx_store_free(f->store, text);
  bool undone = edits.count == 0 || spfx_doc_undo(f->store, doc);
  text = spfx_store_write(f->store, doc, NULL);
  if (!undone || !text || strcmp(text, from) != 0) {
    printf("--- undoing the way from\n%s--- to\n%s--- left\n%s---\n", from, to, text);
    good = false;
  }
  spfx_store_saved(f->store, doc, text, text ? strlen(text) : 0);
  spfx_store_free(f->store, text);
  spfx_doc_edits_free(&edits);
  return spfx_store_removed(f->store, doc) && good;
}

TEST(diff_turns_every_file_into_every_other) {
  fixture f;
  fixture_start(&f);
  int count = (int)(sizeof(variants) / sizeof(variants[0]));
  bool good = true;
  for (int a = 0; a < count && good; a++)
    for (int b = 0; b < count && good; b++) good = turns_into(&f, variants[a], variants[b]);
  CHECK(good);
  fixture_stop(&f);
}

TEST(diff_turns_random_files_into_each_other) {
  fixture f;
  fixture_start(&f);
  random_source random = {20261222};
  char *a = malloc(RANDOM_FILE_SIZE), *b = malloc(RANDOM_FILE_SIZE);
  bool good = true;
  for (int i = 0; i < 1000 && good; i++) {
    random_scene(&random, a);
    random_scene(&random, b);
    good = turns_into(&f, a, b);
    if (!good) printf("Pair %d.\n", i);
  }
  CHECK(good);
  free(a);
  free(b);
  fixture_stop(&f);
}

TEST(diff_says_only_what_changed) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", variants[0]);
  spfx_doc_edits edits;
  CHECK(spfx_doc_diff(f.store, doc, variants[0], strlen(variants[0]), &edits));
  CHECK_INT(edits.count, 0);
  spfx_doc_edits_free(&edits);
  CHECK(spfx_doc_diff(f.store, doc, variants[2], strlen(variants[2]), &edits)); // One object went first.
  CHECK_INT(edits.count, 1);
  CHECK_INT(edits.items[0].kind, SPFX_DOC_EDIT_MOVE);
  CHECK(edits.items[0].at.object.value == spfx_id_parse(C).value);
  CHECK(edits.items[0].to.after.value == SPFX_DOC_FIRST.value);
  spfx_doc_edits_free(&edits);
  CHECK(spfx_doc_diff(f.store, doc, variants[1], strlen(variants[1]), &edits)); // Only comments.
  CHECK_INT(edits.count, 2);
  CHECK_STR(edits.items[0].before, "\"a\"");
  CHECK_STR(edits.items[0].after, "\"a\"");
  CHECK_STR(edits.items[0].after_line, "name = \"a\" # Said something.\n");
  spfx_doc_edits_free(&edits);
  spfx_doc_edits_free(&edits); // Freed lists are ignored.
  CHECK_TEXT(&f, doc, variants[0]);
  fixture_stop(&f);
}

TEST(diff_refuses_damaged_text_and_other_documents) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", variants[0]);
  const char *const bad[] = {
      HEAD E(A) "name = \"a\n",
      HEAD "<<<<<<< ours\n=======\n>>>>>>> theirs\n",
      "spfx = \"scene 99\"\nid = \"2f5kznwj47ta\"\n",
      "spfx = \"scene 1\"\nid = \"59s346q3d25v\"\n",
      "spfx = \"prefab 1\"\nid = \"2f5kznwj47ta\"\n",
      "",
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    spfx_doc_edits edits = {.count = 7};
    fixture_clear(&f);
    CHECK(!spfx_doc_diff(f.store, doc, bad[i], strlen(bad[i]), &edits));
    CHECK_INT(edits.count, 0);
    CHECK(f.reports > 0);
  }
  CHECK_TEXT(&f, doc, variants[0]);
  fixture_stop(&f);
}

TEST(diff_of_a_script_is_its_text) {
  fixture f;
  fixture_start(&f);
  const char *old = "local a = 1\n", *new = "local a = 2\n-- \"quoted\" \\ and more\n";
  spfx_id doc = spfx_store_load(f.store, "a.luau", spfx_id_parse("2f5kznwj47ta"), old, strlen(old));
  spfx_doc_edits edits;
  CHECK(spfx_doc_diff(f.store, doc, new, strlen(new), &edits));
  CHECK_INT(edits.count, 1);
  CHECK_INT(spfx_doc_apply(f.store, edits.items, edits.count, "Edit", NULL, 0), 0);
  CHECK_TEXT(&f, doc, new);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, old);
  spfx_doc_edits_free(&edits);
  fixture_stop(&f);
}
