// Private to the event sheets (tools/sheet). Each block names the file that implements it.
//
// A sheet is read in two steps. Every value a person typed is parsed alone and printed again from its syntax
// tree, as Luau and in words. Then the rows are put together as lines of Luau, one per condition or action.
#ifndef SHT_SHEET_H
#define SHT_SHEET_H

#include "script/shim.h"

#include <spfx/tools/document.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHT_MAX_VALUE 4096u // Bytes of one value or text a person typed.
#define SHT_MAX_LABEL 400u  // Bytes of a row's sentence in a message or comment.
#define SHT_MAX_DEPTH 32    // Rows inside rows.

// ---- names.c: what a word in a value can mean ----

typedef enum sht_kind {
  SHT_ANY = 0, // Not known here. The type checker or the running game finds out.
  SHT_NIL,
  SHT_NUMBER,
  SHT_BOOL,
  SHT_TEXT,
  SHT_VECTOR,
  SHT_COLOR,
  SHT_ASSET,
  SHT_ENTITY,
  SHT_COMPONENT
} sht_kind;

typedef struct sht_type {
  sht_kind kind;
  bool maybe;                      // It can also be nothing (nil).
  const spfx_type_info *component; // COMPONENT
  // ENTITY: it can also be the entity that stands for nobody. Luau takes that one for true, unlike nil.
  bool nobody;
  // ENTITY: a row's own variable, or what comes from one. It's nil for none, and may be despawned.
  bool gone;
} sht_type;

typedef struct sht_variable {
  const char *name;
  sht_type type;
  bool local;                      // It belongs to a row, not to the sheet.
  const struct sht_variable *next; // The one looked at after this.
} sht_variable;

typedef BAS_ARRAY(const char *) sht_name_list;

// A field that a script or sheet declares, by any name it's declared under.
typedef struct sht_field {
  const char *name;
  sht_kind kind; // SHT_ANY if two declare it differently.
  uint64_t only; // The one that declares it, or 0 if several do.
} sht_field;

typedef struct sht_fields {
  BAS_ARRAY(sht_field) items;
  bas_map by_name;
  bas_arena arena; // Holds the names.
  uint64_t key;    // Of the declarations it was made from.
  int built;       // How often it was made anew.
} sht_fields;

// Everything a value can refer to, and what was found out while reading values.
typedef struct sht_names {
  bas_arena *arena; // Holds every string made here.
  const spfx_script_env *env;
  const char *const *components;
  size_t component_count;
  const sht_variable *variables; // Rows' own first, then the sheet's.
  sht_name_list row_variables;   // Of any row, for a better message.
  const sht_fields *fields;      // Of every script and sheet in the environment, kept there.
  sht_fields sheets;             // Of the sheets in the store.
  spfx_id sheet;                 // This one: what the environment says about its own fields is old.
  bool others_unsure;            // Some may not be known yet, so a missing one isn't an error.
  bool has_dt;                   // The code is inside a function with a `dt`.
  sht_name_list needs;           // Out: components used, in the order of their first use.
  sht_name_list images;          // Out: declarations of the hidden fields that hold images named in rows.
  const char *problem, *hint;    // Out: why the last call failed, or a warning if it didn't. Else NULL.
} sht_names;

// Whether another script or sheet declares a field of this name, and of which kind.
bool sht_other(const sht_names *names, const char *name, sht_kind *kind);
void sht_other_names(const sht_names *names, sht_name_list *out);
// Names of the environment and of the sheets in the store. Free with sht_names_free.
void sht_names_open(sht_names *names, const spfx_script_env *env, const spfx_store *store, spfx_id sheet,
                    bas_arena *arena);
void sht_names_free(sht_names *names);
void sht_name_list_add(const sht_names *names, sht_name_list *list, const char *name); // Each only once.
bool sht_name_list_has(const sht_name_list *list, const char *name);
const char *sht_nearest(const sht_name_list *list, const char *name);

