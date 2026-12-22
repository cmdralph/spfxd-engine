// What the tools need from the operating system: files inside a folder, atomic replacement, listing, locks,
// watching, the per-user folder, random numbers and a clock.
//
// Every file call takes a root folder and a path below it. The root is the caller's own choice: absolute or
// relative to the working folder, and links on the way to it are followed. The path is UTF-8 with forward
// slashes, must pass the path rules below, and is never followed through a symbolic link or junction.
#ifndef TLS_OS_H
#define TLS_OS_H

#include "base/base.h"

enum {
  TLS_PATH_MAX = 1024,        // bytes in a project-relative path, without the NUL
  TLS_WATCH_MAX_PATHS = 4096, // changed paths a watcher holds before it asks for a rescan instead
};

// What write_file's caller adds to a target's name for the temporary file beside it. File calls accept a path
// that is this much over TLS_PATH_MAX, so any project path has a temporary name. A file written under such a
// name gets the permissions of the file it is named after.
#define TLS_TEMP_SUFFIX ".spfx-tmp"

typedef enum tls_os_status {
  TLS_OS_OK = 0,
  TLS_OS_NOT_FOUND,  // there is no file or folder there
  TLS_OS_BAD_PATH,   // the path rules or the system refuse the name
  TLS_OS_LINK,       // a symbolic link or junction is in the way
  TLS_OS_WRONG_KIND, // a folder where a file is needed, or the reverse
  TLS_OS_EXISTS,
  TLS_OS_NOT_EMPTY, // a folder that still holds something
  TLS_OS_DENIED,    // no permission, or read-only
  TLS_OS_BUSY,      // locked, or another program has it open
  TLS_OS_FULL,      // the disk or a system limit is full
  TLS_OS_TOO_BIG,   // over the size, depth or count limit the caller gave
  TLS_OS_FAILED,    // anything else
} tls_os_status;

// A plain-English phrase for a status, such as "another program is using it", to build messages from.
const char *tls_os_explain(tls_os_status status);

// ---- Path rules ----

// Writes path to out in its one normal form, with "." parts, repeated slashes and a final slash removed.
// Returns NULL, or a phrase saying why the path is refused (out is then empty): absolute paths, drives, "..",
// backslashes, control characters, NUL, the characters Windows forbids, names ending in a dot or space,
// Windows device names, broken UTF-8, more than TLS_PATH_MAX bytes and paths that name nothing.
const char *tls_path_normalise(spfx_str path, char out[TLS_PATH_MAX + 1]);

// Orders two paths ignoring letter case: 0 means they would be one file on macOS or Windows. Folds the Latin,
// Greek, Cyrillic, Armenian and full-width letters, but not the rare Latin ones from U+2C60 and U+A720 on;
// other characters must match exactly. That includes a
// composed letter and the same letter as a base and a combining mark, which macOS treats as one name.
int tls_path_compare_folded(const char *a, const char *b);

// ---- Files ----

typedef struct tls_os_data {
  uint8_t *bytes; // size bytes followed by a NUL
  size_t size;
} tls_os_data;

// Frees what read_file returned, with the allocator given to it. A zeroed struct is ignored.
void tls_os_data_free(spfx_allocator a, tls_os_data *data);

typedef enum tls_os_kind { TLS_KIND_FILE = 1, TLS_KIND_FOLDER, TLS_KIND_LINK, TLS_KIND_OTHER } tls_os_kind;

typedef struct tls_os_info {
  tls_os_kind kind;
  uint64_t size;         // bytes in a file; zero for anything else
  int64_t modified_ns;   // since 1970-01-01 UTC
  uint64_t device, file; // together name the file itself: a rename keeps them
  bool read_only;        // a file that may not be written: rename_file refuses to replace it
} tls_os_info;

typedef struct tls_os_entry {
  const char *path; // below the root, not below the listed folder
  tls_os_info info;
  bool usable; // false: the path rules refuse the name, so no other call accepts it
} tls_os_entry;

typedef struct tls_os_list_desc {
  int max_depth; // levels below the listed folder; zero: 64
  int max_count; // entries; zero: 100,000
  // Asked before going into a folder, with its path below the root. NULL goes into every folder.
  bool (*enter)(void *user, const char *path);
  void *user;
} tls_os_list_desc;

typedef struct tls_os_list {
  tls_os_entry *items; // sorted by the bytes of their paths, so a folder comes before what it holds
  int count, capacity;
  bas_arena names;
  char failed[TLS_PATH_MAX + 1]; // when listing fails: the folder it failed in, "" for the root
} tls_os_list;

// Frees what list returned. A zeroed struct is ignored.
void tls_os_list_free(tls_os_list *list);

typedef struct tls_os_lock tls_os_lock;

