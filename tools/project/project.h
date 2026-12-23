// The private side of an open project: which files it has, what they are called and what is known of them.
//
// scan.c finds files, identity.c says what they are, damage.c which can't be read, repair.c which were copied
// or moved, index.c what they were last time, outside.c takes in what other programs did, save.c and
// manifest.c write. Everything here belongs to the thread that opened the project.
#ifndef PRJ_PROJECT_H
#define PRJ_PROJECT_H

#include "os/os.h"
#include "platform/jobs.h"
#include "tools.h"

#include <spfx/tools/project.h>

#define PRJ_FILE           "project.toml"
#define PRJ_SIDECAR_SUFFIX ".meta.toml"
#define PRJ_BACKUP_FOLDER  ".spfx/backup"

#define PRJ_USER_NAME 80 // Room for the path of a project's own file in the user folder.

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

#define PRJ_CONTENT_HASH 16

// What the bytes of a file were at some time, to find it again under another name.
typedef struct prj_content {
  bool known;
  uint64_t size;
  uint8_t hash[PRJ_CONTENT_HASH]; // The start of its SHA-256.
} prj_content;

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
  prj_stamp left;      // What `main` was before the file went.
  prj_content content; // When it was last read whole.
  prj_content noted;   // As its sidecar says.

  // Repairs that wait for the next save (repair.c).
  spfx_id copy_of;         // The ID that stands in it, if another file holds that one.
  const char *settings_at; // Its sidecar, left behind when it was moved. Lives as long as the project.

  // The text that holds the ID: the file itself, or the sidecar. Known once it was loaded into the store.
  bool known;
  tls_sha256 hash;             // Of the text the open document is based on; zero if there was no file.
  tls_sha256 refused;          // Of the last text on disk that could not be taken in, so it is reported once.
  tls_sha256 faulty;           // Of the text on disk if it can't be read, which was then reported. Else zero.
  bool suspect;                // The last look at it found mistakes that may not have been reported yet.
  bool stranger_said;          // Someone wanted it although it isn't ours, and was told so.
  bool conflicted;             // The text on disk holds values that the next save overwrites.
  bool unborn;                 // Its document was made here and never written: it goes if the document does.
  prj_problem said_problem;    // The problem last reported, so that check counts it without repeating it.
  bool copy_said;              // The same of its being a copy.
  struct prj_checked *checked; // What the last check learned of it (check.c). NULL if nothing.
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

typedef struct prj_index_entry {
  char *path;
  spfx_id id;
  prj_content content;
} prj_index_entry;
typedef struct prj_index {
  spfx_id project;
  BAS_ARRAY(prj_index_entry) items; // Sorted by path, each once.
} prj_index;

