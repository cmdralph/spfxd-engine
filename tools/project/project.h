// The private side of an open project: which files it has, what they are called and what is known of them.
//
// scan.c finds files, identity.c says what they are, damage.c which can't be read, outside.c takes in what
// other programs did, save.c and manifest.c write. Everything here belongs to the thread that opened the
// project.
#ifndef PRJ_PROJECT_H
#define PRJ_PROJECT_H

#include "os/os.h"
#include "platform/jobs.h"
#include "tools.h"

#include <spfx/tools/project.h>

#define PRJ_FILE           "project.toml"
#define PRJ_SIDECAR_SUFFIX ".meta.toml"
#define PRJ_BACKUP_FOLDER  ".spfx/backup"

#define PRJ_MAX_TEXT   ((size_t)64 << 20) // Bytes of a document or script.
#define PRJ_MAX_SOURCE ((size_t)1 << 30)  // Bytes of any other file.

enum {
  PRJ_QUIET_MS = 30,      // Without a new event before outside changes are looked at.
  PRJ_QUIET_MAX_MS = 500, // And at most this long, for a program that writes without a pause.
  PRJ_MAX_EVENTS = 4096,  // Kept for a program that never asks for them; the oldest go first.
};

// ---- Files ----

typedef enum prj_home { // Where a file's ID is written.
  PRJ_HOME_SIDECAR = 0, // name.ext.meta.toml: images, models, sounds and everything unknown.
  PRJ_HOME_DOCUMENT,    // Its `id` line.
  PRJ_HOME_SCRIPT       // Its first comment block.
} prj_home;

typedef enum prj_problem { // Why a file is no asset.
  PRJ_FINE = 0,
  PRJ_REPEATED_ID, // Another file has the same ID.
  PRJ_CASE_TWIN,   // Another file's name differs only in letter case.
  PRJ_LINK,
  PRJ_BAD_NAME,
  PRJ_UNREADABLE
} prj_problem;

// What tells, without reading it, that a file is still the one seen before.
typedef struct prj_stamp {
  bool there;
  uint64_t size, file;
  int64_t modified_ns;
} prj_stamp;

typedef enum prj_news { // What the sync that is running found out about a file.
  PRJ_NO_NEWS = 0,
  PRJ_FRESH,   // Not known before.
  PRJ_TOUCHED, // Its content may be different.
  PRJ_NAMED,   // The same, only because the system said so.
  PRJ_WENT
} prj_news;

typedef struct prj_file {
  char *path;       // Project-relative. Never that of a sidecar.
  const char *type; // Lives as long as the project.
  prj_home home;
  spfx_id id;
  bool id_written; // The ID stands in the file or its sidecar.
  bool id_wanted;  // It stood there and was lost, so the next save writes it again.
  prj_problem problem;
  prj_stamp main, sidecar;

  // The text that holds the ID: the file itself, or the sidecar. Known once it was loaded into the store.
  bool known;
  tls_sha256 hash;    // Of the text the open document is based on; zero if there was no file.
  tls_sha256 refused; // Of the last text on disk that could not be taken in, so it is reported once.
  tls_sha256 faulty;  // Of the text on disk if it can't be read, which was then reported. Else zero.
  bool suspect;       // The last look at it found mistakes that may not have been reported yet.
  bool stranger_said; // Someone wanted it although it isn't ours, and was told so.
  bool conflicted;    // The text on disk holds values that the next save overwrites.
  prj_news news;
  uint32_t sweep; // The last sync that covered it.
} prj_file;

// Something a part of the tools keeps on a project. Callbacks may be NULL.
typedef struct prj_attachment {
  const void *key; // Any address of its own.
  void *data;
  void (*updated)(spfx_project *project, void *data); // At the end of every update.
  // After edits and outside changes were taken in and before anything is cooked, if any came.
  void (*changed)(spfx_project *project, void *data);
  // Before the project is closed: imports are over, the store is still there. The last attached goes first.
  void (*closing)(spfx_project *project, void *data);
} prj_attachment;

// While the text of one file is read, its mistakes come out as at most one message (damage.c).
typedef struct prj_reading {
  bool on, known, only_errors, failed;
} prj_reading;

struct spfx_project {
  spfx_allocator allocator;
  spfx_diag_sink outer_diag;
  spfx_diag_sink diag; // Counts errors and passes everything on.
  size_t errors;
  prj_reading reading;
  bool scanned; // The files there were at the start are known.
  tls_os os;
  char *root, *user_dir; // user_dir is NULL if there is none.
  bool read_only;
  spfx_id id; // Of project.toml.
  spfx_store *store;
  const spfx_doc_schema *schema; // May be NULL.
  // Set if the schema is ours to destroy.
  void (*destroy_schema)(const spfx_doc_schema *schema);
  plt_jobs *jobs;
  bas_arena names; // Of types.
  BAS_ARRAY(const char *) types;

