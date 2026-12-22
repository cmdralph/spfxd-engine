// A document made while a step is open belongs to that step: cancel and undo take it away, redo brings it
// back.
#include "fixture.h"

#define PATH "scenes/two.scene.toml"

static spfx_id make(fixture *f, const char *path) {
  CHECK(spfx_doc_begin(f->store, "New scene"));
  spfx_id doc = spfx_store_new(f->store, "scene", path);
  spfx_at at = spfx_doc_add(f->store, (spfx_at){doc, {0}}, "entity", (spfx_id){0});
  CHECK(spfx_doc_set_string(f->store, at, "name", "Camera"));
  CHECK(spfx_doc_commit(f->store));
  return doc;
}

TEST(document_made_in_a_step_leaves_with_undo_and_returns_with_redo) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = make(&f, PATH);
  char *made = spfx_store_write(f.store, doc, NULL);
  for (int i = 0; i < 2; i++) {
    CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
    CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
    CHECK_INT(spfx_store_documents(f.store, NULL, 0), 0);
    CHECK_STR(spfx_doc_redo_label(f.store, doc), "New scene");
    CHECK(spfx_doc_redo(f.store, doc));
    CHECK_STR(spfx_store_path(f.store, doc), PATH);
    CHECK(spfx_store_dirty(f.store, doc));
    CHECK_TEXT(&f, doc, made);
  }
  // Left undone: the store frees what it holds.
  CHECK(spfx_doc_undo(f.store, doc));
  spfx_store_free(f.store, made);
  fixture_stop(&f);
}

// Also a step that only made a document is one, and a new step over it forgets it for good.
TEST(document_made_alone_is_a_step) {
  fixture f;
  fixture_start(&f);
  CHECK(spfx_doc_begin(f.store, "New scene"));
  spfx_id doc = spfx_store_new(f.store, "scene", PATH);
  CHECK(spfx_doc_commit(f.store));
  CHECK_STR(spfx_doc_undo_label(f.store, doc), "New scene");
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
  CHECK(spfx_doc_redo(f.store, (spfx_id){0}));
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
  fixture_stop(&f);
}

TEST(document_made_in_a_cancelled_or_failed_step_is_gone) {
  fixture f;
  fixture_start(&f);
  CHECK(spfx_doc_begin(f.store, "New scene"));
  spfx_id doc = spfx_store_new(f.store, "scene", PATH);
  CHECK(spfx_doc_add(f.store, (spfx_at){doc, {0}}, "entity", (spfx_id){0}).object.value != 0);
  spfx_doc_cancel(f.store);
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
  CHECK(spfx_doc_undo_label(f.store, (spfx_id){0}) == NULL);

  // A part that fails takes everything back, what the parts before it made included.
  CHECK(spfx_doc_begin(f.store, "Run"));
  doc = spfx_store_new(f.store, "scene", PATH);
  CHECK(spfx_doc_begin(f.store, "Line 2"));
  spfx_doc_cancel(f.store);
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
  CHECK(!spfx_doc_commit(f.store));
  CHECK_INT(spfx_store_documents(f.store, NULL, 0), 0);
  CHECK(spfx_doc_undo_label(f.store, (spfx_id){0}) == NULL);
  fixture_stop(&f);
}

TEST(document_made_is_not_taken_away_once_it_was_saved) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = make(&f, PATH);
  size_t size;
  char *text = spfx_store_write(f.store, doc, &size);
  spfx_store_saved(f.store, doc, text, size);
  CHECK(!spfx_doc_undo(f.store, doc));
  CHECK(fixture_reported(&f, "document.undo-stale"));
  CHECK(strstr(f.message, "saved") != NULL);
  CHECK_TEXT(&f, doc, text);
  CHECK(!spfx_store_dirty(f.store, doc));
  CHECK(spfx_doc_undo_label(f.store, doc) == NULL);
  spfx_store_free(f.store, text);
  fixture_stop(&f);
}

// What other steps did to the document since is taken back first; what can't be stays, with the document.
TEST(document_made_is_not_taken_away_while_others_work_stands_in_it) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = make(&f, PATH);
  spfx_at lamp = spfx_doc_add(f.store, (spfx_at){doc, {0}}, "entity", (spfx_id){0});
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
  CHECK(spfx_doc_redo(f.store, doc));
  CHECK(spfx_doc_redo(f.store, doc));
  CHECK(spfx_doc_kind(f.store, lamp) != NULL);

  // A change from disk is no step, so nothing takes it back.
  CHECK(spfx_doc_undo(f.store, doc));
  char *text = spfx_store_write(f.store, doc, NULL);
  char newer[1024];
  snprintf(newer, sizeof(newer), "%s# Kept by hand.\n", text);
  CHECK_INT(spfx_store_reload(f.store, doc, newer, strlen(newer)), 0);
  fixture_clear(&f);
  CHECK(!spfx_doc_undo(f.store, doc));
  CHECK(fixture_reported(&f, "document.undo-stale"));
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_OK);
  spfx_store_free(f.store, text);
  fixture_stop(&f);
}

TEST(document_made_does_not_come_back_onto_a_taken_path) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = make(&f, PATH);
  CHECK(spfx_doc_undo(f.store, doc));
  spfx_id other = make(&f, "scenes/TWO.scene.toml");
  fixture_clear(&f);
  CHECK(!spfx_doc_redo(f.store, doc));
  CHECK(fixture_reported(&f, "document.redo-stale"));
  CHECK_INT(spfx_store_state(f.store, doc), SPFX_DOC_NONE);
  CHECK_INT(spfx_store_state(f.store, other), SPFX_DOC_OK);
  CHECK(spfx_doc_redo_label(f.store, doc) == NULL);
  fixture_stop(&f);
}

TEST(document_made_stays_with_the_step_a_merge_key_joins) {
  fixture f;
  fixture_start(&f);
  CHECK(spfx_doc_begin(f.store, "New scene"));
  spfx_doc_merge_key(f.store, "k");
  spfx_id doc = spfx_store_new(f.store, "scene", PATH);
  CHECK(spfx_doc_commit(f.store));
  CHECK(spfx_doc_begin(f.store, "New scene"));
  spfx_doc_merge_key(f.store, "k");
  CHECK(spfx_doc_add(f.store, (spfx_at){doc, {0}}, "entity", (spfx_id){0}).object.value != 0);
  CHECK(spfx_doc_commit(f.store));
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_INT(spfx_store_documents(f.store, NULL, 0), 0);
  CHECK(spfx_doc_undo_label(f.store, (spfx_id){0}) == NULL);
  fixture_stop(&f);
}
