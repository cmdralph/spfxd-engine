// Opening and closing a project that keeps what isn't saved, for the tests of draft.c.
#ifndef PROJECT_DRAFT_FIXTURE_H
#define PROJECT_DRAFT_FIXTURE_H

#include "project/fixture.h"

#define ONE  "scenes/one.scene.toml"
#define HEAD "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n"

#define TWO      "scenes/two.scene.toml"
#define TWO_ID   "1fv4dk79q9g8"
#define OTHER_ID "1fv4dk79q9g9" // Of another project.
#define TWO_HEAD "spfx = \"scene 1\"\nid = \"" TWO_ID "\"\n"

// Every message and hint since the last opening, one on each line.
static char draft_heard[32768];

static inline void draft_hear(void *user, const spfx_diag *diag) {
  size_t used = strlen(draft_heard);
  snprintf(draft_heard + used, sizeof(draft_heard) - used, "%s %s\n", diag->message,
           diag->hint ? diag->hint : "");
  fixture_hear(user, diag);
}

static inline bool heard_words(const char *words) {
  return strstr(draft_heard, words) != NULL;
}

// Whether a folder was named by its full path, of which this is the end, with these words after it. The path
// is given with "/" and looked for as the system shows it.
static inline bool heard_folder(const char *end, const char *after) {
  char shown[256];
  snprintf(shown, sizeof(shown), "%s", end);
#ifdef _WIN32
  for (char *c = shown; *c; c++)
    if (*c == '/') *c = '\\';
#endif
  snprintf(shown + strlen(shown), sizeof(shown) - strlen(shown), "%s", after);
  return heard_words(shown);
}

static inline spfx_project *open_keeping(fixture *f) {
  spfx_project_desc desc = {.root = f->root,
                            .user_dir = f->user,
                            .diag = {draft_hear, f},
                            .read_only = f->read_only,
                            .keep_unsaved = true};
  f->said[0] = draft_heard[0] = 0;
  f->project = prj_open_on(&desc, &f->os);
  CHECK(f->project != NULL);
  return f->project;
}

static inline void set(fixture *f, const char *key, int value) {
  spfx_id scene = spfx_project_find(f->project, ONE);
  CHECK(spfx_doc_set_int(spfx_project_store(f->project), (spfx_at){.doc = scene}, key, value));
}

static inline int64_t value_of(fixture *f, const char *key) {
  spfx_id scene = spfx_project_find(f->project, ONE);
  int64_t value = -1;
  spfx_doc_get_int(spfx_project_store(f->project), (spfx_at){.doc = scene}, key, &value);
  return value;
}

static inline bool dirty(fixture *f) {
  return spfx_store_dirty(spfx_project_store(f->project), spfx_project_find(f->project, ONE));
}

// The same by ID, for a document whose file may be gone. If it isn't, the document is opened.
static inline int64_t value_in(fixture *f, const char *id, const char *key) {
  int64_t value = -1;
  if (prj_file_of(f->project, id_of(id))) prj_load(f->project, id_of(id));
  spfx_doc_get_int(spfx_project_store(f->project), (spfx_at){.doc = id_of(id)}, key, &value);
  return value;
}

static inline void set_in(fixture *f, const char *id, const char *key, int value) {
  CHECK(prj_load(f->project, id_of(id)));
  CHECK(spfx_doc_set_int(spfx_project_store(f->project), (spfx_at){.doc = id_of(id)}, key, value));
}

static inline bool dirty_in(fixture *f, const char *id) {
  return spfx_store_dirty(spfx_project_store(f->project), id_of(id));
}

static inline void open_and_close(fixture *f) {
  open_keeping(f);
  fixture_close(f);
}

// The files of a folder below `root`, and in `found` whether one of them holds `words`.
static inline int files_in(const char *root, const char *folder, const char *words, bool *found) {
  tls_os os = tls_os_system();
  tls_os_list list;
  int count = 0;
  if (found) *found = false;
  if (os.list(os.user, root, folder, NULL, (spfx_allocator){0}, &list) != TLS_OS_OK) return 0;
  for (int i = 0; i < list.count; i++) {
    char path[TLS_PATH_BUFFER];
    snprintf(path, sizeof(path), "%s", list.items[i].path);
    tls_os_info info;
    if (os.info(os.user, root, path, &info) != TLS_OS_OK || info.kind != TLS_KIND_FILE) continue;
    if (strstr(list.items[i].path, ".lock")) continue;
    count++;
    if (words && strstr(text_in(root, path), words)) *found = true;
  }
  tls_os_list_free(&list);
  return count;
}

static inline int drafts(const fixture *f) {
  return files_in(f->user, "drafts", NULL, NULL);
}

