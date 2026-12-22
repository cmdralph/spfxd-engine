// Cases where an edit, a merge, an undo or a diff once lost, moved or renamed something, or wrote a text that
// no longer read back.
#include "fixture.h"

#define HEAD   "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n"
#define A      "25b9ee0zbgj0"
#define B      "1hy43kwjrp1x"
#define E(id)  "\n[entity." id "]\n"
#define IN(id) "parent = \"" id "\"\n"

static spfx_id open_text(fixture *f, const char *text) {
  fixture_start(f);
  return fixture_load(f, "a.scene.toml", text);
}
static int reload(fixture *f, spfx_id doc, const char *text) {
  fixture_clear(f);
  return spfx_store_reload(f->store, doc, text, strlen(text));
}
static spfx_at root(spfx_id doc) {
  return (spfx_at){doc, {0}};
}

// The text loads as a document that may be written and holds the same fields under the same names.
static void check_reads_back(fixture *f, spfx_id doc) {
  char *text = spfx_store_write(f->store, doc, NULL);
  fixture other;
  fixture_start(&other);
  spfx_id again = fixture_load(&other, "a.scene.toml", text);
  CHECK_INT(spfx_store_state(other.store, again), SPFX_DOC_OK);
  const char *mine[64], *theirs[64];
  size_t count = spfx_doc_keys(f->store, root(doc), mine, 64);
  CHECK_INT(spfx_doc_keys(other.store, root(again), theirs, 64), count);
  for (size_t i = 0; i < count && i < 64; i++) CHECK_STR(theirs[i], mine[i]);
  fixture_stop(&other);
  spfx_store_free(f->store, text);
}

// Applies what turns the document into this text and returns how many edits were refused.
static size_t apply_text(fixture *f, spfx_id doc, const char *text) {
  spfx_doc_edits edits;
  CHECK(spfx_doc_diff(f->store, doc, text, strlen(text), &edits));
  size_t refused = spfx_doc_apply(f->store, edits.items, edits.count, "Apply", NULL, 0);
  spfx_doc_edits_free(&edits);
  return refused;
}

TEST(faults_merge_of_a_dotted_field_with_a_new_group) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD);
  CHECK(spfx_doc_set(f.store, root(doc), "window.width", "1280"));
  CHECK_INT(reload(&f, doc, HEAD "[window]\ntitle = \"x\"\n"), 0);
  CHECK_TEXT(&f, doc, HEAD "[window]\ntitle = \"x\"\nwidth = 1280\n");
  check_reads_back(&f, doc);
  fixture_stop(&f);
}

TEST(faults_a_field_never_lands_in_a_foreign_group) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD "audio.volume = 1\n");
  CHECK(spfx_doc_set(f.store, root(doc), "zoom", "2"));
  CHECK_INT(reload(&f, doc, HEAD "[audio]\nvolume = 1\n"), 0);
  CHECK_STR(spfx_doc_get(f.store, root(doc), "zoom"), "2");
  CHECK_TEXT(&f, doc, HEAD "zoom = 2\n[audio]\nvolume = 1\n");
  check_reads_back(&f, doc);
  fixture_stop(&f);
}

TEST(faults_a_new_group_captures_no_field) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD);
  spfx_doc_edits edits;
  const char *target = HEAD "[audio]\nvolume = 1\n";
  CHECK(spfx_doc_diff(f.store, doc, target, strlen(target), &edits));
  CHECK(spfx_doc_set(f.store, root(doc), "zoom", "2"));
  CHECK_INT(spfx_doc_apply(f.store, edits.items, edits.count, "Apply", NULL, 0), 0);
  CHECK_STR(spfx_doc_get(f.store, root(doc), "zoom"), "2");
  CHECK_STR(spfx_doc_get(f.store, root(doc), "audio.volume"), "1");
  check_reads_back(&f, doc);
  CHECK(spfx_doc_set(f.store, root(doc), "audio.music", "3"));
  check_reads_back(&f, doc);
  spfx_doc_edits_free(&edits);
  fixture_stop(&f);
}

