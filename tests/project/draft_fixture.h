// Opening and closing a project that keeps what isn't saved, for the tests of draft.c.
#ifndef PROJECT_DRAFT_FIXTURE_H
#define PROJECT_DRAFT_FIXTURE_H

#include "project/fixture.h"

#define ONE  "scenes/one.scene.toml"
#define HEAD "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n"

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

static inline spfx_id new_scene(fixture *f, const char *path, int speed) {
  spfx_store *store = spfx_project_store(f->project);
  spfx_id doc = spfx_store_new(store, "scene", path);
  CHECK(doc.value != 0);
  CHECK(spfx_doc_set_int(store, (spfx_at){.doc = doc}, "speed", speed));
  return doc;
}

#endif
