// A project folder: its files and their IDs, saving, importing, cooking, watching and live worlds.
//
// All calls belong to one thread. File calls block; only imports run on worker threads, and everything they
// finish is delivered by spfx_project_update on the owning thread. The tools never run on the web.
#ifndef SPFX_TOOLS_PROJECT_H
#define SPFX_TOOLS_PROJECT_H

#include <spfx/blob.h>
#include <spfx/tools/command.h>
#include <spfx/tools/document.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_world spfx_world; // spfx/world.h

typedef struct spfx_project_desc {
  const char *root;              // the folder holding project.toml
  spfx_allocator allocator;      // zero: the C heap
  spfx_diag_sink diag;           // zero: stderr
  const spfx_doc_schema *schema; // NULL: the engine's own schema
  const char *user_dir;          // cache, save manifests and unsaved edits; NULL: the per-user app folder
  int workers;                   // import threads; -1: chosen for this machine; 0: inside update
  bool read_only;                // writes nothing into the project
  bool watch;                    // follow changes made by other programs
  // Closing keeps unsaved edits in the user folder, and opening puts them back, still unsaved. For a program
  // that a person edits with; a tool that reads or builds leaves it off and sees what is saved.
  bool keep_unsaved;
} spfx_project_desc;

// Creates an empty project: project.toml, folders, .gitignore and .gitattributes. Fails if root holds one.
SPFX_API bool spfx_project_create(const char *root, const char *name, spfx_diag_sink diag);
// Scans and opens. NULL if root has no readable project.toml. Opening finishes a save that was cut off, which
// replaces files of the project. With keep_unsaved it also writes copies of edits that can't be put back.
// Only with read_only nothing in the project is written.
SPFX_API spfx_project *spfx_project_open(const spfx_project_desc *desc);
// Stops work and frees everything. Unsaved edits are lost, unless the project was opened with keep_unsaved:
// then the next such open has them, also if the folder was moved meanwhile. Of several windows of one project
// only one keeps them; what is unsaved in another goes to .spfx/backup, unless that one was closed before.
// The same happens to what can't be written or later not be put back, or it stays in the user folder. The
// diagnostics say so, and the next open repeats what they said while closing. NULL is ignored.
SPFX_API void spfx_project_close(spfx_project *project);
// Whether this is the window that keeps the unsaved edits of its project. False without keep_unsaved and
// while another one does, which a warning says. It may become true at any update.
SPFX_API bool spfx_project_keeps_unsaved(const spfx_project *project);
// Names the document being worked on. It is kept with the unsaved edits, so that a program can return to it.
SPFX_API void spfx_project_set_focus(spfx_project *project, spfx_id doc);
// The one named, or else the one kept with the edits that opening put back. Zero if there is none.
SPFX_API spfx_id spfx_project_focus(const spfx_project *project);
// Takes in outside changes and finished imports. Call once per frame.
SPFX_API void spfx_project_update(spfx_project *project);
// The store holding every loaded document and the one history.
SPFX_API spfx_store *spfx_project_store(spfx_project *project);
// False when opened read-only.
SPFX_API bool spfx_project_writable(const spfx_project *project);

typedef enum spfx_project_event_type {
  SPFX_PROJECT_NONE = 0,
  SPFX_PROJECT_RELOADED,   // changed on disk and taken in
  SPFX_PROJECT_CONFLICT,   // disk and unsaved edits changed the same thing
  SPFX_PROJECT_DAMAGED,    // the new text does not parse; the last good version stays
  SPFX_PROJECT_MOVED,      // found again at a new path
  SPFX_PROJECT_REMOVED,    // the file is gone
  SPFX_PROJECT_COOKED,     // a new blob is ready
  SPFX_PROJECT_COOK_FAILED // the previous blob stays
} spfx_project_event_type;

typedef struct spfx_project_event {
  spfx_project_event_type type;
  spfx_id asset;
} spfx_project_event;