  BAS_ARRAY(prj_file *) files; // Sorted by path, then by ID; includes those that are gone but remembered.
  bas_map by_id;               // To prj_file *. Only files without a problem.
  uint64_t revision;           // Rises when files come, go or are renamed, or a document is edited.
  uint32_t sweep;
  size_t documents; // Open ones when the store was last searched for new ones.
  bas_arena stray_names;
  BAS_ARRAY(const char *) strays; // Temporary files left behind more than a day ago.

  // Outside changes.
  tls_watch *watch;
  tls_path_set hints; // Seen but not looked at yet.
  bool hinted;
  uint64_t first_hint_ns, last_hint_ns;
  // Edits made to the store that nobody was told about yet.
  uint32_t listener;
  bas_map edited;  // Document ID to itself.
  bool edits_over; // The step they belong to has ended.
  // What changed since the parts of the tools and the cook pipeline were last told.
  bas_map touched;    // File ID to itself: its content.
  bool files_changed; // Files came, went or were renamed.

  BAS_ARRAY(spfx_project_event) events;
  int events_first;
  BAS_ARRAY(prj_attachment) attachments;
  struct cok_state *cook; // import/cook.h
};

// ---- Opening (project.c) ----

// Opens a project that has no importers yet.
spfx_project *prj_open(const spfx_project_desc *desc);
// The same on another file layer, copied.
spfx_project *prj_open_on(const spfx_project_desc *desc, const tls_os *os);
// Hands over the schema given to prj_open, to be destroyed once the store is gone.
void prj_own_schema(spfx_project *project, const spfx_doc_schema *schema,
                    void (*destroy)(const spfx_doc_schema *schema));
bool prj_create_on(const char *root, const char *name, spfx_diag_sink diag, const tls_os *os);

// Where the project's messages go. Errors sent there count for spfx_project_check.
spfx_diag_sink prj_diag(const spfx_project *project);

// Copied. Gives a part of the tools a place on the project for its data and a call at each update and before
// closing.
void prj_attach(spfx_project *project, const prj_attachment *attachment);
void *prj_attached(const spfx_project *project, const void *key); // NULL if there is none.

void prj_event(spfx_project *project, spfx_project_event_type type, spfx_id asset);

// Loads an asset's document into the store unless it is there: for images, models and sounds the one of its
// sidecar, which need not exist yet. False, with a diagnostic, if there is none or it can't be read. One that
// is damaged loads, and its state says so, unless not even its type can be read.
bool prj_load(spfx_project *project, spfx_id asset);
// The current text of a file's document, unsaved edits included: from the store, else from disk. Free with
// tls_os_data_free and the project's allocator. NOT_FOUND also if the store must not write it.
tls_os_status prj_read_text(spfx_project *project, const prj_file *file, tls_os_data *out);

// ---- Live worlds (link.c) ----

// A script or sheet may declare other fields than before. Worlds that use it take them in at the next
// `changed`.
void prj_link_redeclare(spfx_project *project, spfx_id script);

// ---- Files (scan.c) ----

prj_file *prj_file_of(const spfx_project *project, spfx_id id); // NULL if unknown.
// The one that exists at a normal path, else one remembered there, else NULL.
prj_file *prj_file_at(const spfx_project *project, const char *path);
// Whether no file carries the ID any more.
bool prj_file_missing(const prj_file *file);
// Where the document of a file lives: its own path or that of its sidecar.
const char *prj_text_path(const prj_file *file, char out[TLS_PATH_BUFFER]);
prj_stamp *prj_text_stamp(prj_file *file);

// Looks at everything at and below the given paths ("" for all) again and takes in what is different.
void prj_sync(spfx_project *project, const char *const *paths, int count);
// Adds a file that this program is about to create.
prj_file *prj_file_add(spfx_project *project, const char *path, const char *type, prj_home home, spfx_id id);
void prj_file_free(spfx_project *project, prj_file *file);
void prj_stamp_of(prj_stamp *stamp, tls_os_status status, const tls_os_info *info);
// Says why a file is no asset. Nothing for a fine one.
void prj_report_problem(spfx_project *project, const prj_file *file);

// ---- Identity (identity.c) ----

typedef struct prj_identity {
  const char *type; // NULL: the text is no project file, or a damaged one that doesn't show its type.
  spfx_id id;       // Zero if none is written.
  bool damaged;     // It is one of ours and has a mistake. Type and ID may be known all the same.
} prj_identity;