TEST(faults_a_regrouping_that_is_refused_keeps_names) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD "audio.volume = 1\n");
  spfx_doc_edits edits;
  const char *target = HEAD "[audio]\nvolume = 1\n";
  CHECK(spfx_doc_diff(f.store, doc, target, strlen(target), &edits));
  CHECK(spfx_doc_set(f.store, root(doc), "audio.volume", "5"));
  CHECK(spfx_doc_apply(f.store, edits.items, edits.count, "Apply", NULL, 0) > 0);
  CHECK_STR(spfx_doc_get(f.store, root(doc), "audio.volume"), "5");
  check_reads_back(&f, doc);
  spfx_doc_edits_free(&edits);
  fixture_stop(&f);
}

static void reload_of(const char *start, const char *disk) {
  fixture f;
  spfx_id doc = open_text(&f, start);
  CHECK(spfx_doc_set(f.store, root(doc), "note", "1"));
  CHECK(reload(&f, doc, disk) >= 0);
  CHECK_STR(spfx_doc_get(f.store, root(doc), "note"), "1");
  check_reads_back(&f, doc);
  fixture_stop(&f);
}

TEST(faults_reload_takes_head_lines_in_another_order) {
  reload_of(HEAD "[window]\nwidth = 1\n", "id = \"2f5kznwj47ta\"\nspfx = \"scene 1\"\n[window]\nwidth = 1\n");
}

TEST(faults_reload_takes_a_closing_comment_over_a_megabyte) {
  size_t size = 1200000;
  char *disk = malloc(size + 1);
  int head = snprintf(disk, size, "%s", HEAD);
  for (size_t at = (size_t)head; at < size; at++) disk[at] = at % 80 == 0 ? '\n' : '#';
  disk[size - 1] = '\n';
  disk[size] = 0;
  reload_of(HEAD, disk);
  free(disk);
}

TEST(faults_reload_takes_a_long_key_through_a_group) {
  reload_of(HEAD, HEAD "[a.b.c.d.e.f]\ng.h.i.j.k = 1\n");
}

TEST(faults_reload_refuses_an_id_that_cannot_be_read) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD);
  CHECK(spfx_doc_set(f.store, root(doc), "note", "1"));
  CHECK_INT(reload(&f, doc, "spfx = \"scene 1\"\nid = \"oops\"\n"), -1);
  CHECK(fixture_reported(&f, "document.bad-id"));
  CHECK_TEXT(&f, doc, HEAD "note = 1\n");
  fixture_stop(&f);
}

TEST(faults_unsetting_beside_a_group_keeps_the_file_readable) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD "window.width = 1280\n[window.icon]\n# nothing yet\n");
  CHECK(spfx_doc_set(f.store, root(doc), "window.width", NULL));
  CHECK_TEXT(&f, doc, HEAD "[window.icon]\n# nothing yet\n");
  check_reads_back(&f, doc);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, HEAD "window.width = 1280\n[window.icon]\n# nothing yet\n");
  fixture_stop(&f);
  doc = open_text(&f, HEAD "[window]\nwidth = 1\n");
  CHECK(spfx_doc_set(f.store, root(doc), "window.width", NULL));
  CHECK_TEXT(&f, doc, HEAD "[window]\n");
  check_reads_back(&f, doc);
  fixture_stop(&f);
}

#define LAMP "# Hangs on the lamp post.\n" IN(A)

TEST(faults_undo_and_diff_keep_a_parent_line_that_was_already_right) {
  fixture f;
  const char *start = HEAD E(B) LAMP, *with = HEAD E(A) E(B) LAMP;
  spfx_id doc = open_text(&f, start);
  CHECK_INT(apply_text(&f, doc, with), 0);
  CHECK_TEXT(&f, doc, with);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, start);
  fixture_stop(&f);
  doc = open_text(&f, with);
  CHECK_INT(apply_text(&f, doc, start), 0);
  CHECK_TEXT(&f, doc, start);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, with);
  fixture_stop(&f);
}

