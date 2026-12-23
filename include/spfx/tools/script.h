// Compiling and checking scripts, and compiling event sheets. libspfx_tools only: nothing here
// ships in a game.
//
// Pure memory, like the document store: nothing here reads a file except through the project calls named. An
// spfx_script_env belongs to the thread that created it. Luau is read on a thread of the tools' own while the
// call waits, and `diag` and `find` of the environment are still called on the thread that called. `diag` is
// called when the work is done, right before the call returns, so it may use the environment itself; one that
// always checks the script again that it is told about never ends. `find` is called in the middle of the work
// and can't set files, and neither can what it calls; an attempt is refused and reported.
#ifndef SPFX_TOOLS_SCRIPT_H
#define SPFX_TOOLS_SCRIPT_H

#include <spfx/meta.h>          // labels, tooltips, units and sheet phrases
#include <spfx/script_blob.h>   // the payload these produce
#include <spfx/tools/project.h> // spfx_project, spfx_store, spfx_at

#ifdef __cplusplus
extern "C" {
#endif

// ---- The environment: every name a script or sheet can see ----

typedef struct spfx_script_env spfx_script_env;

typedef struct spfx_script_env_desc {
  spfx_allocator allocator; // Zero: the C heap.
  spfx_diag_sink diag;      // No function: stderr.
  const spfx_registry *registry;
  const spfx_meta *const *metas; // May be NULL: names are used where labels are missing.
  size_t meta_count;
  // The asset at a project path; zero if there's none. NULL: paths in scripts can't be resolved.
  spfx_id (*find)(void *user, const char *path);
  void *user;
} spfx_script_env_desc;

// NULL if memory runs out. The registry and metas must outlive the environment.
SPFX_API spfx_script_env *spfx_script_env_create(const spfx_script_env_desc *desc);
SPFX_API void spfx_script_env_destroy(spfx_script_env *env); // NULL is ignored.

// Gives the environment the current text of a script, unsaved edits included, so that
// sheets see its fields. A compiled sheet's Luau is given the same way. NULL source removes the file.
SPFX_API bool spfx_script_env_set_file(spfx_script_env *env, spfx_id script, const char *path,
                                       const char *source, size_t size);

// The generated definition file (project.d.luau): what autocomplete and type checking see. Free with
// spfx_script_free.
SPFX_API spfx_bytes spfx_script_definitions(spfx_script_env *env);

// ---- Declarations: read from the syntax tree, never by running code ----

typedef struct spfx_script_declared_field {
  const char *name, *was, *doc, *unit; // doc is the comment above the line; NULL where absent
  const char *says;                    // the line of that comment with {} in it: "Jumps {} high"
  spfx_kind kind;
  uint8_t flags;          // SPFX_FIELD_*
  const char *asset_kind; // ASSET
  const char *const *choices;
  size_t choice_count; // ENUM
  double number[4];    // default, as in spfx_script_field
  spfx_id asset;
  const char *text;
  uint32_t capacity; // STRING: bytes including the NUL
  double min, max;   // both zero: unlimited
  uint32_t line;
} spfx_script_declared_field;

typedef struct spfx_script_declaration {
  const spfx_script_declared_field *fields;
  size_t field_count;
  const char *const *needs;
  size_t need_count;
  int32_t order;
} spfx_script_declaration;

// The declared fields of a file given with set_file, for the inspector. It works while a function body has a
// syntax error. NULL for an unknown file. Valid until that file is set again.
SPFX_API const spfx_script_declaration *spfx_script_declared(const spfx_script_env *env, spfx_id script);

// ---- Compile and check ----

// Compiles a file given with set_file to a payload. strip leaves out line details used only in development.
// Free the result with spfx_script_free. Empty on a syntax error or a bad declaration, which is reported.
// Type errors do not stop it.
SPFX_API spfx_bytes spfx_script_compile(spfx_script_env *env, spfx_id script, bool strip);
SPFX_API void spfx_script_free(spfx_script_env *env, spfx_bytes data);

// Strict type check of one file. Returns the number of errors reported.
SPFX_API size_t spfx_script_check(spfx_script_env *env, spfx_id script);

// ---- Event sheets ----

typedef enum spfx_sheet_role {
  SPFX_SHEET_TRIGGER, // a row's `on`
  SPFX_SHEET_CONDITION,
  SPFX_SHEET_ACTION
} spfx_sheet_role;

typedef enum spfx_sheet_param_kind {
  SPFX_SHEET_EXPRESSION, // one Luau expression
  SPFX_SHEET_TARGET,     // something assignable: a variable or a property path
  SPFX_SHEET_NAME,       // an identifier: a tag, an input action, a name being bound
  SPFX_SHEET_TEXT,       // plain text; {expression} inserts a value
  SPFX_SHEET_ASSET,      // an asset reference
  SPFX_SHEET_CHOICE      // one of `choices`
} spfx_sheet_param_kind;

typedef struct spfx_sheet_param {
  const char *name; // the key in the sheet document
  spfx_sheet_param_kind kind;
  bool optional;
  const char *const *choices; // NULL-terminated, or NULL
} spfx_sheet_param;

// One entry of the vocabulary: what the editor offers under "add condition" or "add action". Generated from
// the schema, every script's declared fields and the fixed built-ins.
typedef struct spfx_sheet_verb {
  const char *op; // the document value: "compare", "start", "set", a schema function's name
  spfx_sheet_role role;
  const char *phrase; // "Set {target} to {value}"
  const char *group;  // editor menu heading
  const spfx_sheet_param *params;
  size_t param_count;
} spfx_sheet_verb;

// Writes up to max verbs of one role and returns how many there are.
SPFX_API size_t spfx_sheet_verbs(spfx_script_env *env, spfx_sheet_role role, const spfx_sheet_verb **out,
                                 size_t max);

// Compiles a sheet document to readable Luau and its payload, and gives the Luau to the environment. Free
// both with spfx_script_free. False, reporting row and block, if anything is wrong.
SPFX_API bool spfx_sheet_compile(spfx_script_env *env, const spfx_store *store, spfx_id sheet, bool strip,
                                 spfx_bytes *luau, spfx_bytes *payload);

// A row, condition or action as an English sentence. Returns the length needed and truncates like snprintf.
SPFX_API size_t spfx_sheet_sentence(spfx_script_env *env, const spfx_store *store, spfx_at at, char *out,
                                    size_t size);

// ---- Project integration ----

// Declares the component type of a script from its fields, in any registry: scenes that use the script can
// then be cooked and shown without running it. Zero if the file is unknown or its declaration is wrong.
SPFX_API spfx_type spfx_script_declare_type(const spfx_script_env *env, spfx_id script,
                                            spfx_registry *registry);

// Registers the importers that cook .luau files and sheet documents into SPFX_BLOB_SCRIPT blobs and record
// the assets their fields name. env must outlive the project. False if already registered.
SPFX_API bool spfx_script_add_importers(spfx_project *project, spfx_script_env *env);

// The environment of an open project. It knows every script and sheet as of the last spfx_project_update,
// unsaved edits included, and lives as long as the project.
SPFX_API spfx_script_env *spfx_project_script_env(spfx_project *project);

#ifdef __cplusplus
}
#endif
#endif
