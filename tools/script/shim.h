// Private to the script tools (tools/script and tools/sheet). Each block names the file that implements it.
//
// Luau's parser, compiler and type checker are C++ and throw. The *_shim.cpp files are the only ones that see
// them: they catch everything, change none of Luau's global settings, and hand over plain C data.
#ifndef SCT_SHIM_H
#define SCT_SHIM_H

#include "tools.h"

#include <spfx/tools/script.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCT_MAX_SOURCE (8u << 20) // Bytes of one script, or of the Luau made from one sheet.
#define SCT_TEXT_SIZE  128u       // Bytes of a text field that doesn't say, including the NUL.
// Three of the 256 fields a component type can have are `source`, `disabled` and `started`.
#define SCT_MAX_FIELDS (SPFX_SCRIPT_MAX_FIELDS - 3)

// One file, and where problems in it are reported.
typedef struct sct_source {
  spfx_id id;
  const char *path;
  spfx_str text;
} sct_source;

// What a declaration may refer to outside its file. Every part may be left out.
typedef struct sct_names {
  spfx_id (*find)(void *user, const char *path); // NULL: paths aren't looked up, and nothing is said.
  void *user;
  const char *const *components; // For spfx.need. NULL: every name is accepted.
  size_t component_count;
} sct_names;

// ---- deep.c ----

// Runs fn(user) on a thread of its own and waits for it. Luau's parser, compiler and type checker go through
// code by recursion and take up to 2.4 MB for the deepest that the parser lets through, while the main thread
// of a program has 1 MB on Windows. False if the system gives no thread; fn was not called then.
bool sct_on_deep_stack(void (*fn)(void *user), void *user);

// ---- env.c, for the case that there is no thread ----

void sct_report_no_thread(spfx_diag_sink diag, spfx_id script, const char *path);

// ---- declare_shim.cpp ----

// Reads the declared fields into the arena and reports what's wrong with them. A syntax error elsewhere in
// the file is ignored, unless code isn't NULL: then the file is compiled too, without the names of locals if
// strip. False if there was an error; the declaration then holds the fields that could still be read.
bool sct_read(const sct_source *source, const sct_names *names, bas_arena *arena, spfx_diag_sink diag,
              spfx_script_declaration *declaration, spfx_bytes *code, bool strip);

// ---- callbacks_shim.cpp ----

// Warns about callbacks that will never be called because of their name, and about an untyped `self`. False,
// reported, if there is no thread to do it on.
bool sct_check_callbacks(const sct_source *source, spfx_diag_sink diag);

// ---- check_shim.cpp ----

typedef struct sct_checker sct_checker;

// A type checker that knows the given definitions. NULL, reported, if they are wrong.
sct_checker *sct_checker_create(spfx_str definitions, spfx_diag_sink diag);
void sct_checker_destroy(sct_checker *checker);

// Reports every type error of one file and returns how many. A syntax error is reported alone.
size_t sct_checker_run(sct_checker *checker, const sct_source *source, spfx_diag_sink diag);

// ---- definitions.c ----

// Writes project.d.luau into the arena.
spfx_str sct_definitions(const spfx_registry *registry, const spfx_meta *const *metas, size_t meta_count,
                         bas_arena *arena);

// The names spfx.need accepts, in the order of the definitions.
const char *const *sct_components(const spfx_registry *registry, bas_arena *arena, size_t *count);

// The Luau type of one of those components, such as "Sprite". In the arena.
const char *sct_component_type(bas_arena *arena, const char *name);

// Whether scripts can call a function of the schema, and if so, whether as entity:name() or as name().
bool sct_function_offered(const spfx_function_info *function, bool *method);

// The names every entity has, which hide components and functions of the same name. Ends with NULL.
const char *const *sct_entity_members(void);

// ---- compile.c ----

// Where one generated line of a sheet came from.
typedef struct sct_line {
  spfx_id row, block;
  const char *label; // The row as a sentence. NULL: none.
} sct_line;

// A variable of a sheet and the id of its object, which stays when it is renamed.
typedef struct sct_field_id {
  const char *field;
  spfx_id id;
} sct_field_id;

typedef struct sct_build {
  sct_source source;
  sct_names names;
  spfx_allocator allocator; // For the result.
  spfx_diag_sink diag;
  bool strip; // Leaves out the labels of lines and the names of locals.
  bool sheet; // The text was generated from a sheet, and lines tells from where: entry i is line i + 1.
  const sct_line *lines;
  size_t line_count;
  const sct_field_id *ids; // Sheets only. They reach the running game in the payload.
  size_t id_count;
} sct_build;

// Compiles Luau to a payload. Empty if anything is wrong, which is reported. Free it with bas_free. Uses only
// what it's given, so any thread may call it.
spfx_bytes sct_build_payload(const sct_build *build);

// Reads a declaration as sct_read does without compiling, and also refuses one too large for a component.
bool sct_declare(const sct_source *source, const sct_names *names, bas_arena *arena, spfx_diag_sink diag,
                 spfx_script_declaration *declaration);

// ---- env.c ----

typedef struct sct_file {
  sct_source source; // Owned by the arena.
  bas_arena arena;
  spfx_script_declaration declaration;
  bool declared;         // The declaration has no errors.
  const sct_line *lines; // Where each line of a sheet came from. Owned by the arena; NULL for a script.
  size_t line_count;
} sct_file;

struct spfx_script_env {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  const spfx_registry *registry;
  const spfx_meta *const *metas;
  size_t meta_count;
  spfx_id (*find)(void *user, const char *path);
  void *user;
  BAS_ARRAY(sct_file *) files; // In the order of their ids, so that nothing depends on the order of loading.
  sct_checker *checker;        // NULL until something is checked.
  uint64_t checker_key;        // Hash of the definitions it was made from.
  struct sht_vocabulary *vocabulary; // The words of sheets; NULL until something asks for them.
  spfx_importer sheet_importer;      // The project keeps a pointer to it.
};

const sct_file *sct_env_file(const spfx_script_env *env, spfx_id script); // NULL if unknown

// Runs work(user), which may read Luau, on another thread, and the callbacks of the environment on this one:
// `find` when it is asked, reports when all is done. Whatever a program calls has to go through here. Returns
// when the work is done. False if the system gives no thread; work was not called then, and nothing was said.
bool sct_env_serve(const spfx_script_env *env, void (*work)(void *user), void *user);

// Says that a file was generated from a sheet: problems in line i + 1 are then reported for the row and block
// of entry i, with its label in front. Copies the lines. Setting the file's text again forgets them, and an
// unknown script is ignored.
void sct_env_set_lines(spfx_script_env *env, spfx_id script, const sct_line *lines, size_t count);

// What a declaration in this environment may refer to. The component names live in the arena.
sct_names sct_env_names(const spfx_script_env *env, bas_arena *arena);

// The candidate most like a misspelled name, or NULL if none is close.
const char *sct_nearest(const char *name, const char *const *candidates, size_t count);

// Whether a name matches [a-z][a-z0-9_]* and fits a payload.
bool sct_good_name(const char *name);

// ---- tools/sheet/compile.c ----

// Gives the environment the Luau of a sheet without reporting anything, so its fields are known before it is
// cooked. False if it can't be compiled; then the environment forgets it.
bool sct_sheet_give(spfx_script_env *env, const spfx_store *store, spfx_id sheet);

#ifdef __cplusplus
}
#endif
#endif