// Paths no project file lies at: hidden ones, exports and our own temporary files.
bool prj_ignored(const char *path);
bool prj_is_sidecar(const char *path);
prj_home prj_home_of(const char *path);
const char *prj_type_of(const char *path); // From the ending. "file" if nothing better is known.
const char *prj_keep_type(spfx_project *project, const char *type);
// Reads type and ID from the text of a document, script or sidecar. Mistakes further down in a document whose
// beginning is fine are not looked for.
prj_identity prj_identify(spfx_project *project, const char *path, const void *text, size_t size);
// The ID of a file that has none written.
spfx_id prj_derived_id(const spfx_project *project, const char *path);
// The text with its ID written into it, and for a sidecar the size and hash of the file beside it (source may
// be NULL). Appended to out. False if the text is damaged.
typedef struct prj_source_facts {
  uint64_t size;
  tls_sha256 hash;
} prj_source_facts;
bool prj_write_identity(spfx_project *project, const prj_file *file, const void *text, size_t size,
                        const prj_source_facts *source, tls_os_data *out);

// Every "@id..." and "#id..." that is a whole string inside TOML text.
void prj_each_reference(const char *text, size_t size,
                        void (*fn)(void *user, const spfx_ref *ref, const char *hint), void *user);

// ---- Damaged files (damage.c) ----

// Whether the text on disk can't be read. That has been reported.
bool prj_damaged(const prj_file *file);
// Whether something can be made of the file: it isn't damaged, or its last good version is open.
bool prj_usable(const spfx_project *project, const prj_file *file);
// Looks through the text on disk. True if it is damaged, which is reported once for each content.
bool prj_examine(spfx_project *project, prj_file *file, const void *text, size_t size);
// Whether it is a TOML file without our "spfx" line. Those are another program's and nobody looks into them.
bool prj_stranger(const prj_file *file);
// For when one is used as an asset all the same. Says so once until the file changes.
void prj_report_stranger(spfx_project *project, prj_file *file);
// Between these the project's sink lets only the first error through, and nothing if this text was reported
// before. end returns whether there was an error, and notes it on the file.
void prj_reading_begin(spfx_project *project, const prj_file *file, const tls_sha256 *hash, bool only_errors);
bool prj_reading_end(spfx_project *project, prj_file *file, const tls_sha256 *hash);
bool prj_reading_passes(prj_reading *reading, spfx_severity severity);

// ---- Outside changes (outside.c) ----

void prj_outside_start(spfx_project *project);
void prj_outside_stop(spfx_project *project);
void prj_outside_update(spfx_project *project);
// Hears every edit. user is the project.
void prj_edit_listener(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin);
// Passes on everything that changed since the last time. Called wherever a cook may start.
void prj_flush_changes(spfx_project *project);

typedef enum prj_take {
  PRJ_TAKE_SAME = 0, // Nothing new.
  PRJ_TAKE_DONE,
  PRJ_TAKE_CONFLICT, // Taken in, but both sides had changed the same thing.
  PRJ_TAKE_DAMAGED,  // The document stays as it was.
  PRJ_TAKE_LATER     // A step is open.
} prj_take;
// Takes text found on disk into an open document.
prj_take prj_take_in(spfx_project *project, prj_file *file, const void *text, size_t size);
// Tells the store that a document's file is gone.
void prj_take_removal(spfx_project *project, prj_file *file);

// ---- Saving (save.c, manifest.c) ----

// Gives documents made in the store a place among the files. False if one has a path that can't be used,
// with a diagnostic if report is set.
bool prj_adopt_documents(spfx_project *project, bool report);

typedef struct prj_manifest_item {
  char *path;
  tls_sha256 old_hash, new_hash;
} prj_manifest_item;
typedef struct prj_manifest {
  spfx_id project;
  BAS_ARRAY(prj_manifest_item) items;
} prj_manifest;

void prj_manifest_encode(spfx_allocator a, const prj_manifest *manifest, tls_os_data *out);
// False if the bytes are not exactly one whole manifest with usable paths. Fuzzed.
bool prj_manifest_decode(spfx_allocator a, const void *data, size_t size, prj_manifest *out);
void prj_manifest_free(spfx_allocator a, prj_manifest *manifest);

// The manifest of a save, in the user folder, and the lock that goes with it.
typedef struct prj_save_lock {
  tls_os_lock *lock;
  char name[64];
} prj_save_lock;
// Whether a save of this project was cut off, or is going on in another program.
bool prj_save_pending(spfx_project *project);
// Waits a moment for another program that is saving this project. False, with a diagnostic, if that doesn't
// end or there is no user folder.
bool prj_save_lock_take(spfx_project *project, prj_save_lock *lock);
void prj_save_lock_drop(spfx_project *project, prj_save_lock *lock);
// Finishes a save that was cut off after it was decided. True if nothing is left to do.
bool prj_recover(spfx_project *project, const prj_save_lock *lock);
// Hash of a file; zero if there is none. False, with a diagnostic, if it can't be read. text may be NULL.
bool prj_hash_file(spfx_project *project, const char *path, tls_sha256 *hash, tls_os_data *text);
void prj_sync_folder_of(spfx_project *project, const char *path);
// Puts text into the backup folder. False, with a diagnostic, if that fails.
bool prj_backup(spfx_project *project, const char *path, const void *text, size_t size);

#endif
