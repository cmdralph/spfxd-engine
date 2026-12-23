// The tree a project file is read into, and the functions between text (parse.c, write.c, value.c, id.c,
// tree.c) and edits (store.c, edit.c, history.c, diff.c, reload.c).
//
// Every byte of a file belongs to exactly one slice: comments above a line, the line's parts, or the footer.
// Writing joins the slices in tree order. An edit replaces one entry, links one object or moves one, so it
// costs the same in a small file and in a huge one.
#ifndef DOC_MODEL_H
#define DOC_MODEL_H

#include "base/base.h"

#include <spfx/tools/document.h>
#include <tomlc17.h>

// ---- Limits ----

// Checked before anything is allocated or handed to tomlc17. Items, nesting and key parts are tomlc17's own.
#define DOC_MAX_FILE      ((size_t)64 << 20)
#define DOC_MAX_BLOCK     ((size_t)1 << 20) // Bytes of one object, or of the head.
#define DOC_MAX_ITEMS     16384             // In one array.
#define DOC_MAX_FIELDS    1024 // In one object or inline table. tomlc17 compares each with all others.
#define DOC_MAX_NESTING   30   // Brackets and braces are counted separately.
#define DOC_MAX_KEY_PARTS 10

#define DOC_FORMAT     1   // The format number this build writes and the newest it can edit.
#define DOC_LINE_WIDTH 110 // Longer arrays are written with one item per line.
#define DOC_SCRIPT_KEY "text"
#define DOC_WHY_SIZE   200

// ---- Text being built ----

// Always ends in a NUL that len does not count, once something was added. Zeroed apart from the allocator is
// empty.
typedef struct doc_text {
  spfx_allocator allocator;
  char *ptr;
  size_t len, capacity;
} doc_text;
void doc_text_add(doc_text *text, spfx_str piece);
void doc_text_free(doc_text *text);

// ---- The tree (tree.c) ----

// One line of a file, or several for a long value. Copies share their strings; exactly one owner frees them.
typedef struct doc_entry {
  // The full dotted key under its current name, whatever the line spells: a renamed field, a quoted key and a
  // key below a [group] all read the same. A group line in the head is an entry too, with the key "[window]"
  // and a value whose ptr is NULL.
  spfx_str key;
  // The bytes of the line, in file order. All of them and the key end in a NUL that len does not count.
  spfx_str above; // Blank and comment lines.
  spfx_str lead;  // Indentation, key, "=" and spaces. The whole "[window]" for a group.
  spfx_str value; // TOML text.
  spfx_str tail;  // The rest of the line, comment and line ending included.
  void *memory;   // Holds the five strings; NULL when they live in the tree's arena.
  size_t memory_size;
  int line;     // Line of the key when the file was read. Zero for later entries.
  bool invalid; // The value broke its rule when it was read or made, so the default applies.
} doc_entry;

typedef struct doc_object {
  spfx_id id;      // Zero for the tree's root, which holds the fields of the document itself.
  spfx_str kind;   // "entity"; "" for the root. NUL-terminated.
  spfx_str above;  // Blank and comment lines above the header.
  spfx_str header; // The header line, with its comment and line ending.
  void *memory;    // Holds the three strings; NULL when they live in the tree's arena.
  size_t memory_size;
  BAS_ARRAY(doc_entry) entries;
  struct doc_object *parent; // The root for a top-level object; NULL for the root and detached objects.
  struct doc_object *first_child, *last_child, *previous, *next;
  int line;       // Line of the header when the file was read. Zero for later objects.
  bool damaged;   // Something in it could not be read; entries holds what could.
  bool misplaced; // Its parent line names no object or makes a cycle, so it was read as top level.
} doc_object;

// One document. Objects have stable addresses.
typedef struct doc_tree {
  spfx_allocator allocator;
  bas_arena arena;         // Strings of the file as it was read. Later ones are freed one by one.
  const char *path, *type; // In the arena.
  spfx_id id;
  bool id_written; // The file itself says its ID.
  spfx_doc_state state;
  int format;
  const char *eol; // "\n" or "\r\n", after the first line of the file.
  bool script;     // Luau or Slang: the root has the single entry "text", a TOML string.
  bool bom;        // The file began with a byte order mark, which is written again.
  bool unfinished; // The last line had no line ending. It has one here, and writing leaves the last one off.
  bool altered;    // Reading gave objects IDs or changed their order, so writing gives other bytes than were
                   // read.
  doc_object root;
  spfx_str footer; // Comments after the last line. NUL-terminated.
  void *footer_memory;
  size_t footer_size;
  bas_map index; // Object ID to doc_object *. The root is not in it.
} doc_tree;