TEST(faults_strings_of_the_document_can_be_passed_back) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD E(A));
  CHECK(spfx_doc_set(f.store, AT(doc, A), "transform.position", "[1.0, 2.0, 3.0]"));
  CHECK(spfx_doc_add_component(f.store, AT(doc, A), "light"));
  const char *keys[8];
  CHECK_INT(spfx_doc_keys(f.store, AT(doc, A), keys, 8), 2);
  CHECK(spfx_doc_remove_component(f.store, AT(doc, A), keys[1]));
  CHECK(!spfx_doc_has_component(f.store, AT(doc, A), "light"));

  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "7.0"));
  CHECK_INT(spfx_doc_keys(f.store, AT(doc, A), keys, 8), 2);
  spfx_doc_edit unset = {.kind = SPFX_DOC_EDIT_SET,
                         .at = AT(doc, A),
                         .key = keys[1],
                         .before = spfx_doc_get(f.store, AT(doc, A), keys[1])};
  CHECK_INT(spfx_doc_apply(f.store, &unset, 1, "Unset", NULL, 0), 0);
  CHECK_TEXT(&f, doc, HEAD E(A) "transform.position = [1.0, 2.0, 3.0]\n");
  fixture_stop(&f);
}

TEST(faults_a_parent_that_comes_back_takes_its_children) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD E(A) "name = \"p\"\n" E(B) IN(A));
  CHECK(spfx_doc_set(f.store, AT(doc, A), "name", "\"q\""));
  CHECK_INT(reload(&f, doc, HEAD E(B) IN(A)), 1);
  CHECK_INT(spfx_doc_parent(f.store, AT(doc, B)).value, spfx_id_parse(A).value);
  fixture_stop(&f);

  doc = open_text(&f, HEAD E(A));
  CHECK(spfx_doc_remove(f.store, AT(doc, A)));
  spfx_store_saved(f.store, doc, HEAD, strlen(HEAD));
  CHECK_INT(reload(&f, doc, HEAD E(B) IN(A)), 0);
  for (int round = 0; round < 2; round++) {
    CHECK(spfx_doc_undo(f.store, doc));
    CHECK_INT(spfx_doc_parent(f.store, AT(doc, B)).value, spfx_id_parse(A).value);
    CHECK(spfx_doc_redo(f.store, doc));
    CHECK_TEXT(&f, doc, HEAD E(B) IN(A));
    CHECK_INT(spfx_doc_parent(f.store, AT(doc, B)).value, 0);
  }
  fixture_stop(&f);
}

TEST(faults_setting_the_first_field_keeps_the_comments_of_an_empty_component) {
  fixture f;
  const char *start = HEAD E(A) "# Keep this lamp: level 3 needs it.\nlight = {} # do not remove\n";
  spfx_id doc = open_text(&f, start);
  CHECK(spfx_doc_set(f.store, AT(doc, A), "light.range", "4.0"));
  CHECK_TEXT(&f, doc, HEAD E(A) "# Keep this lamp: level 3 needs it.\nlight.range = 4.0 # do not remove\n");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, start);
  // The same when the marker goes because a diff or a merge brought the field.
  spfx_doc_edit add = {.kind = SPFX_DOC_EDIT_SET, .at = AT(doc, A), .key = "light.range", .after = "4.0"};
  CHECK_INT(spfx_doc_apply(f.store, &add, 1, "Add", NULL, 0), 0);
  char *text = spfx_store_write(f.store, doc, NULL);
  CHECK(strstr(text, "# Keep this lamp") && strstr(text, "# do not remove") && !strstr(text, "{}"));
  spfx_store_free(f.store, text);
  fixture_stop(&f);
}