// The system's calls as a table, so a test can wrap one and make it fail or stop part way. Every function
// takes `user` first. The system's own table has no state and may be used from any thread.
typedef struct tls_os {
  // Reads a whole file. TOO_BIG if it holds more than max_size bytes. out is zeroed on failure.
  tls_os_status (*read_file)(void *user, const char *root, const char *path, size_t max_size,
                             spfx_allocator a, tls_os_data *out);
  // Describes what is at a path ("" for the root). A link there is reported as TLS_KIND_LINK with status
  // OK; a link earlier in the path gives status TLS_OS_LINK.
  tls_os_status (*info)(void *user, const char *root, const char *path, tls_os_info *out);
  // Lists everything below a folder ("" for the root). Links are reported and not followed. desc may be NULL.
  // On failure out holds no entries, only `failed`. TOO_BIG past either limit.
  tls_os_status (*list)(void *user, const char *root, const char *path, const tls_os_list_desc *desc,
                        spfx_allocator a, tls_os_list *out);
  // Creates a folder and any missing parents, the root included. OK if it is already there.
  tls_os_status (*make_folders)(void *user, const char *root, const char *path);
  // Creates the file anew with these bytes and has them on disk, ahead of anything written later, before
  // returning OK. An existing file is removed first; a link or folder there is refused. The parent folder
  // must exist. On failure no partial file is left.
  tls_os_status (*write_file)(void *user, const char *root, const char *path, const void *data, size_t size);
  // Moves `from` over `to` in one step: `to` is always the old file or the new one. A file that is replaced
  // hands its permissions on; a read-only one is left alone and gives DENIED. Retries briefly while another
  // program holds a file open (Windows).
  tls_os_status (*rename_file)(void *user, const char *root, const char *from, const char *to);
  // Removes a file, a link itself or an empty folder.
  tls_os_status (*remove_path)(void *user, const char *root, const char *path);
  // Makes renames and removals in a folder durable. Does nothing but check the folder on Windows.
  tls_os_status (*sync_folder)(void *user, const char *root, const char *path);
  // Creates the file if missing and takes an exclusive lock on it without waiting: BUSY if anyone, this
  // process included, holds it. The system drops the lock when the process ends.
  tls_os_status (*lock)(void *user, const char *root, const char *path, tls_os_lock **out);
  // Releases a lock. The file stays. NULL is ignored.
  void (*unlock)(void *user, tls_os_lock *lock);
  // The folder for this user's engine data, with forward slashes; SPFX_USER_DIR replaces it when set. It may
  // not exist yet: make_folders(folder, "") creates it.
  tls_os_status (*user_folder)(void *user, char *out, size_t capacity);
  // 8 bytes from the system's secure random source.
  tls_os_status (*random_u64)(void *user, uint64_t *out);
  // Nanoseconds from an arbitrary start on a clock that never goes back.
  uint64_t (*clock_ns)(void *user);
  void *user;
} tls_os;

tls_os tls_os_system(void);

// Replaces a file atomically: writes a temporary file beside it under a name of its own that ends in
// TLS_TEMP_SUFFIX, renames it over path and syncs the folder, keeping the permissions of the file. On
// failure the old file is intact and the temporary one is removed, except when only the last sync failed: the
// new file is then in place.
tls_os_status tls_os_replace(const tls_os *os, const char *root, const char *path, const void *data,
                             size_t size);

// ---- Watching ----

typedef struct tls_watch tls_watch;

// Paths are hints, sorted and without repeats: look at what is there now. A path may name something that is
// gone, or a folder, meaning anything at or below it may have changed.
typedef struct tls_changes {
  bool rescan; // events were lost: look at everything again (paths is then empty)
  const char *const *paths;
  int count;
} tls_changes;

// Starts watching a folder and everything below it. *out is NULL on failure.
tls_os_status tls_watch_create(spfx_allocator a, const char *root, tls_watch **out);
// Never waits. True if anything changed since the last call. out stays valid until the next poll or destroy.
bool tls_watch_poll(tls_watch *watch, tls_changes *out);
// NULL is ignored.
void tls_watch_destroy(tls_watch *watch);

// ---- Shared by the system files ----

// Room for a path a file call accepts: a project path, possibly with the temporary suffix.
enum { TLS_PATH_BUFFER = TLS_PATH_MAX + sizeof(TLS_TEMP_SUFFIX) };

// The normal form of a path handed to a file call. "" stays "" when the call may act on the root itself.
bool tls_path_for_call(const char *path, bool root_allowed, char out[TLS_PATH_BUFFER]);

// Reads up to size bytes into buffer: the number read, 0 at the end, or -1 on an error.
typedef ptrdiff_t (*tls_os_read_fn)(void *user, void *buffer, size_t size);

// Collects a whole file of about size_hint bytes into out, following it if it grows. TOO_BIG past max_size.
tls_os_status tls_os_collect(tls_os_read_fn read, void *user, uint64_t size_hint, size_t max_size,
                             spfx_allocator a, tls_os_data *out);

// Nanoseconds since 1970 from a file time, held at the ends of the range rather than overflowing: a file may
// carry any date.
int64_t tls_os_time_ns(int64_t seconds, int64_t nanoseconds);

// Adds an entry to a list being built, copying the path.
void tls_os_list_add(tls_os_list *list, const char *path, const tls_os_info *info, bool usable);
void tls_os_list_sort(tls_os_list *list);

// Changed paths being collected by a watcher.
typedef struct tls_path_set {
  bas_arena names;
  bas_map seen; // path hash to index
  BAS_ARRAY(const char *) paths;
  bool rescan;
} tls_path_set;

void tls_path_set_init(tls_path_set *set, spfx_allocator a);
void tls_path_set_free(tls_path_set *set);
// Ignores repeats and names the path rules refuse. Past TLS_WATCH_MAX_PATHS the set turns into a rescan.
void tls_path_set_add(tls_path_set *set, const char *path);
void tls_path_set_rescan(tls_path_set *set);
// Moves what pending holds into delivered, replacing what was there, and describes it in out.
bool tls_path_set_take(tls_path_set *pending, tls_path_set *delivered, tls_changes *out);

#ifdef _WIN32
// The absolute \\?\ form of root joined with a normal path below it, so long paths work. NULL if root is not
// UTF-8 or the system cannot resolve it. Free with free().
wchar_t *tls_win_path(const char *root, const char *below);
// UTF-16 to UTF-8. False if it does not fit or has unpaired surrogates (out then holds a lossy copy or "").
bool tls_win_utf8(const wchar_t *text, int length, char *out, int capacity);
#endif

#endif