typedef struct doc_context {
  spfx_allocator allocator;
  const spfx_doc_schema *schema; // NULL: nothing is checked.
  spfx_diag_sink diag;
  bool quiet; // Report nothing, for temporary trees.
} doc_context;

// The root for a zero ID, NULL for an unknown one.
doc_object *doc_find(const doc_tree *tree, spfx_id id);
// The object after this one in the order they are written: children first. Start with &tree->root.
doc_object *doc_next(const doc_object *object);
// Links a detached object without children below parent, after a sibling (NULL: as the first), and indexes
// it.
void doc_attach(doc_tree *tree, doc_object *object, doc_object *parent, doc_object *after);
// Takes an object without children out of the tree. The caller frees it or attaches it again.
void doc_detach(doc_tree *tree, doc_object *object);
// Moves an object and everything below it. The caller has checked that parent is not below object, and
// changes the parent line.
void doc_move(doc_object *object, doc_object *parent, doc_object *after);
// Frees a detached object and its entries. NULL is ignored.
void doc_object_free(const doc_tree *tree, doc_object *object);
void doc_entry_free(const doc_tree *tree, doc_entry *entry);
void doc_tree_free(doc_tree *tree);

// An entry holding its own copies of these strings. A value without a pointer makes a group.
doc_entry doc_entry_make(const doc_tree *tree, spfx_str key, spfx_str above, spfx_str lead, spfx_str value,
                         spfx_str tail);
// Gives an object its own copies of these strings and frees the ones it had.
void doc_object_make_header(const doc_tree *tree, doc_object *object, spfx_str kind, spfx_str above,
                            spfx_str header);
// Copies a string with a NUL to *at and moves *at past it.
spfx_str doc_store_str(char **at, spfx_str text);

// Index of an entry, or -1.
int doc_entry_find(const doc_object *object, const char *key);
// Puts an entry at an index and takes over its strings.
void doc_entry_insert(const doc_tree *tree, doc_object *object, int index, doc_entry entry);
// Takes an entry out. The caller frees it.
doc_entry doc_entry_take(doc_object *object, int index);

// ---- Reading (parse.c, piece.c, key.c) ----

// Reads a file. A tree always comes back unless the text is no project file (reported), when it is NULL; its
// state says whether it may be written. unwritten_id is the document's ID if the file has none; not zero. The
// same bytes always give the same tree: an object whose ID is missing or repeated gets one derived from the
// document's.
doc_tree *doc_parse(const doc_context *context, const char *path, spfx_id unwritten_id, const void *text,
                    size_t size);
// Reads the exact lines of one object, header included, as a detached object. NULL, with the reason in why,
// if they are anything else. The parent line is not looked at.
doc_object *doc_object_parse(const doc_context *context, const doc_tree *tree, spfx_str lines,
                             char why[DOC_WHY_SIZE]);
// Replaces the comment block and header line of an object by these lines, which must name the same kind and
// ID. On the root it replaces the comments after the last line of the file.
bool doc_object_set_header(const doc_context *context, doc_tree *tree, doc_object *object, spfx_str lines,
                           char why[DOC_WHY_SIZE]);
// Reads the exact lines of one field, comments above it included. key is the full key they must spell, alone
// or below the group that index falls in. The result is for that index of that object.
bool doc_entry_parse(const doc_context *context, const doc_tree *tree, const doc_object *object, int index,
                     const char *key, spfx_str lines, doc_entry *out, char why[DOC_WHY_SIZE]);

// Checks a key and appends its one normal spelling: parts joined by dots, quoted only where they must be.
bool doc_key_normalize(spfx_str key, doc_text *out);
// Length of the component at the start of a normal key: light.range gives light, script.rules.speed gives
// script.rules, inside.<id>.light.range gives inside.<id>.light. Zero for keys of a single part, so for name,
// but also for the marker of an empty component.
size_t doc_key_component(const char *key);
// Length of the part at the start of a normal key. It ends at a "." or at the NUL.
size_t doc_key_part(const char *key);
// Name of the [group] that a line at this index of an object falls in, or empty.
spfx_str doc_group_at(const doc_object *object, int index);
bool doc_key_in_group(spfx_str key, spfx_str group);
// Appends "key = " as it is spelled inside a group, or outside any if group is empty.
void doc_key_add_lead(doc_text *out, spfx_str key, spfx_str group);
// Index, from `from` on, of an entry that cannot stand beside key because one is a table holding the other,
// or -1. key may be a group, "[window]".
int doc_key_conflict(const doc_object *object, const char *key, int from);
// The deepest group of the object that key lies in, or empty: where its line belongs.
spfx_str doc_group_home(const doc_object *object, spfx_str key);
// Whether a group line already says that this table, or one inside it, is there.
bool doc_group_holds(const doc_object *object, const char *component, size_t length);