TEST(faults_a_group_on_an_object_is_refused) {
  fixture f;
  spfx_id doc = open_text(&f, HEAD E(A) "name = \"a\"\n");
  spfx_doc_edit group = {.kind = SPFX_DOC_EDIT_SET,
                         .at = AT(doc, A),
                         .key = "[window]",
                         .after = "",
                         .after_line = "[window]\n",
                         .to_key = ""};
  CHECK_INT(spfx_doc_apply(f.store, &group, 1, "Group", NULL, 0), 1);
  CHECK_TEXT(&f, doc, HEAD E(A) "name = \"a\"\n");
  fixture_stop(&f);
}

TEST(faults_undo_puts_a_field_back_above_the_first_line) {
  fixture f;
  const char *start = "# mine\nzoom = 2\n" HEAD;
  spfx_id doc = open_text(&f, start);
  CHECK(spfx_doc_set(f.store, root(doc), "zoom", NULL));
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, start);
  CHECK(!spfx_store_dirty(f.store, doc));
  fixture_stop(&f);
}

// Edits as data may carry lines that say something else than their values do.
TEST(faults_a_header_edit_with_foreign_lines_can_be_taken_back) {
  fixture f;
  const char *start = HEAD "\n\n# more\n[entity." A "]\n";
  spfx_id doc = open_text(&f, start);
  spfx_doc_edit header = {.kind = SPFX_DOC_EDIT_SET,
                          .at = AT(doc, A),
                          .key = "",
                          .before = "\n\n# more\n",
                          .before_line = "\n\n# more\n[entity." A "]\n",
                          .after_line = "\n[entity." A "]\n"};
  CHECK(spfx_doc_begin(f.store, "Header"));
  CHECK_INT(spfx_doc_apply(f.store, &header, 1, "Header", NULL, 0), 0);
  check_reads_back(&f, doc);
  spfx_doc_cancel(f.store);
  CHECK_TEXT(&f, doc, start);
  fixture_stop(&f);
}

static void *counted(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)old_size;
  *(size_t *)user += new_size;
  if (new_size) return realloc(ptr, new_size);
  free(ptr);
  return NULL;
}

// Reading a large object again for every change of a step makes undoing it take seconds. What is allocated
// stands for that work.
TEST(faults_undoing_a_large_step_reads_each_object_once) {
  size_t allocated = 0;
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.allocator = {counted, &allocated}});
  const char *start = HEAD E(A);
  spfx_id doc = spfx_store_load(store, "a.scene.toml", (spfx_id){0}, start, strlen(start));
  CHECK(spfx_doc_begin(store, "Many"));
  for (int i = 0; i < 400; i++) {
    char key[32];
    snprintf(key, sizeof(key), "later.f%d", i);
    CHECK(spfx_doc_set(store, AT(doc, A), key, "1"));
  }
  CHECK(spfx_doc_commit(store));
  allocated = 0;
  CHECK(spfx_doc_undo(store, doc));
  CHECK(spfx_doc_redo(store, doc));
  CHECK(allocated < 8u << 20);
  spfx_store_destroy(store);
}

TEST(faults_a_move_writes_the_parent_it_moves_to) {
  fixture f;
  const char *start = HEAD E(A) E(B) IN("0hyen3ssb651");
  spfx_id doc = open_text(&f, start);
  // The lines are those of a line that stays as it was, which is not what the move says.
  const char *line = IN("0hyen3ssb651");
  spfx_doc_edit move = {.kind = SPFX_DOC_EDIT_MOVE,
                        .at = AT(doc, B),
                        .before_line = line,
                        .after_line = line,
                        .to = {spfx_id_parse(A), {0}}};
  CHECK_INT(spfx_doc_apply(f.store, &move, 1, "Move", NULL, 0), 0);
  CHECK_TEXT(&f, doc, HEAD E(A) E(B) IN(A));
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, start);
  fixture_stop(&f);
}