// False when the queue is empty.
SPFX_API bool spfx_project_next_event(spfx_project *project, spfx_project_event *out);

// ---- Files and assets ----

typedef struct spfx_asset_info {
  spfx_id id;
  const char *path; // project-relative with forward slashes; valid until the next update
  const char *type; // "scene", "image", "model", "script", ...
  bool missing;     // referenced or remembered, but no file carries the ID
} spfx_asset_info;

// False for an unknown ID.
SPFX_API bool spfx_project_asset(const spfx_project *project, spfx_id id, spfx_asset_info *out);
// Writes up to capacity IDs in path order and returns how many assets there are.
SPFX_API size_t spfx_project_assets(const spfx_project *project, spfx_id *out, size_t capacity);

// One of the things inside a file. A model file, for example, holds shapes, materials and pictures, and a
// component can use any one of them. Each has an ID of its own, made from the file's ID and its name.
typedef struct spfx_asset_part {
  spfx_id id;          // what a component holds
  const char *name;    // "mesh/well"; "" for the file as a whole; valid until the next spfx_project_update
  spfx_blob_type type; // what it is: a shape, a picture, ...
} spfx_asset_part;

// Lists what is inside a file, the file as a whole included, in the file's own order. Writes up to capacity
// and returns how many there are.
//
// The engine has to read a file before it knows. If it hasn't yet, this starts reading in the background and
// returns 0; SPFX_PROJECT_COOKED names the file once there is an answer, and SPFX_PROJECT_COOK_FAILED if it
// can't be read. A file that changes is read again by itself, with the same events. If that fails, the list
// stays as it was. 0 also for an ID that is no file's, and for a file of a kind the engine can't use.
//
// Whatever a file holds, the names are safe to use: fewer than 64 letters, digits and "_./-", ending in a
// NUL.
SPFX_API size_t spfx_project_parts(spfx_project *project, spfx_id file, spfx_asset_part *out,
                                   size_t capacity);
// The file an ID belongs to: the file's own ID gives itself, and the ID of something inside a file gives that
// file, even if it is no longer in there. Zero for an ID nobody has named yet: a thing inside a file is known
// only once that file, or a scene that uses the thing, has been read. A scene may name a file the project
// doesn't have, so ask spfx_project_asset about the answer.
SPFX_API spfx_id spfx_project_file_of(const spfx_project *project, spfx_id id);

// The asset at a path, loading it into the store if it is a document. Zero if there is none.
SPFX_API spfx_id spfx_project_find(spfx_project *project, const char *path);

// Saves every unsaved document: after a crash all of them are new or none is. A file another program changed
// is taken in first. False, with documents still unsaved, if anything could not be written.
SPFX_API bool spfx_project_save(spfx_project *project);
// Whether a document has unsaved edits and a file to go back to.
SPFX_API bool spfx_project_can_revert(const spfx_project *project, spfx_id doc);
// Makes a document what its file says now, as one step of this name that can be undone; it then counts as
// saved. Changes another program made are taken in first. False, with the edits as they were and the reason
// reported, if the file can't be read; also false if there is nothing to revert or a step is open.
SPFX_API bool spfx_project_revert(spfx_project *project, spfx_id doc, const char *label);
// Reports damaged files, missing references and repeated IDs. Returns the number of errors. Export runs it
// first. What was reported since the last command began is counted but not reported again.
SPFX_API size_t spfx_project_check(spfx_project *project);

// ---- Import and cook ----

typedef struct spfx_import spfx_import; // what one cook may read and produce

// Turns one source into blobs. Registered by the module that owns the format.
typedef struct spfx_importer {
  const char *name;
  uint32_t version;          // part of the cache key: raise it when the output changes
  const char *extensions;    // "png,jpg"; NULL when document_type is set
  const char *document_type; // non-NULL: cooks documents of this type, on the owning thread
  // Without document_type this runs on a worker and may use only the calls below.
  bool (*cook)(spfx_import *io, void *user);
  void *user;
} spfx_importer;