// A member that every entity has.
typedef struct sht_member {
  const char *name;
  sht_kind kind; // Of the value, or of what the function gives.
  bool maybe, function, read_only;
} sht_member;
const sht_member *sht_members(size_t *count);
const sht_member *sht_find_member(const char *name);

// A library such as `math`. kind is what its functions give.
typedef struct sht_library {
  const char *name;
  sht_kind kind;
  const char *functions; // Separated and surrounded by spaces.
  const char *values;    // The same; those of `color` are colors, all others numbers or vectors.
} sht_library;
const sht_library *sht_find_library(const char *name);
void sht_library_names(const sht_names *names, sht_name_list *out);

const spfx_function_info *sht_find_function(const spfx_registry *registry, const char *name, bool *method);
const char *sht_component(const sht_names *names, const char *name); // NULL if there's none of that name.
sht_type sht_type_of(spfx_kind kind);

// A field of a component, or a part of one: size_x. False if a script can't reach it.
bool sht_find_field(const spfx_type_info *component, const char *name, sht_type *type);
void sht_field_names(const sht_names *names, const spfx_type_info *component, sht_name_list *out);
// The sheet phrase of a component's field: "{entity} color". NULL: none. A part has the phrase of the whole.
const char *sht_field_phrase(const sht_names *names, const char *component, const char *field);
const spfx_item_meta *sht_item_meta(const spfx_script_env *env, const char *name, bool function);

// A name that a variable can't have, because it already means something. Gives the reason, or NULL.
const char *sht_taken_name(const char *name);

// ---- expression_shim.cpp ----

typedef enum sht_form {
  SHT_FORM_VALUE,
  SHT_FORM_CONDITION, // Only whether it's true counts. An entity is, if there is one.
  SHT_FORM_TARGET,    // Something that can be set.
  SHT_FORM_CALL       // One call, as an action.
} sht_form;

// How strongly an operator holds its two sides together, as in Luau's own table.
enum {
  SHT_OR_BINDS = 1,
  SHT_AND_BINDS = 2,
  SHT_COMPARE_BINDS = 3,
  SHT_ADD_BINDS = 6,
  SHT_NOT_BINDS = 8,
  SHT_WORD_BINDS = 100 // No operator at all, or brackets around it.
};

typedef struct sht_value {
  const char *code;  // Luau on one line.
  const char *typed; // The same as a person would write it in the sheet.
  // In words, for a plain name: "score", "its color", "this". NULL for anything else.
  const char *words;
  // For a yes/no field with a phrase such as "{entity} is mirrored": "this" and "mirrored". Else NULL.
  const char *subject, *predicate;
  // For a field of another script: the entity and the field's name. The code only reads it.
  const char *owner, *field;
  sht_type type;
  int priority;  // Of the operator at its top, one of SHT_*_BINDS. Anything lower needs brackets there.
  bool constant; // A number, a text, true, false or nil.
  int said;      // Like priority, of the operator at the top of what was typed.
  // The test whether there is an entity, where Luau wouldn't tell by itself. Else NULL.
  const char *there;
  int there_priority;
  bool effect; // It calls a function of the schema, so it mustn't be written twice.
  // Something to call once before the rest: the value is `first` if that is an entity, else `code`.
  const char *first;
} sht_value;

// Reads one expression. False, with names->problem, if it is anything else or uses an unknown name.
bool sht_read_value(sht_names *names, sht_form form, spfx_str text, sht_value *out);

// The text as it has to stand between these quotes, '"' or '`'. With 0 it's only made fit for one line of a
// comment or message: line breaks and the like become spaces. Marks that turn the direction of writing are
// written as escapes, or left out with 0.
const char *sht_quote(bas_arena *arena, spfx_str text, char quote);

// ---- vocabulary.c ----