// ---- Schema ----

// Whether this build can create documents of a type: scene, prefab, project, sheet, material or asset. Files
// of other types are still read and kept. Scripts are told by their path instead.
bool doc_type_known(const char *type);
// The rule for a field, reserved keys (name, parent, prefab, spfx, id) included. False for unknown fields.
// The document's own fields have the kind "".
bool doc_rule(const spfx_doc_schema *schema, const char *type, const char *kind, const char *key,
              spfx_doc_field_rule *out);

// ---- Values (value.c) ----

// Reads exactly one TOML value with nothing around it. On success the caller frees out with toml_free, and
// doc_value_of gives the value. On failure there is nothing to free.
bool doc_value_parse(spfx_str text, toml_result_t *out, char why[DOC_WHY_SIZE]);
toml_datum_t doc_value_of(const toml_result_t *parsed);
// Whether a value fits a rule. why says what is wrong: "must be a number".
bool doc_value_check(const spfx_doc_field_rule *rule, toml_datum_t value, char why[DOC_WHY_SIZE]);
// Appends the canonical spelling of a value. False if it is no TOML value or breaks the rule. Without a rule,
// or where the rule takes anything, the text is kept as it is. column is where the value starts in its line.
bool doc_value_canonical(const spfx_doc_field_rule *rule, spfx_str text, size_t column, const char *eol,
                         doc_text *out, char why[DOC_WHY_SIZE]);
// Whether two values mean the same: spacing, number spelling and reference hints are ignored. NULL equals
// NULL only. The rule may be NULL.
bool doc_value_equal(const spfx_doc_field_rule *rule, const char *a, const char *b);

// Reading a value. False, leaving out untouched, if it has another type.
bool doc_value_bool(spfx_str text, bool *out);
bool doc_value_int(spfx_str text, int64_t *out);
bool doc_value_floats(spfx_str text, float *out, size_t count); // A count of 1 is a plain number.
bool doc_value_string(spfx_str text, doc_text *out);            // Appends.
// Writing one. Floats give the shortest text that reads back to the same 32-bit value, whatever the locale;
// false for infinities and not-a-number.
void doc_value_add_int(doc_text *out, int64_t value);
bool doc_value_add_float(doc_text *out, float value);
bool doc_value_add_double(doc_text *out, double value);
bool doc_value_add_floats(doc_text *out, const float *values, size_t count); // Always an array.
void doc_value_add_string(doc_text *out, spfx_str value);                    // Must be valid UTF-8.

// ---- Writing (write.c) ----

// Appends the whole file. Only for documents in the state OK or MISSING.
void doc_tree_write(const doc_tree *tree, doc_text *out);
// Append an object's or an entry's lines exactly as they are.
void doc_object_write(const doc_object *object, doc_text *out);
void doc_entry_write(const doc_entry *entry, doc_text *out);

// A detached object without fields: a blank line and "[kind.id]".
doc_object *doc_object_new(const doc_tree *tree, const char *kind, spfx_id id);
// Rewrites the comment after a header: an object's name, or a sheet row's "on" or "op". Empty removes it.
void doc_object_set_name(const doc_tree *tree, doc_object *object, spfx_str name);
// Where a new field belongs: among its component's fields, else by schema order, always before the first
// group unless the key falls in one.
int doc_entry_place(const doc_context *context, const doc_tree *tree, const doc_object *object,
                    const char *key);
// A new line for that index of the object. key is normal and value is TOML text.
doc_entry doc_entry_new(const doc_tree *tree, const doc_object *object, int index, const char *key,
                        spfx_str value);
// Replaces an entry's value and keeps its comments and spacing. An old name of the field becomes the current
// one.
void doc_entry_set_value(const doc_tree *tree, const doc_object *object, int index, spfx_str value);
// Whether an object is still within the limits a file is read with.
bool doc_object_fits(const doc_object *object);

// ---- IDs (id.c) ----

// Folds 64 random bits into the range of IDs. Never zero.
spfx_id doc_id_fold(uint64_t bits);
// The ID in a script's first comment block ("-- spfx:id ..." or "// spfx:id ..."), or zero.
spfx_id doc_id_in_script(spfx_str text);

#endif