// How many files of the user folder's lists have a path that ends in this.
static inline int lists_named(const fixture *f, const char *end) {
  tls_os os = tls_os_system();
  tls_os_list list;
  int count = 0;
  if (os.list(os.user, f->user, "drafts", NULL, (spfx_allocator){0}, &list) != TLS_OS_OK) return 0;
  for (int i = 0; i < list.count; i++) {
    size_t length = strlen(list.items[i].path), size = strlen(end);
    count += length >= size && !strcmp(list.items[i].path + length - size, end);
  }
  tls_os_list_free(&list);
  return count;
}

static inline bool backed_up(const fixture *f, const char *words) {
  bool found = false;
  files_in(f->root, ".spfx/backup", words, &found);
  return found;
}

// Copies a folder with everything in it, as another program would.
static inline void copy_folder(const char *from, const char *to) {
  tls_os os = tls_os_system();
  tls_os_list list;
  CHECK_INT(os.make_folders(os.user, to, ""), TLS_OS_OK);
  CHECK_INT(os.list(os.user, from, "", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  for (int i = 0; i < list.count; i++) {
    const char *path = list.items[i].path;
    tls_os_data data;
    if (list.items[i].info.kind == TLS_KIND_FOLDER) {
      CHECK_INT(os.make_folders(os.user, to, path), TLS_OS_OK);
      continue;
    }
    CHECK_INT(os.read_file(os.user, from, path, 1 << 20, (spfx_allocator){0}, &data), TLS_OS_OK);
    CHECK_INT(os.write_file(os.user, to, path, data.bytes, data.size), TLS_OS_OK);
    tls_os_data_free((spfx_allocator){0}, &data);
  }
  tls_os_list_free(&list);
}

// Removes a folder with everything in it, which lies in the fixture's own.
static inline void remove_folder(const fixture *f, const char *name) {
  tls_os os = tls_os_system();
  tls_os_list list;
  CHECK_INT(os.list(os.user, f->base, name, NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  for (int i = list.count - 1; i >= 0; i--)
    CHECK_INT(os.remove_path(os.user, f->base, list.items[i].path), TLS_OS_OK);
  tls_os_list_free(&list);
  CHECK_INT(os.remove_path(os.user, f->base, name), TLS_OS_OK);
}

// Gives a file or folder in the fixture's own folder another name.
static inline void rename_in(const fixture *f, const char *from, const char *to) {
  char old[sizeof(f->root)], new[sizeof(f->root)];
  snprintf(old, sizeof(old), "%s/%s", f->base, from);
  snprintf(new, sizeof(new), "%s/%s", f->base, to);
  CHECK(SDL_RenamePath(old, new));
}

static inline bool is_in(const fixture *f, const char *name) {
  tls_os os = tls_os_system();
  tls_os_info info;
  return os.info(os.user, f->base, name, &info) == TLS_OS_OK;
}

static inline void go_to(fixture *f, const char *name) {
  snprintf(f->root, sizeof(f->root), "%s/%s", f->base, name);
}

// The path of the only list in the user folder.
static inline void find_list(const fixture *f, char out[PRJ_USER_NAME]) {
  tls_os os = tls_os_system();
  tls_os_list list;
  out[0] = 0;
  CHECK_INT(os.list(os.user, f->user, "drafts", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  CHECK_INT(list.count, 1);
  if (list.count) snprintf(out, PRJ_USER_NAME, "%s", list.items[0].path);
  tls_os_list_free(&list);
}

// ---- What no real disk can be made to do ----

// A system on which chosen paths behave as on other disks or while other programs hold them. A path is meant
// if it ends in the text, and NULL means none.
typedef struct odd_os {
  tls_os inner;
  const char *disks[2];   // Folders at the top of two disks, which both have the number 2.
  uint64_t number;        // Added to that,
  uint64_t numbers[2];    // and this for each of them.
  uint64_t computer;      // Which one it is. Each gives a disk another number of its own.
  bool one_disk;          // The two are one folder, which can be reached by either path.
  const char *blind;      // A folder that can't be looked at,
  int blinks;             // so many times; below zero always.
  bool no_locks;          // None can be had.
  const char *refused;    // Can't be replaced, because another program has it open.
  const char *aged;       // Was changed two days earlier than it was.
  const char *held;       // Can't be removed.
  bool held_firmly;       // Nor replaced, and nothing new can be made beside it.
  const char *unreadable; // Can't be read, once it was read this often:
  int reads;
  uint64_t clock_ns; // Added to the clock.
} odd_os;

static inline bool odd_os_means(const char *end, const char *path) {
  size_t size = end ? strlen(end) : 0, length = strlen(path);
  if (!end || length < size) return false;
  for (size_t i = 0; i < size; i++) {
    char c = path[length - size + i];
    if ((c == '\\' ? '/' : c) != end[i]) return false;
  }
  return true;
}

static inline tls_os_status odd_os_info(void *user, const char *root, const char *path, tls_os_info *out) {
  odd_os *o = user;
  if (!*path && o->blinks && odd_os_means(o->blind, root)) {
    if (o->blinks > 0) o->blinks--;
    return TLS_OS_DENIED;
  }
  tls_os_status status = o->inner.info(o->inner.user, root, path, out);
  for (int i = 0; i < 2; i++) {
    if (status != TLS_OS_OK || *path || !odd_os_means(o->disks[i], root)) continue;
    out->file = 2 + o->number + o->numbers[i];
    out->device = 1000 + (o->one_disk ? 0 : (uint64_t)i) + 10 * o->computer;
  }
  return status;
}

static inline tls_os_status odd_os_lock(void *user, const char *root, const char *path, tls_os_lock **out) {
  odd_os *o = user;
  *out = NULL;
  return o->no_locks ? TLS_OS_FAILED : o->inner.lock(o->inner.user, root, path, out);
}

static inline tls_os_status odd_os_rename(void *user, const char *root, const char *from, const char *to) {
  odd_os *o = user;
  return odd_os_means(o->refused, to) ? TLS_OS_BUSY : o->inner.rename_file(o->inner.user, root, from, to);
}

static inline tls_os_status odd_os_list(void *user, const char *root, const char *path,
                                        const tls_os_list_desc *desc, spfx_allocator a, tls_os_list *out) {
  odd_os *o = user;
  tls_os_status status = o->inner.list(o->inner.user, root, path, desc, a, out);
  for (int i = 0; status == TLS_OS_OK && i < out->count; i++)
    if (odd_os_means(o->aged, out->items[i].path))
      out->items[i].info.modified_ns -= 172800 * (int64_t)1000000000;
  return status;
}

static inline tls_os_status odd_os_remove(void *user, const char *root, const char *path) {
  odd_os *o = user;
  return odd_os_means(o->held, path) ? TLS_OS_BUSY : o->inner.remove_path(o->inner.user, root, path);
}

static inline tls_os_status odd_os_write(void *user, const char *root, const char *path, const void *data,
                                         size_t size) {
  odd_os *o = user;
  if (o->held_firmly && o->held && strstr(path, o->held)) return TLS_OS_DENIED;
  return o->inner.write_file(o->inner.user, root, path, data, size);
}

static inline tls_os_status odd_os_read(void *user, const char *root, const char *path, size_t max_size,
                                        spfx_allocator a, tls_os_data *out) {
  odd_os *o = user;
  if (!odd_os_means(o->unreadable, path) || o->reads-- > 0)
    return o->inner.read_file(o->inner.user, root, path, max_size, a, out);
  *out = (tls_os_data){0};
  return TLS_OS_BUSY;
}

static inline uint64_t odd_os_clock(void *user) {
  odd_os *o = user;
  return o->inner.clock_ns(o->inner.user) + o->clock_ns;
}

// The calls that aren't wrapped ignore `user`.
static inline tls_os odd_os_table(odd_os *o) {
  o->inner = tls_os_system();
  tls_os os = o->inner;
  os.info = odd_os_info;
  os.lock = odd_os_lock;
  os.rename_file = odd_os_rename;
  os.list = odd_os_list;
  os.remove_path = odd_os_remove;
  os.write_file = odd_os_write;
  os.read_file = odd_os_read;
  os.clock_ns = odd_os_clock;
  os.user = o;
  return os;
}

// Two scenes in a folder that has the paths a/game and b/game: on two disks, or as `os` says otherwise.
// Only a/game is there.
static inline void two_places(fixture *f, odd_os *os, const char *name) {
  fixture_new(f, name);
  put(f, TWO, TWO_HEAD "speed = 1\n");
  *os = (odd_os){.disks = {"/a/game", "/b/game"}};
  f->os = odd_os_table(os);
  char game[sizeof(f->root)];
  snprintf(game, sizeof(game), "%s", f->root);
  go_to(f, "a/game");
  copy_folder(game, f->root);
}

static inline void keep(fixture *f, const char *id, int speed) {
  open_keeping(f);
  set_in(f, id, "speed", speed);
  fixture_close(f);
}

// Puts a copy of the project's folder in its place. It has another number, because both are there for a
// while. Not to be done twice: the third folder may get the number of the first.
static inline void replace_folder(const fixture *f) {
  char old[sizeof(f->root)];
  rename_in(f, "game", "old");
  snprintf(old, sizeof(old), "%s/old", f->base);
  copy_folder(old, f->root);
  remove_folder(f, "old");
}

static inline bool open_shows(fixture *f, int speed) {
  open_keeping(f);
  return value_of(f, "speed") == speed;
}

static inline spfx_id new_scene(fixture *f, const char *path, int speed) {
  spfx_store *store = spfx_project_store(f->project);
  spfx_id doc = spfx_store_new(store, "scene", path);
  CHECK(doc.value != 0);
  CHECK(spfx_doc_set_int(store, (spfx_at){.doc = doc}, "speed", speed));
  return doc;
}

#endif