typedef enum sht_op {
  SHT_OP_FUNCTION = 0, // Of the schema.
  SHT_OP_ALWAYS,
  SHT_OP_START,
  SHT_OP_EVERY,
  SHT_OP_ELSE,
  SHT_OP_COMPARE,
  SHT_OP_TEST,
  SHT_OP_PRESSED,
  SHT_OP_HELD,
  SHT_OP_RELEASED,
  SHT_OP_HAS,
  SHT_OP_SET,
  SHT_OP_ADD,
  SHT_OP_SUBTRACT,
  SHT_OP_TOGGLE,
  SHT_OP_DESTROY,
  SHT_OP_WAIT,
  SHT_OP_WAIT_UNTIL,
  SHT_OP_STOP,
  SHT_OP_LOG,
  SHT_OP_SCRIPT
} sht_op;

#define SHT_MAX_PARAMS 16

typedef struct sht_verb {
  spfx_sheet_verb verb;
  sht_op op;
  bool method;             // FUNCTION: called on an entity, its first parameter.
  const spfx_kind *params; // FUNCTION: the kind of each parameter.
} sht_verb;

const sht_verb *sht_find_verb(spfx_script_env *env, spfx_sheet_role role, const char *op);
// Every op of a role, for suggestions.
void sht_ops(spfx_script_env *env, spfx_sheet_role role, const sht_names *names, sht_name_list *out);
// Whether sheets will know this word later, and what to do until then (hint, may be NULL).
bool sht_later_word(spfx_sheet_role role, const char *word, const char **hint);
void sht_vocabulary_free(spfx_script_env *env);
// Where names.c keeps the fields of the environment's files. It goes when the words do.
sht_fields *sht_env_fields(spfx_script_env *env);
void sht_fields_free(sht_fields *fields, spfx_allocator a);

// ---- param.c: what the fields of an object hold ----

// Reads a text in which {expression} inserts a value, and {{ and }} stand for one bracket.
bool sht_read_text(sht_names *names, spfx_str text, sht_value *out);
// Reads one parameter of a condition, action or trigger. False with names->problem if it's wrong; out then
// still holds what a sentence can show. A parameter that isn't set gives an empty code.
bool sht_read_param(sht_names *names, const spfx_store *store, spfx_at at, const spfx_sheet_param *param,
                    sht_value *out);
// A text field, in the arena. NULL if it's unset or no text.
const char *sht_field_text(const sht_names *names, const spfx_store *store, spfx_at at, const char *key);
// The name, type and first value of a variable, as Luau for its declaration. False with names->problem if
// it's wrong.
bool sht_read_variable(sht_names *names, const spfx_store *store, spfx_at at, sht_variable *out,
                       const char **code);

// The code of an entity to call something on. NULL with names->problem if the value is something else.
const char *sht_entity_code(sht_names *names, const sht_value *value);

// ---- sentence.c ----

// The sentence of a row, condition, action or variable, in the arena. curly: with the quotes of a printed
// text, else with those of a source file. names must know the variables of the sheet and the rows around it.
const char *sht_sentence(sht_names *names, spfx_script_env *env, const spfx_store *store, spfx_at at,
                         bool curly);
// Declares the variables of the sheet and of the rows that at is in, outermost first.
void sht_declare_around(sht_names *names, const spfx_store *store, spfx_at at);

// Cuts a text to this many bytes at the most, between two characters, and shows that by an ellipsis.
const char *sht_cut(bas_arena *arena, const char *text, size_t bytes);

// ---- compile.c ----

typedef struct sht_job {
  spfx_script_env *env;
  const spfx_store *store;
  spfx_id sheet;
  const char *path;
  spfx_diag_sink diag;
  bool strip;
  bool others_unsure; // As in sht_names.
} sht_job;

// Compiles a sheet and gives its Luau to the environment. Free both results with spfx_script_free.
bool sht_compile(const sht_job *job, spfx_bytes *luau, spfx_bytes *payload);

// ---- doc_schema.c ----

// The rule of a field in a sheet document. False for a key this build doesn't know. kind is "variable",
// "row", "if" or "do".
bool sht_doc_field(const char *kind, const char *key, spfx_doc_field_rule *out);

// ---- importer.c ----

// Adds the importer that cooks sheets. env must outlive the project. False if there already is one.
bool sht_add_importer(spfx_project *project, spfx_script_env *env);

#ifdef __cplusplus
}
#endif
#endif
