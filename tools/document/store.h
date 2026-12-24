// The living half of documents: open files, edits that carry what was there before, and the steps they form.
//
// edit.c knows how to make one edit on one tree and nothing of stores, so the same rules serve edits, undo,
// diffs and reloads. history.c records what was made. change.c turns the public calls into edits.
#ifndef DOC_STORE_H
#define DOC_STORE_H

#include "document/model.h"

#define DOC_HISTORY_BYTES ((size_t)64 << 20)
#define DOC_MERGE_MS      500

// ---- One edit on one tree (edit.c) ----

// An edit that was made, with its own copy of every string.
typedef struct doc_change {
  spfx_doc_edit edit;
  void *memory;
  size_t size;
  // Where the value starts in before_line and after_line of a SET.
  size_t before_at, after_at;
  // Older steps keep long values without the start and end both sides share. The lines then lack their value.
  // The hashes tell whether a value found later is the one that was shortened.
  bool cut;
  size_t cut_front, cut_back;
  uint64_t before_hash, after_hash;
  int earlier; // Index of the previous change of the same thing in the step, or -1.
} doc_change;

typedef BAS_ARRAY(doc_change) doc_changes;

typedef enum doc_outcome {
  DOC_REFUSED = 0,
  DOC_HELD, // Its result was already there: nothing changed.
  DOC_MADE
} doc_outcome;

typedef enum doc_mode {
  // Undo, redo, rolling back, and replaying a diff on the tree it was made for. Every byte comes back, and an
  // object may be invalid between two edits.
  DOC_EXACT = 0,
  DOC_THEIRS, // Onto a tree that may have changed. Where both rewrote a comment, the tree's stays.
  DOC_OURS    // The same, but the edit's comment stays.
} doc_mode;

// Makes an edit if it still applies. done receives what really changed, to free with doc_change_free, only if
// something did. why says why it was refused.
doc_outcome doc_edit_make(const doc_context *context, doc_tree *tree, const spfx_doc_edit *edit,
                          doc_mode mode, doc_change *done, char why[DOC_WHY_SIZE]);
// Copies an edit and its strings.
doc_change doc_change_copy(spfx_allocator a, const spfx_doc_edit *edit);
void doc_change_free(spfx_allocator a, doc_change *change);
void doc_changes_free(spfx_allocator a, doc_changes *changes);
// The edit that takes this one back. Shares its strings.
spfx_doc_edit doc_edit_inverse(const spfx_doc_edit *edit);
// Fills in the edits that leave a component in one form, and returns how many: its "light = {}" line goes if
// it has fields too, its comments moving to a field first, and comes if the last field went although the
// component was to stay. key is one of its keys. The strings are in scratch.
//
// Only the last edit of a component knows whether it was to stay. Go through a list from its end, with an
// empty map for seen; edits of components settled before are skipped.
int doc_edit_settle(bas_map *seen, const doc_tree *tree, const spfx_doc_edit *made, spfx_doc_edit out[2],
                    bas_arena *scratch);
// The edit that gives the component's first field the comments of its "light = {}" line, which is at index
// marker. False if there are none or there is no field.
bool doc_edit_carry(const doc_object *object, int marker, size_t length, spfx_at at, bas_arena *scratch,
                    spfx_doc_edit *out);
// The MOVE that puts an object below the one its parent line names, where it was at the top for want of it.
// False if there is none. Make it and ask again.
bool doc_edit_adopt(const doc_tree *tree, bas_arena *scratch, spfx_doc_edit *out);

// Length of the component a key belongs to, a component's own "light = {}" line included. Zero for none.
size_t doc_component_length(const char *key, const char *value);
bool doc_component_present(const doc_object *object, const char *component, size_t length);
// Index of the component's "light = {}" line, or -1.
int doc_component_marker(const doc_object *object, const char *component, size_t length);
// Whether two entries are a component's own line and one of its fields. They may stand together only between
// two edits.
bool doc_is_marker_pair(const char *a, const char *a_value, const char *b, const char *b_value);
// The value of an entry; "" for a group line.
const char *doc_entry_text(const doc_entry *entry);
bool doc_same_value(const spfx_doc_field_rule *rule, const char *a, const char *b); // Either may be NULL.
// Appends an object's name for people: its name field, else its ID.
void doc_object_label(const doc_object *object, doc_text *out);

// ---- Steps (history.c) ----

// A document that was made while the step was open. Cancel and undo take it out of the store.
typedef struct doc_born {
  spfx_id id;
  char *text;            // As it was made: undo takes it away only while it reads so again.
  struct doc_file *held; // The document while it is out of the store, else NULL.
} doc_born;

typedef struct doc_step {
  char *label, *merge_key; // merge_key may be NULL.
  doc_changes changes;
  BAS_ARRAY(doc_born) born;
  bas_map last; // Hash of what was changed to the index + 1 of its last change.
  BAS_ARRAY(spfx_id) docs;
  uint64_t time;   // Of its last commit.
  uint64_t order;  // Rises with every commit, undo and redo.
  uint64_t serial; // The store's when it was committed.
  size_t bytes;
  bool undone;
} doc_step;

