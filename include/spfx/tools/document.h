// Project files as trees of objects, and every change made to them.
//
// Pure memory: nothing declared here reads a file, starts a thread or looks at a clock, so it behaves the
// same in the editor, the command line and tests. A store belongs to the thread that created it.
//
// Field values are TOML text. Strings returned by const pointer stay valid until the next edit of that
// document. A call that fails files a diagnostic through the store and changes nothing.
#ifndef SPFX_TOOLS_DOCUMENT_H
#define SPFX_TOOLS_DOCUMENT_H

#include <spfx/base.h> // spfx_id, spfx_allocator, spfx_diag_sink

#ifdef __cplusplus
extern "C" {
#endif

// ---- IDs ----

// An spfx_id in text: 12 characters of 0123456789abcdefghjkmnpqrstvwxyz, the first always a digit. Zero is
// none.
#define SPFX_ID_TEXT_SIZE 13
// Position "before every sibling" wherever an `after` argument is taken; zero there means "at the end".
#define SPFX_DOC_FIRST ((spfx_id){UINT64_MAX})

// Returns the zero ID unless text is exactly one ID.
SPFX_API spfx_id spfx_id_parse(const char *text);
// Writes 12 characters and a NUL; the zero ID writes an empty string.
SPFX_API void spfx_id_format(spfx_id id, char out[SPFX_ID_TEXT_SIZE]);
// The same two inputs give the same ID on every machine. Used for runtime entity IDs.
SPFX_API spfx_id spfx_id_derive(spfx_id base, spfx_id child);
// Same, from a name: parts of an imported file, and files that have no ID written yet.
SPFX_API spfx_id spfx_id_derive_name(spfx_id base, const char *name);

// One object. A zero object means the document itself: the fields above its first block.
typedef struct spfx_at {
  spfx_id doc, object;
} spfx_at;

// ---- References ----

#define SPFX_REF_DEPTH 8

// "@asset[#id[/id]][:part][ hint]" or "#id[/id][ hint]". The hint is for people and is never resolved.
typedef struct spfx_ref {
  spfx_id asset;                  // zero: an object in the same document
  spfx_id object[SPFX_REF_DEPTH]; // prefab instance chain, outermost first
  uint32_t depth;                 // zero: the asset itself
  char part[64];                  // part of an imported file, e.g. "mesh/Body"
} spfx_ref;

// False, leaving out zeroed, if text is not a reference.
SPFX_API bool spfx_ref_parse(const char *text, spfx_ref *out);
// Formats with an optional hint; returns the length needed and truncates like snprintf.
SPFX_API size_t spfx_ref_format(const spfx_ref *ref, const char *hint, char *out, size_t size);

// ---- What documents need from the schema ----

typedef enum spfx_doc_field_type {
  SPFX_DOC_FIELD_ANY = 0,
  SPFX_DOC_FIELD_BOOL,
  SPFX_DOC_FIELD_INT,
  SPFX_DOC_FIELD_FLOAT,
  SPFX_DOC_FIELD_VEC2,
  SPFX_DOC_FIELD_VEC3,
  SPFX_DOC_FIELD_VEC4,
  SPFX_DOC_FIELD_COLOR,
  SPFX_DOC_FIELD_STRING,
  SPFX_DOC_FIELD_ENUM,
  SPFX_DOC_FIELD_ASSET,
  SPFX_DOC_FIELD_OBJECT,
  SPFX_DOC_FIELD_LIST,
  SPFX_DOC_FIELD_DOUBLE // Like FLOAT, keeping all 64 bits: script numbers.
} spfx_doc_field_type;

typedef struct spfx_doc_field_rule {
  spfx_doc_field_type type;
  const char *default_value; // TOML text; NULL: the field has no default and is always written
  uint32_t order;            // position among an object's fields
  const char *current_key;   // non-NULL when the key asked about is an old name
  double min, max;           // both zero: unlimited
} spfx_doc_field_rule;

typedef struct spfx_doc_schema {
  void *user;
  // True if documents of doc_type may hold objects of this kind.
  bool (*object_kind)(void *user, const char *doc_type, const char *kind);
  // False for a key this build does not know; such fields are kept and never checked.
  bool (*field)(void *user, const char *doc_type, const char *kind, const char *key,
                spfx_doc_field_rule *out);
} spfx_doc_schema;

// ---- Store and documents ----

typedef struct spfx_store spfx_store;

typedef struct spfx_store_desc {
  spfx_allocator allocator;       // zero: the C heap
  const spfx_doc_schema *schema;  // NULL: no type checks, nothing removed for equalling a default
  spfx_diag_sink diag;            // zero: stderr
  uint64_t (*random)(void *user); // NULL: the operating system; tests pass a counter
  void *random_user;
  uint64_t (*now)(void *user); // milliseconds, for merge keys; NULL: steps never join by key
  void *now_user;
} spfx_store_desc;

// NULL if memory runs out.
SPFX_API spfx_store *spfx_store_create(const spfx_store_desc *desc);
// Frees every document and saves nothing. NULL is ignored.
SPFX_API void spfx_store_destroy(spfx_store *store);
// Frees memory returned by the store.
SPFX_API void spfx_store_free(const spfx_store *store, void *memory);
// A new ID, not yet used by any open document. Zero if the system gives no random number.
SPFX_API spfx_id spfx_store_new_id(spfx_store *store);

typedef enum spfx_doc_state {
  SPFX_DOC_NONE = 0, // no such document
  SPFX_DOC_OK,
  SPFX_DOC_DAMAGED, // syntax error or merge markers: readable parts shown, never written
  SPFX_DOC_NEWER,   // written by a newer format: never written
  SPFX_DOC_MISSING  // its file was removed while it had unsaved edits
} spfx_doc_state;

// Parses file text and returns the document's ID: the one written in it, else unwritten_id (zero: a new
// one). path only labels diagnostics and reference hints. A faulty file still loads, as DAMAGED or NEWER. A
// .luau or .slang path gives a document with one field, "text". Zero if it is not a project file or memory
// ran out.
SPFX_API spfx_id spfx_store_load(spfx_store *store, const char *path, spfx_id unwritten_id, const void *text,
                                 size_t size);
// Creates an empty unsaved document of a type such as "scene". Zero if the type is unknown. Made while a step
// is open, it belongs to that step: cancel and undo take it away, and redo brings it back. One that was saved
// or changed since then stays, and undo skips the step.
SPFX_API spfx_id spfx_store_new(spfx_store *store, const char *type, const char *path);

// NONE for an unknown ID.
SPFX_API spfx_doc_state spfx_store_state(const spfx_store *store, spfx_id doc);
// "scene", "prefab", ...; NULL for an unknown ID.
SPFX_API const char *spfx_store_type(const spfx_store *store, spfx_id doc);
// True if the text differs from the last loaded or saved text.
SPFX_API bool spfx_store_dirty(const spfx_store *store, spfx_id doc);
// The file text, to free with spfx_store_free. NULL for DAMAGED, NEWER or unknown documents, so their
// files cannot be overwritten.
SPFX_API char *spfx_store_write(const spfx_store *store, spfx_id doc, size_t *size);
// Records that this text is now on disk. It is the base for the next reload.
SPFX_API void spfx_store_saved(spfx_store *store, spfx_id doc, const void *text, size_t size);
// Tells the store that the document's file is gone: closes a clean document, marks one with unsaved edits
// MISSING. True if it was closed. If the file comes back, spfx_store_reload takes it in as usual. Undoing a
// step that touched a closed document reports and drops that step.
SPFX_API bool spfx_store_removed(spfx_store *store, spfx_id doc);
// Writes up to capacity IDs of the open documents, lowest ID first, and returns how many there are.
SPFX_API size_t spfx_store_documents(const spfx_store *store, spfx_id *out, size_t capacity);
// The path a document was loaded or created with, or moved to since; NULL for an unknown ID.
SPFX_API const char *spfx_store_path(const spfx_store *store, spfx_id doc);
// Tells the store that the document's file was renamed. Only diagnostics and hints use the path.
SPFX_API void spfx_store_moved(spfx_store *store, spfx_id doc, const char *path);

// ---- Reading ----

// The value text of a field; NULL when unset (the default applies) or the object does not exist.
SPFX_API const char *spfx_doc_get(const spfx_store *store, spfx_at at, const char *key);
// Typed reads. Each returns false, leaving out untouched, when unset or of another type.
SPFX_API bool spfx_doc_get_bool(const spfx_store *store, spfx_at at, const char *key, bool *out);
SPFX_API bool spfx_doc_get_int(const spfx_store *store, spfx_at at, const char *key, int64_t *out);
SPFX_API bool spfx_doc_get_float(const spfx_store *store, spfx_at at, const char *key, float *out);
SPFX_API bool spfx_doc_get_floats(const spfx_store *store, spfx_at at, const char *key, float *out,
                                  size_t count);
SPFX_API bool spfx_doc_get_string(const spfx_store *store, spfx_at at, const char *key, char *out,
                                  size_t size);
SPFX_API bool spfx_doc_get_ref(const spfx_store *store, spfx_at at, const char *key, spfx_ref *out);

// Copies the comment lines right above the object's header, without their "#", to `out` and ends it with a
// zero byte. Returns how long they are in full, which may be more than fits; 0 if there are none.
SPFX_API size_t spfx_doc_comment(const spfx_store *store, spfx_at at, char *out, size_t size);
// "entity", "row", ...; NULL if the object does not exist.
SPFX_API const char *spfx_doc_kind(const spfx_store *store, spfx_at at);
// Zero for top-level objects.
SPFX_API spfx_id spfx_doc_parent(const spfx_store *store, spfx_at at);
// Writes up to capacity child IDs in order and returns how many there are.
SPFX_API size_t spfx_doc_children(const spfx_store *store, spfx_at at, spfx_id *out, size_t capacity);
// Writes up to capacity field keys in file order and returns how many there are.
SPFX_API size_t spfx_doc_keys(const spfx_store *store, spfx_at at, const char **out, size_t capacity);
// By name path ("Lights/Torch") or "#id". A zero object if nothing or several match (reported).
SPFX_API spfx_at spfx_doc_find(const spfx_store *store, spfx_id doc, const char *path);

// ---- Edits ----

// Every function below is one step in history unless a step is already open, when it joins it.

// Opens a step named for the Undo menu. Nested calls join the outer step.
SPFX_API bool spfx_doc_begin(spfx_store *store, const char *label);
// Lets the open step join the previous one if both carry this key and are under 500 ms apart.
SPFX_API void spfx_doc_merge_key(spfx_store *store, const char *key);
// Makes the step permanent. False, with everything rolled back, if an edit in it failed.
// A step with no net change records nothing.
SPFX_API bool spfx_doc_commit(spfx_store *store);
// Reverts the whole open step.
SPFX_API void spfx_doc_cancel(spfx_store *store);
// True between a begin and the matching commit or cancel. Reload and removed refuse to work then.
SPFX_API bool spfx_doc_step_open(const spfx_store *store);

// Sets a field to TOML text, or unsets it with NULL. A value equal to the default unsets it. Setting the
// same field again within one step keeps the first previous value, so a drag is one undo.
SPFX_API bool spfx_doc_set(spfx_store *store, spfx_at at, const char *key, const char *value);
SPFX_API bool spfx_doc_set_bool(spfx_store *store, spfx_at at, const char *key, bool value);
SPFX_API bool spfx_doc_set_int(spfx_store *store, spfx_at at, const char *key, int64_t value);
SPFX_API bool spfx_doc_set_float(spfx_store *store, spfx_at at, const char *key, float value);
SPFX_API bool spfx_doc_set_floats(spfx_store *store, spfx_at at, const char *key, const float *values,
                                  size_t count);
SPFX_API bool spfx_doc_set_string(spfx_store *store, spfx_at at, const char *key, const char *value);
SPFX_API bool spfx_doc_set_ref(spfx_store *store, spfx_at at, const char *key, const spfx_ref *ref,
                               const char *hint);
// Like spfx_doc_set, for a value that spfx_doc_get gave: one that breaks its field's rule is kept as well, as
// reading a file keeps it, so that a copy has all that its original has. False if it isn't a TOML value.
SPFX_API bool spfx_doc_copy_value(spfx_store *store, spfx_at at, const char *key, const char *value);

// A component is present while any of its keys is. These add it with defaults, or unset all of it.
SPFX_API bool spfx_doc_add_component(spfx_store *store, spfx_at at, const char *component);
SPFX_API bool spfx_doc_remove_component(spfx_store *store, spfx_at at, const char *component);
SPFX_API bool spfx_doc_has_component(const spfx_store *store, spfx_at at, const char *component);

// Adds an empty object under parent. Returns a zero object if the kind is not allowed there.
SPFX_API spfx_at spfx_doc_add(spfx_store *store, spfx_at parent, const char *kind, spfx_id after);
// Removes an object and everything under it.
SPFX_API bool spfx_doc_remove(spfx_store *store, spfx_at at);
// Moves an object within its document. False if it would become its own ancestor.
SPFX_API bool spfx_doc_move(spfx_store *store, spfx_at at, spfx_id new_parent, spfx_id after);

// ---- History ----

// Undoes the newest step touching focus (zero: any document), in every document that step touched.
// All or nothing: if a later change altered what it changed, it says so, drops the step from history and
// returns false, so the next call undoes the step before it.
SPFX_API bool spfx_doc_undo(spfx_store *store, spfx_id focus);
// Redoes under the same rule.
SPFX_API bool spfx_doc_redo(spfx_store *store, spfx_id focus);
// Name of the step undo or redo would take; NULL if none.
SPFX_API const char *spfx_doc_undo_label(const spfx_store *store, spfx_id focus);
SPFX_API const char *spfx_doc_redo_label(const spfx_store *store, spfx_id focus);

// ---- Edits as data ----

typedef enum spfx_doc_edit_kind {
  SPFX_DOC_EDIT_NONE = 0,
  SPFX_DOC_EDIT_SET,
  SPFX_DOC_EDIT_INSERT,
  SPFX_DOC_EDIT_REMOVE,
  SPFX_DOC_EDIT_MOVE
} spfx_doc_edit_kind;

typedef struct spfx_doc_place {
  spfx_id parent, after;
} spfx_doc_place; // after is SPFX_DOC_FIRST for the first

// One primitive edit. It applies only while what it says was there before is still there.
//
// The lines and keys keep bytes and order exact. Where they are NULL the store writes the line itself and
// places it by schema order. A from_key or to_key of "" means the first line. A MOVE to another parent uses
// all four for the object's `parent` line. With key "", the lines are the comment block and the header line
// below it; on the document itself, key "" is the comments after its last line.
typedef struct spfx_doc_edit {
  spfx_doc_edit_kind kind;
  spfx_at at;
  const char *key;                      // SET; "" is the comment block above the object's header
  const char *before, *after;           // SET: value text; NULL: not set
  bool had_component, has_component;    // SET: whether the key's component existed before and after
  const char *before_line, *after_line; // SET, MOVE: the lines exactly as written, with their comments
  const char *from_key, *to_key;        // SET, MOVE: the key the line follows before and after
  const char *block;                    // INSERT, REMOVE: the object's lines, exactly as written
  spfx_doc_place from;                  // REMOVE, MOVE
  spfx_doc_place to;                    // INSERT, MOVE
} spfx_doc_edit;

typedef struct spfx_doc_edits {
  spfx_doc_edit *items;
  size_t count;
  void *owner;
} spfx_doc_edits;
// Frees a list filled by this library. Zeroed lists are ignored.
SPFX_API void spfx_doc_edits_free(spfx_doc_edits *edits);

// The edits that would turn the document into this file text. False if the text is damaged.
SPFX_API bool spfx_doc_diff(spfx_store *store, spfx_id doc, const void *text, size_t size,
                            spfx_doc_edits *out);
// Applies, as one step, each edit whose "before" still holds. Returns how many were refused and writes up
// to capacity of their indices into refused (may be NULL).
SPFX_API size_t spfx_doc_apply(spfx_store *store, const spfx_doc_edit *edits, size_t count, const char *label,
                               size_t *refused, size_t capacity);
// Takes in new disk text, outside the undo stack: the document becomes that text with the unsaved edits
// applied again. Where both changed the same thing the unsaved value stays and is reported. Returns the
// number of such conflicts, or -1 if the text is damaged, which leaves the document as it was.
SPFX_API int spfx_store_reload(spfx_store *store, spfx_id doc, const void *text, size_t size);

// ---- Listeners ----

typedef enum spfx_doc_origin {
  SPFX_DOC_ORIGIN_EDIT = 0,
  SPFX_DOC_ORIGIN_UNDO,
  SPFX_DOC_ORIGIN_REDO,
  SPFX_DOC_ORIGIN_DISK
} spfx_doc_origin;

// Called after each primitive, including those of an unfinished drag, and with edit == NULL when a step
// ends. A listener must not edit the store.
typedef void (*spfx_store_listen_fn)(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin);
// Returns a token for unlisten; zero if memory runs out.
SPFX_API uint32_t spfx_store_listen(spfx_store *store, spfx_store_listen_fn fn, void *user);
// Unknown tokens are ignored.
SPFX_API void spfx_store_unlisten(spfx_store *store, uint32_t token);

#ifdef __cplusplus
}
#endif
#endif