// The pointer is kept. False if the name or an extension is taken.
SPFX_API bool spfx_project_add_importer(spfx_project *project, const spfx_importer *importer);
// Project-relative path of the source, and its ID. The result depends on both once asked for, so a renamed
// or copied file is cooked again.
SPFX_API const char *spfx_import_path(const spfx_import *io);
SPFX_API spfx_id spfx_import_asset(const spfx_import *io);
// True if names and development details should be left out.
SPFX_API bool spfx_import_release(const spfx_import *io);
// The source file's bytes; NULL for a document importer.
SPFX_API const void *spfx_import_source(const spfx_import *io, size_t *size);
// The document being cooked; false for a file importer.
SPFX_API bool spfx_import_document(const spfx_import *io, const spfx_store **store, spfx_id *doc);
// A setting from the sidecar as value text; NULL if unset.
SPFX_API const char *spfx_import_setting(const spfx_import *io, const char *key);
// Reads another project file and records that the result depends on it. NULL if absent or outside.
SPFX_API const void *spfx_import_read(spfx_import *io, const char *path, size_t *size);
// The asset at a project path; zero if there is none. The result depends on the answer.
SPFX_API spfx_id spfx_import_find(spfx_import *io, const char *path);
// Records an asset the runtime must load with this one.
SPFX_API void spfx_import_needs(spfx_import *io, spfx_id asset);
// Emits a blob payload for the asset, or for a named part of it. False if memory runs out.
SPFX_API bool spfx_import_emit(spfx_import *io, const char *part, spfx_blob_type type, uint64_t layout,
                               const void *payload, size_t size);
// Reports a problem with the source and fails the cook.
SPFX_API void spfx_import_fail(spfx_import *io, const char *message, const char *hint);
// Reports with a line and column. An SPFX_ERROR fails the cook; warnings and notes don't, and are reported
// again when the result comes from the cache.
SPFX_API void spfx_import_report(spfx_import *io, const spfx_diag *diag);

// Loads assets from the project for a running app, cooking as needed. Its `changed` also runs update, so a
// C program gets hot reload without calling it. Valid until the project closes.
SPFX_API const spfx_asset_source *spfx_project_source(spfx_project *project);

typedef struct spfx_cook_target {
  uint32_t platform; // zero: this machine
  bool release;      // strip names and development data
} spfx_cook_target;

// Cooks everything reachable from the start scene and always-export assets into one pack. The same inputs
// give the same bytes. Writes nothing if check or a cook fails.
SPFX_API bool spfx_project_pack(spfx_project *project, const spfx_cook_target *target, const char *out_path);

// ---- What a program remembers ----

// One small text file for each program in the person's own folder, outside every project. `program` is its
// name: fewer than 64 letters, digits, '-' and '_'; anything else is refused.

// Copies the text, cut to capacity - 1 bytes and ending in a NUL, and returns its whole length. 0 if nothing
// was kept yet, which is no error, and 0, reported, if it can't be read or is larger than 64 KB.
SPFX_API size_t spfx_settings_read(const char *program, char *out, size_t capacity, spfx_diag_sink diag);
// Replaces the text as a whole, so that a crash leaves the old one or the new one. False, reported, if the
// text is larger than 64 KB or can't be written; the old one then stays.
SPFX_API bool spfx_settings_write(const char *program, const char *text, spfx_diag_sink diag);

// ---- Live worlds ----

// Fills world from a scene and keeps applying every document edit to it: previews, undo and outside
// changes included.
SPFX_API bool spfx_project_link(spfx_project *project, spfx_id scene, spfx_world *world);
// Stops following; the world is left as it is.
SPFX_API void spfx_project_unlink(spfx_project *project, spfx_world *world);

#ifdef __cplusplus
}
#endif
#endif
