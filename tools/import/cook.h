// Cooking: from a source file or document to blobs, with a cache in the user folder.
//
// A cook is one spfx_import from start to end. File importers run on worker threads and see only what was
// copied for them; documents cook on the owning thread. Results are delivered on the owning thread.
#ifndef COK_COOK_H
#define COK_COOK_H

#include "project/project.h"

#include <stdatomic.h>

// ---- What a cook asked for ----

// Everything a result depends on besides its key. Asked again before a cached result is used.
typedef enum cok_ask_kind {
  COK_ASK_NONE = 0,
  COK_ASK_READ, // The bytes of another file.
  COK_ASK_FIND, // The ID behind a path or reference.
  COK_ASK_PATH, // Where the source lies.
  COK_ASK_ASSET // Its ID.
} cok_ask_kind;

typedef struct cok_ask {
  cok_ask_kind kind;
  int order;         // In which the importer asked. Zero: only the cache did, to check an old result.
  const char *text;  // READ, FIND: a path or reference. In the import's arena.
  tls_sha256 answer; // READ: hash of the bytes, zero for none. FIND, ASSET: the ID. PATH: its hash.
  tls_os_data data;  // READ.
} cok_ask;

typedef struct cok_output {
  char part[64]; // "" for the asset itself.
  spfx_id id;
  spfx_blob_type type;
  uint8_t *blob; // The whole blob, header included.
  size_t size;
} cok_output;

typedef struct cok_note { // A diagnostic. Strings may be NULL.
  spfx_severity severity;
  char *code, *message, *hint;
  spfx_id object;
  int line, column;
} cok_note;

typedef struct cok_dependency { // For knowing when to cook again.
  cok_ask_kind kind;
  char *text;
  spfx_id id; // FIND: the answer.
} cok_dependency;

// What one cook produced. Belongs to whoever receives it.
typedef struct cok_result {
  spfx_id asset;
  bool ok;
  bool from_cache;
  tls_sha256 key; // Equal keys: the same outputs.
  BAS_ARRAY(cok_output) outputs;
  BAS_ARRAY(cok_note) notes;
  BAS_ARRAY(cok_dependency) dependencies;
} cok_result;
void cok_result_free(cok_result *result); // NULL is ignored.
bool cok_part_valid(const char *part);    // "" names the asset itself.

// ---- The cache (cache.c) ----

// Two kinds of file, both named by a hash. The key of a source names the list of questions its importer asked
// last time. That key and today's answers name the outputs. So changing back to an earlier state, or two
// copies of one file with different IDs, find their results again.
#define COK_CACHE_FOLDER "cache"
#define COK_CACHE_LIMIT  ((uint64_t)4 << 30) // Past this the oldest files go until three quarters are left.

typedef struct cok_question {
  cok_ask_kind kind;
  char *text; // NULL for PATH and ASSET.
} cok_question;
typedef BAS_ARRAY(cok_question) cok_questions;

void cok_questions_encode(const cok_questions *questions, tls_os_data *out);
// False unless the bytes are one whole list. Fuzzed.
bool cok_questions_decode(const void *data, size_t size, cok_questions *out);
void cok_questions_free(cok_questions *questions);
void cok_result_encode(const cok_result *result, tls_os_data *out);
// Fills outputs and notes. Every ID in the blobs' headers is the one of asset or its parts. Fuzzed.
bool cok_result_decode(const void *data, size_t size, spfx_id asset, cok_result *out);

// One file of the cache. May be called from any thread; several programs may do so at once.
// False if it isn't there or isn't what was written.
bool cok_cache_load(const tls_os *os, const char *user_dir, const tls_sha256 *key, const char *ending,
                    tls_os_data *out);
void cok_cache_store(const tls_os *os, const char *user_dir, const tls_sha256 *key, const char *ending,
                     const tls_os_data *data);
void cok_cache_trim(const tls_os *os, const char *user_dir, uint64_t limit);

// ---- One cook (cook.c, io.c) ----

// What workers may know of the project's files: a copy, shared by all cooks started while nothing changes.
// Counted on the owning thread only.
typedef struct cok_state cok_state;
typedef struct cok_view_file {
  const char *path; // Of an asset, or of an unsaved sidecar.
  spfx_id id;       // Zero for a sidecar.
  const void *text; // The unsaved text; NULL if the file on disk is what counts.
  size_t size;
} cok_view_file;
typedef struct cok_view {
  int users;
  bas_arena arena;
  BAS_ARRAY(cok_view_file) files; // Sorted by path.
  bas_map ids;                    // Of the assets that exist.
} cok_view;
void cok_view_drop(cok_state *cook); // Frees the newest one; cooks that use it keep it.