struct spfx_project {
  spfx_allocator allocator;
  spfx_diag_sink outer_diag;
  spfx_diag_sink diag; // Counts errors and passes everything on.
  size_t errors;
  // Above zero while a named command runs. Whoever runs one has heard what the project said since the last
  // one ended, so its check counts that without saying it again.
  int in_command;
  prj_reading reading;
  bool scanned;          // The files there were at the start are known.
  prj_index index;       // Of the last time, until then.
  tls_sha256 index_hash; // Of the index as it is on disk.
  tls_os os;
  char *root, *user_dir;   // user_dir is NULL if there is none.
  uint64_t device, number; // Of the folder that was opened. Another one may stand at `root` by now.
  bool read_only;
  spfx_id id; // Of project.toml.
  spfx_store *store;
  // Unsaved edits are written to the user folder on close (draft.c).
  bool keeping;
  spfx_id focus;                 // Kept with them.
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
  // What the next save removes: temporary files older than a day, and sidecars whose files were moved.
  BAS_ARRAY(const char *) strays;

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

// Whether the folder that was opened is still where it was. If not, nothing may be written there: making the
// folder anew would leave a stranger in its place, and another one there is somebody else's.
bool prj_in_place(const spfx_project *project);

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
// The store has let go of a document. Worlds that show it are filled again at the first `changed` at which it
// can be read.
void prj_link_dropped(spfx_project *project, spfx_id doc);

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
bool prj_stamp_equal(const prj_stamp *a, const prj_stamp *b);

typedef BAS_ARRAY(spfx_id) prj_ids;
// The IDs that are the keys of a map, from the lowest up: the map's own order differs from run to run. Free
// with BAS_ARRAY_FREE and the same allocator.
prj_ids prj_sorted_ids(spfx_allocator a, const bas_map *map);
// Says why a file is no asset. Nothing for a fine one.
void prj_report_problem(spfx_project *project, prj_file *file);

// ---- Identity (identity.c) ----

typedef struct prj_identity {
  const char *type;    // NULL: the text is no project file, or a damaged one that doesn't show its type.
  spfx_id id;          // Zero if none is written.
  bool damaged;        // It is one of ours and has a mistake. Type and ID may be known all the same.
  prj_content content; // What a sidecar says of the file beside it.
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
// The ID of a project with this in its project.toml, also if none is written there. False if it is no
// project.
bool prj_project_id(const prj_identity *found, spfx_id *out);
// The ID of a file that has none written.
spfx_id prj_derived_id(const spfx_project *project, const char *path);
// The text with the file's ID written into it, in place of any other, and for a sidecar the size and hash of
// the file beside it (source may be NULL). Appended to out. False if the text is damaged.
typedef struct prj_source_facts {
  uint64_t size;
  tls_sha256 hash;
} prj_source_facts;
bool prj_write_identity(spfx_project *project, const prj_file *file, const void *text, size_t size,
                        const prj_source_facts *source, tls_os_data *out);

// Every "@id..." and "#id..." that is a whole string inside TOML text.
void prj_each_reference(const char *text, size_t size,
                        void (*fn)(void *user, const spfx_ref *ref, const char *hint), void *user);

// ---- Check (check.c) ----

// Ends a named command: the next one says again what it finds, though it was said before.
void prj_command_over(spfx_project *project);
// Forgets what the last checks learned of a file, or of all, so that the next one reads them again.
void prj_check_forget(spfx_project *project, prj_file *file);
void prj_check_forget_all(spfx_project *project);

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

// ---- Copied and moved files (repair.c) ----

// Whether another file's ID still stands in this one.
bool prj_is_copy(const prj_file *file);
// The path of the sidecar if it still lies where the file was before, else NULL.
const char *prj_left_sidecar(const prj_file *file);
// Makes file->content what the file holds now, reading it if need be. False if it can't be read.
bool prj_content_read(spfx_project *project, prj_file *file);

// Gives files that came without an ID the one of a file that is gone, if they are the same.
void prj_follow_moves(spfx_project *project);
// Which of two files with one ID is the original. The votes of references are counted when first needed.
typedef struct prj_claims {
  bool counted;
  bas_map votes;
} prj_claims;
void prj_claims_init(prj_claims *claims, spfx_allocator a);
void prj_claims_free(prj_claims *claims);
bool prj_claims_more(spfx_project *project, prj_claims *claims, const prj_file *a, const prj_file *b);
// The file's ID belongs to another one. It gets a new one or, if that can't be, is no asset; both are
// reported.
void prj_lose_claim(spfx_project *project, prj_file *file);
// Copies whose original is gone take its ID, unless something unsaved refers to their own.
void prj_return_ids(spfx_project *project);
// Opens the documents of repaired files, from which the next save writes them. Ends every sync, since what
// other programs did may have closed them.
void prj_hold_repairs(spfx_project *project);
void prj_report_copy(spfx_project *project, prj_file *file, spfx_severity severity);
// Whether a settings file belongs to a file that is there now, as far as the project knows.
bool prj_owned_sidecar(const spfx_project *project, const char *sidecar);

// Puts the file's own ID into text from disk. False, with the text as it was, if it is damaged.
bool prj_own_text(spfx_project *project, const prj_file *file, tls_os_data *text);
// Reads the text of a file as its repairs make it. hash is that of the text the next save replaces.
tls_os_status prj_read_repaired(spfx_project *project, const prj_file *file, tls_os_data *out,
                                tls_sha256 *hash);

// ---- What was there last time (index.c) ----

void prj_index_encode(spfx_allocator a, const prj_index *index, tls_os_data *out);
// False if the bytes are not exactly one whole index. Fuzzed.
bool prj_index_decode(spfx_allocator a, const void *data, size_t size, prj_index *out);
void prj_index_free(spfx_allocator a, prj_index *index);
// Neither says anything if it fails. Nothing is written for a project that is only read, or without a change.
void prj_index_load(spfx_project *project);
void prj_index_write(spfx_project *project);
const prj_index_entry *prj_index_at(const prj_index *index, const char *path); // NULL if it has none.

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
// Makes the store let go of a file's document. False if it has unsaved changes.
bool prj_drop_document(spfx_project *project, prj_file *file);

// ---- Saving (save.c, manifest.c) ----

// Why a new document can't be saved at a normal path, or NULL. doc is the new one, zero before it is made.
// Whoever makes a document asks this first, and the save asks it again when it takes the document in.
const char *prj_new_path_fault(const spfx_project *project, const char *path, spfx_id doc);
// Gives documents made in the store a place among the files, and takes it from those that were taken back
// before they were ever written. False if one has a path that can't be used, with a diagnostic if report is
// set.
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

// ---- Unsaved edits across a close (draft*.c) ----

#define PRJ_DRAFT_LIMIT ((size_t)256 << 20) // Bytes of a list.

enum { PRJ_DRAFT_ROOT_MAX = 4096 }; // Bytes of a folder's path in one.

typedef struct prj_draft_item {
  spfx_id doc;
  bool based;      // It had been saved, as `base`.
  bool conflicted; // The text on disk holds values that the next save overwrites.
  bool told;       // A person has been told that it waits for its file, or that it can't be copied.
  bool older;      // There is a newer version of the document, so this one is only ever copied.
  char *type, *path;
  tls_os_data base, mine; // The text the edits were made to, and with them.
} prj_draft_item;
typedef BAS_ARRAY(prj_draft_item) prj_draft_items;
// Something that was said when it was too late to be read, for the next open.
typedef struct prj_draft_note {
  spfx_severity severity;   // No SPFX_NOTE.
  spfx_id doc;              // Zero if it is about none.
  char *path, *what, *hint; // The first and the last may be "".
} prj_draft_note;
typedef struct prj_draft {
  spfx_id project, focus;
  char *root;            // The absolute path of the folder it was written for. NULL if that isn't known.
  prj_draft_items items; // Of each document any number that are `older`, and at most one other.
  BAS_ARRAY(prj_draft_note) notes;
  // The numbers of lists that were dealt with: this one says everything about them, so they count for nothing
  // if they are still there. Only 1024 are written; any other is dealt with again.
  BAS_ARRAY(uint64_t) taken;
  // Not in the bytes.
  const char *older; // Why all its items are only to be copied, as in prj_set_aside. NULL if they aren't.
  bool lent;         // It is another folder's.
  char *dealt_in; // Another folder that had dealt with it and is away. Its edits are put back all the same.
} prj_draft;

// Told of each item that the list can't hold, with why: it ends a sentence that begins "Your unsaved changes
// to X". Notes it adds to the list are written too.
typedef void (*prj_draft_left)(void *user, const prj_draft_item *item, const char *why);
// Writes the list of everything it can hold and leaves out the rest, so that what is written always reads
// back.
void prj_draft_encode(spfx_allocator a, const prj_draft *draft, tls_os_data *out, prj_draft_left left,
                      void *user);
// False if the bytes are not exactly one whole list with usable paths and plain text. Fuzzed.
bool prj_draft_decode(spfx_allocator a, const void *data, size_t size, prj_draft *out);
void prj_draft_free(spfx_allocator a, prj_draft *draft);
void prj_draft_item_free(spfx_allocator a, prj_draft_item *item);
void prj_draft_items_free(spfx_allocator a, prj_draft_items *items);
// Adds what was said, cut to what a list can hold. Past 200 notes only that there were more.
void prj_draft_note_add(spfx_allocator a, prj_draft *draft, const spfx_diag *diag);
void prj_draft_notes_free(spfx_allocator a, prj_draft *draft);
// A copy with a NUL behind it.
tls_os_data prj_draft_copy(spfx_allocator a, const void *text, size_t size);

// Puts back what was kept at the last close and says what was said then, if no other window of the project
// has that in its care. Else every update tries again. Called once, at the open.
void prj_draft_restore(spfx_project *project);
// Notes that a document's edits are saved here, so that an older list has nothing newer to say of it. Called
// while the document still knows the text that the save replaces.
void prj_draft_saved(spfx_project *project, spfx_id doc);
typedef enum prj_keep_when {
  PRJ_KEEP_BEFORE_SAVE, // So that a crash on the way can't bring back anything older. Says nothing.
  // One of several files can't be replaced, and nothing but this holds what is unsaved in it. Says nothing.
  PRJ_KEEP_REFUSED,
  PRJ_KEEP_AFTER_SAVE,
  PRJ_KEEP_AT_CLOSE
} prj_keep_when;
// Keeps what is unsaved now. No edit is lost: what can't go where it belongs is copied into the backup folder
// or stays in a list, with a diagnostic that the next open repeats.
void prj_draft_keep(spfx_project *project, prj_keep_when when);

// ---- What a program remembers (settings.c) ----

// spfx_settings_read and spfx_settings_write with the system to use.
size_t prj_settings_read_on(const tls_os *os, const char *program, char *out, size_t capacity,
                            spfx_diag_sink diag);
bool prj_settings_write_on(const tls_os *os, const char *program, const char *text, spfx_diag_sink diag);

// The path of this project's own file in a folder of the user folder. False if there is no user folder.
bool prj_user_name(const spfx_project *project, const char *folder, const char *ending,
                   char out[PRJ_USER_NAME]);
// The same, but also false once the project's folder is gone: for files that say what is in that folder.
bool prj_user_file(const spfx_project *project, const char *folder, const char *ending,
                   char out[PRJ_USER_NAME]);
// Lists one of the folders in the user folder, without what is in folders below it.
tls_os_status prj_user_list(const spfx_project *project, const char *folder, tls_os_list *out);
// Removes what crashes have left in the user folder of files of this project that were being written.
void prj_user_sweep(const spfx_project *project);
// Whether an entry of a list of files is what a crash left of one. It is not if it is less than a day old:
// another program may be writing it.
bool prj_is_stray(const tls_os_entry *entry, int64_t now);

// The manifest of a save, in the user folder, and the lock that goes with it.
typedef struct prj_save_lock {
  tls_os_lock *lock;
  char name[PRJ_USER_NAME];
} prj_save_lock;
// Whether a save of this project was cut off, or is going on in another program.
bool prj_save_pending(spfx_project *project);
// Waits a moment for another program that is saving this project. False, with a diagnostic, if that doesn't
// end, there is no user folder or the project's own folder is gone.
bool prj_save_lock_take(spfx_project *project, prj_save_lock *lock);
void prj_save_lock_drop(spfx_project *project, prj_save_lock *lock);
// Finishes a save that was cut off after it was decided. True if nothing is left to do.
bool prj_recover(spfx_project *project, const prj_save_lock *lock);
// Hash of a file; zero if there is none. False, with a diagnostic, if it can't be read. text may be NULL.
bool prj_hash_file(spfx_project *project, const char *path, tls_sha256 *hash, tls_os_data *text);
void prj_sync_folder_of(spfx_project *project, const char *path);
// Puts text into the backup folder. False, with a diagnostic, if that fails.
bool prj_backup(spfx_project *project, const char *path, const void *text, size_t size);
#define PRJ_BACKUP_PATH (TLS_PATH_MAX + 128)
// The same without a word. target is where in the project it lies, or would have. NOT_FOUND if the project's
// folder is gone.
tls_os_status prj_backup_as(spfx_project *project, const char *path, const void *text, size_t size,
                            char target[PRJ_BACKUP_PATH]);

#endif