void doc_step_free(spfx_store *store, doc_step *step);
// Adds a change to the open step, or folds it into an earlier one. Takes over the change.
void doc_step_record(spfx_store *store, doc_change *change);
// Notes a document that was made while a step is open.
void doc_step_born(spfx_store *store, spfx_id doc);
// The last change of a field in the open step, or NULL.
const doc_change *doc_step_last(const spfx_store *store, spfx_at at, const char *key);

// ---- The store (store.c) ----

typedef struct doc_file {
  doc_tree *tree;
  char *saved; // The text on disk as far as known; NULL if it was never saved.
  size_t saved_size;
  uint64_t revision;         // New with every change to the tree or the saved text, and never used twice.
  uint64_t checked_revision; // The one dirty was worked out for.
  bool dirty;
} doc_file;

typedef struct doc_listener {
  spfx_store_listen_fn fn; // NULL once removed.
  void *user;
  uint32_t token;
} doc_listener;

struct spfx_store {
  spfx_allocator allocator;
  spfx_doc_schema schema;
  doc_context context;
  uint64_t (*random)(void *user);
  void *random_user;
  uint64_t (*now)(void *user);
  void *now_user;
  BAS_ARRAY(doc_file *) files; // By rising ID, so that nothing depends on the order of loading.
  bas_map files_by_id;         // Document ID to doc_file *.

  BAS_ARRAY(doc_listener) listeners;
  uint32_t last_token;
  bool notifying;

  doc_step open;
  int depth;   // Of nested begins. Zero: no step is open.
  bool failed; // An edit in the open step failed, or it was cancelled.
  BAS_ARRAY(doc_step) steps;
  size_t history_bytes;
  uint64_t order;
  uint64_t serial;    // Rises where the next step must not join the last: undo, redo, changes from disk.
  uint64_t revisions; // The last one handed out to a file.
};

doc_file *doc_file_find(const spfx_store *store, spfx_id doc);
// The file, if it may be edited now. NULL, with a diagnostic, if not.
doc_file *doc_file_editable(spfx_store *store, spfx_id doc);
void doc_file_set_saved(spfx_store *store, doc_file *file, const void *text, size_t size);
// Makes it like a new document: unsaved, whatever its text is, even none.
void doc_file_set_never_saved(spfx_store *store, doc_file *file);
// The revision of an open document; zero if it isn't open. The same number means the same document with the
// same text and saved text.
uint64_t doc_store_revision(const spfx_store *store, spfx_id doc);
// Takes a document out of the store without freeing it, and puts it back.
void doc_file_detach(spfx_store *store, doc_file *file);
void doc_file_attach(spfx_store *store, doc_file *file);
void doc_file_free(spfx_store *store, doc_file *file);
bool doc_file_dirty(const spfx_store *store, doc_file *file);
// False, with a diagnostic, if a listener is the caller.
bool doc_store_enter(spfx_store *store);
void doc_store_notify(spfx_store *store, const spfx_doc_edit *edit, spfx_doc_origin origin);
// Makes an edit and tells the listeners. Edits of origin EDIT join the open step; what the others did is
// appended to made, unless that is NULL.
doc_outcome doc_store_edit(spfx_store *store, const spfx_doc_edit *edit, doc_mode mode,
                           spfx_doc_origin origin, doc_changes *made, char why[DOC_WHY_SIZE]);
// Settles the component an edit touched, telling the listeners as above. See doc_edit_settle for seen.
void doc_store_settle(spfx_store *store, bas_map *seen, const spfx_doc_edit *edit, spfx_doc_origin origin,
                      doc_changes *made);
// Moves the objects of a document below the parents they name that are there now, telling listeners as above.
void doc_store_adopt(spfx_store *store, spfx_id doc, spfx_doc_origin origin, doc_changes *made);
void doc_store_report(const spfx_store *store, spfx_severity severity, const char *code, spfx_at at,
                      const char *hint, const char *format, ...) SPFX_PRINTF(6, 7);

// ---- Differences (diff.c) ----

// A copy whose strings belong to the original, which must outlive it.
doc_tree *doc_tree_borrow(const doc_tree *tree);
// Reads newer text of an open file. NULL, with a diagnostic, if it is damaged or another document.
doc_tree *doc_file_incoming(spfx_store *store, const doc_file *file, const void *text, size_t size);
// Whether the lines of one object, or of the whole tree, read as the fields that are there now, under the
// same names; for the tree also the same objects below the same parents. True for scripts.
bool doc_object_reads_back(const doc_context *context, const doc_tree *tree, const doc_object *object);
bool doc_tree_reads_back(const doc_context *context, const doc_tree *tree);
// Turns the borrowed copy into the target and appends every edit that took. False if one was refused, so the
// list is not the whole difference. Both are scripts or neither is.
bool doc_tree_diff(const doc_context *context, doc_tree *copy, const doc_tree *target, doc_changes *out);

#endif