typedef struct cok_setting {
  const char *key, *value;
} cok_setting;

struct spfx_import {
  // Set before it starts and only read from then on.
  spfx_project *project; // Not to be touched on a worker.
  const atomic_bool *stop;
  tls_os os;
  const char *root, *user_dir;
  cok_view *view;
  const spfx_importer *importer;
  spfx_cook_target target;
  const char *path;
  spfx_id asset;
  bool document;
  BAS_ARRAY(cok_setting) settings; // Sorted by key.

  bas_arena arena;
  tls_os_data source;
  bool have_source; // Otherwise the worker reads it.
  BAS_ARRAY(cok_ask) asks;
  int asked;
  BAS_ARRAY(spfx_id) needs; // Of the blob emitted next.
  bool failed;
  tls_sha256 source_hash;
  tls_sha256 source_key;                 // Names the list of questions.
  tls_os_data new_questions, new_result; // For the cache.
  cok_result *result;

  void (*done)(spfx_project *project, cok_result *result, void *user);
  void *user;
};

// The answer to a question, looked up once per cook. text is "" for PATH and ASSET.
const cok_ask *cok_ask_for(spfx_import *io, cok_ask_kind kind, const char *text, bool by_importer);
spfx_id cok_answer_id(const cok_ask *ask); // FIND and ASSET.
// Gives needs that were named after the last blob to that blob (io.c).
void cok_place_last_needs(spfx_import *io);
// Whether a path ends in one of "png,jpg", in any letter case.
bool cok_ending_in(const char *path, const char *endings);
// Whether there is something to cook: a file, or a document that was never saved.
bool cok_exists(const spfx_project *project, const prj_file *file);
// The ID behind a project path, "@id" or "@id:part" as things are now. Zero if there is none.
spfx_id cok_find(const spfx_project *project, const char *text);
// Starts cooking a file. done is called once on the owning thread, during a later pump of the jobs or, for a
// document, before this returns. It takes over the result. False if no importer takes the file.
bool cok_start(spfx_project *project, const prj_file *file, const spfx_cook_target *target,
               void (*done)(spfx_project *project, cok_result *result, void *user), void *user);
const spfx_importer *cok_importer_for(const spfx_project *project, const prj_file *file);
// Files the diagnostics of a result as those of the asset.
void cok_report_notes(spfx_project *project, const cok_result *result);
// Remembers which asset cooks the parts that a result refers to.
void cok_learn_parts(spfx_project *project, const cok_result *result);
// The same for one reference, as "@id:part" with or without a hint. Any other text is ignored.
void cok_learn_reference(spfx_project *project, const char *text);
// The asset that cooks an ID: itself, or the one it is a part of. Zero if it is no file's and nobody has said
// yet whose part it is.
spfx_id cok_owner_of(const spfx_project *project, spfx_id id);
// Delivers finished cooks until *running, which their done functions count down, is zero.
void cok_wait(spfx_project *project, const int *running);
// Cooks every asset that an importer takes and reports what is wrong. False if one failed. The counts may be
// NULL.
bool cok_cook_all(spfx_project *project, const spfx_cook_target *target, size_t *cooked, size_t *failed);

// ---- The live source (source.c) ----

typedef struct cok_asset cok_asset;

struct cok_state {
  spfx_project *project;
  atomic_bool stop; // Cooks end early: nobody will use them.
  BAS_ARRAY(const spfx_importer *) importers;
  cok_view *view; // Of the newest revision, or NULL.
  uint64_t view_revision;
  bas_map owners; // Part ID to the ID of the asset that cooks it.
  bool trimmed;

  spfx_asset_source source;
  BAS_ARRAY(cok_asset *) assets; // Everything the source was asked for.
  bas_map by_id;                 // Asset ID to cok_asset *.
  BAS_ARRAY(cok_asset *) queue;  // Documents waiting for the next update.
  BAS_ARRAY(spfx_id) changed;    // To be named by the source, from changed_first on.
  bas_map in_changed;
  int changed_first;
  bool searching; // For the file whose part someone wants: some that may have parts aren't cooked yet.
};

cok_state *cok_create(spfx_project *project);
void cok_stop(cok_state *cook);    // Before the jobs end.
void cok_destroy(cok_state *cook); // After that.
void cok_update(cok_state *cook);
// A file or document may have changed: what was made from it is made again.
void cok_touch(cok_state *cook, spfx_id file);
// Files came, went or were renamed: what looked for a path is made again.
void cok_files_changed(cok_state *cook);

#endif
