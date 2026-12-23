// What makes a save of several files happen as a whole: a list, in the user folder, of files that are written
// but not yet in place. Once it is there the save counts, and whoever opens the project next finishes it.
#include "project/project.h"

#include <SDL3/SDL.h>

#define MAGIC          "SPFXSAV1"
#define MAGIC_SIZE     8
#define MANIFEST_HEAD  (MAGIC_SIZE + 8 + 4)
#define ITEM_HEAD      (2 + 32 + 32) // Then the path.
#define MANIFEST_LIMIT ((size_t)64 << 20)

enum { LOCK_WAIT_MS = 3000 };

// ---- Bytes ----

static void put(uint8_t **at, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) *(*at)++ = (uint8_t)(value >> (8 * i));
}

static uint64_t get(const uint8_t **at, int bytes) {
  uint64_t value = 0;
  for (int i = 0; i < bytes; i++) value |= (uint64_t)*(*at)++ << (8 * i);
  return value;
}

void prj_manifest_encode(spfx_allocator a, const prj_manifest *manifest, tls_os_data *out) {
  size_t size = MANIFEST_HEAD + sizeof(tls_sha256);
  for (int i = 0; i < manifest->items.count; i++) size += ITEM_HEAD + strlen(manifest->items.items[i].path);
  uint8_t *at = bas_alloc(a, size + 1);
  *out = (tls_os_data){at, size};
  memcpy(at, MAGIC, MAGIC_SIZE);
  at += MAGIC_SIZE;
  put(&at, manifest->project.value, 8);
  put(&at, (uint64_t)manifest->items.count, 4);
  for (int i = 0; i < manifest->items.count; i++) {
    const prj_manifest_item *item = &manifest->items.items[i];
    size_t len = strlen(item->path);
    put(&at, len, 2);
    memcpy(at, item->old_hash.bytes, 32);
    memcpy(at + 32, item->new_hash.bytes, 32);
    memcpy(at + 64, item->path, len);
    at += 64 + len;
  }
  tls_sha256 sum = tls_sha256_of(out->bytes, size - sizeof(sum));
  memcpy(at, sum.bytes, sizeof(sum.bytes));
  out->bytes[size] = 0;
}

static bool read_items(spfx_allocator a, const uint8_t *at, const uint8_t *end, uint64_t count,
                       prj_manifest *out) {
  if (count > (size_t)(end - at) / ITEM_HEAD) return false;
  for (uint64_t i = 0; i < count; i++) {
    if ((size_t)(end - at) < ITEM_HEAD) return false;
    size_t len = (size_t)get(&at, 2);
    prj_manifest_item item;
    memcpy(item.old_hash.bytes, at, 32);
    memcpy(item.new_hash.bytes, at + 32, 32);
    at += 64;
    char normal[TLS_PATH_MAX + 1];
    if (len > (size_t)(end - at)) return false;
    if (tls_path_normalise((spfx_str){(const char *)at, len}, normal) || strlen(normal) != len ||
        memcmp(normal, at, len) != 0 || prj_ignored(normal))
      return false;
    at += len;
    item.path = memcpy(bas_alloc(a, len + 1), normal, len + 1);
    BAS_PUSH(a, &out->items, item);
  }
  return at == end;
}

bool prj_manifest_decode(spfx_allocator a, const void *data, size_t size, prj_manifest *out) {
  *out = (prj_manifest){0};
  if (size < MANIFEST_HEAD + sizeof(tls_sha256) || memcmp(data, MAGIC, MAGIC_SIZE) != 0) return false;
  const uint8_t *at = (const uint8_t *)data + MAGIC_SIZE;
  const uint8_t *end = (const uint8_t *)data + size - sizeof(tls_sha256);
  out->project.value = get(&at, 8);
  uint64_t count = get(&at, 4);
  if (read_items(a, at, end, count, out)) {
    tls_sha256 sum = tls_sha256_of(data, size - sizeof(sum));
    if (!memcmp(sum.bytes, end, sizeof(sum.bytes))) return true;
  }
  prj_manifest_free(a, out);
  return false;
}

void prj_manifest_free(spfx_allocator a, prj_manifest *manifest) {
  for (int i = 0; i < manifest->items.count; i++)
    bas_free(a, manifest->items.items[i].path, strlen(manifest->items.items[i].path) + 1);
  BAS_ARRAY_FREE(a, &manifest->items);
  *manifest = (prj_manifest){0};
}

// ---- The lock ----

bool prj_in_place(const spfx_project *project) {
  tls_os_info info;
  return project->os.info(project->os.user, project->root, "", &info) == TLS_OS_OK &&
         info.device == project->device && info.file == project->number;
}

// Two copies of one project have the same ID, and the folder's own number tells them apart.
bool prj_user_name(const spfx_project *project, const char *folder, const char *ending,
                   char out[PRJ_USER_NAME]) {
  if (!project->user_dir) return false;
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(project->id, id);
  SDL_snprintf(out, PRJ_USER_NAME, "%s/%s-%016llx%s", folder, id, (unsigned long long)project->number,
               ending);
  return true;
}

bool prj_user_file(const spfx_project *project, const char *folder, const char *ending,
                   char out[PRJ_USER_NAME]) {
  return prj_in_place(project) && prj_user_name(project, folder, ending, out);
}

static bool no_folder(void *user, const char *path) {
  (void)user;
  (void)path;
  return false;
}

tls_os_status prj_user_list(const spfx_project *project, const char *folder, tls_os_list *out) {
  return project->os.list(project->os.user, project->user_dir, folder,
                          &(tls_os_list_desc){.enter = no_folder}, project->allocator, out);
}

void prj_user_sweep(const spfx_project *project) {
  static const char *const folders[] = {"drafts", "saves", "index"};
  const tls_os *os = &project->os;
  SDL_Time now;
  if (!SDL_GetCurrentTime(&now)) return;
  for (int i = 0; i < BAS_COUNT(folders); i++) {
    char start[PRJ_USER_NAME];
    tls_os_list list;
    if (!prj_user_name(project, folders[i], "", start) ||
        prj_user_list(project, folders[i], &list) != TLS_OS_OK)
      continue;
    for (int k = 0; k < list.count; k++)
      if (!strncmp(list.items[k].path, start, strlen(start)) && prj_is_stray(&list.items[k], now))
        os->remove_path(os->user, project->user_dir, list.items[k].path);
    tls_os_list_free(&list);
  }
}

bool prj_save_pending(spfx_project *project) {
  char name[PRJ_USER_NAME];
  tls_os_info info;
  return prj_user_file(project, "saves", ".save", name) &&
         project->os.info(project->os.user, project->user_dir, name, &info) == TLS_OS_OK;
}

static bool lock_failed(spfx_project *project, tls_os_status status) {
  bool busy = status == TLS_OS_BUSY;
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = busy ? "save.busy" : "save.user-folder",
                    .hint =
                        busy ? "Try again in a moment." : "Set SPFX_USER_DIR to a folder you may write to."};
  if (busy)
    bas_report(project->diag, diag,
               "Another program is saving this project right now, so nothing was saved.");
  else
    bas_report(project->diag, diag,
               "Nothing was saved, because the folder for the engine's own data can't be used: %s.",
               tls_os_explain(status));
  return false;
}

static tls_os_status try_lock(spfx_project *project, prj_save_lock *lock) {
  *lock = (prj_save_lock){0};
  if (!prj_user_name(project, "saves", ".save", lock->name)) return TLS_OS_NOT_FOUND;
  const tls_os *os = &project->os;
  tls_os_status status = os->make_folders(os->user, project->user_dir, "saves");
  if (status != TLS_OS_OK) return status;
  char name[PRJ_USER_NAME + 8];
  SDL_snprintf(name, sizeof(name), "%s.lock", lock->name);
  Uint64 start = SDL_GetTicks();
  for (;;) {
    status = os->lock(os->user, project->user_dir, name, &lock->lock);
    if (status != TLS_OS_BUSY || SDL_GetTicks() - start > LOCK_WAIT_MS) return status;
    SDL_Delay(10);
  }
}

bool prj_save_lock_take(spfx_project *project, prj_save_lock *lock) {
  if (!prj_in_place(project)) {
    *lock = (prj_save_lock){0};
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "save.no-folder",
                           .hint = "Put the folder back, or close the project and open it where it is now."},
               "Nothing was saved, because the project's folder is no longer at \"%s\".", project->root);
    return false;
  }
  tls_os_status status = try_lock(project, lock);
  return status == TLS_OS_OK || lock_failed(project, status);
}

void prj_save_lock_drop(spfx_project *project, prj_save_lock *lock) {
  project->os.unlock(project->os.user, lock->lock);
  lock->lock = NULL;
}

// ---- Files ----

bool prj_hash_file(spfx_project *project, const char *path, tls_sha256 *hash, tls_os_data *text) {
  tls_os_data data;
  tls_os_status status =
      project->os.read_file(project->os.user, project->root, path, PRJ_MAX_TEXT, project->allocator, &data);
  *hash = (tls_sha256){0};
  if (text) *text = (tls_os_data){0};
  if (status == TLS_OS_NOT_FOUND) return true;
  if (status != TLS_OS_OK) {
    bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "project.unreadable", .path = path},
               "This file can't be read: %s.", tls_os_explain(status));
    return false;
  }
  *hash = tls_sha256_of(data.bytes, data.size);
  if (text)
    *text = data;
  else
    tls_os_data_free(project->allocator, &data);
  return true;
}

void prj_sync_folder_of(spfx_project *project, const char *path) {
  char folder[TLS_PATH_BUFFER];
  const char *slash = strrchr(path, '/');
  size_t len = slash ? (size_t)(slash - path) : 0;
  memcpy(folder, path, len);
  folder[len] = 0;
  tls_os_status status = project->os.sync_folder(project->os.user, project->root, folder);
  if (status == TLS_OS_OK) return;
  bas_report(project->diag, (spfx_diag){.severity = SPFX_WARNING, .code = "save.sync", .path = path},
             "This file is saved, but might be lost if the power failed right now: %s.",
             tls_os_explain(status));
}

tls_os_status prj_backup_as(spfx_project *project, const char *path, const void *text, size_t size,
                            char target[PRJ_BACKUP_PATH]) {
  // The hash in the name keeps several versions, and the same version once.
  tls_sha256 hash = tls_sha256_of(text, size);
  const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path;
  char folder[PRJ_BACKUP_PATH];
  int folder_len = slash ? (int)(slash - path) : 0;
  SDL_snprintf(folder, sizeof(folder), PRJ_BACKUP_FOLDER "%s%.*s", slash ? "/" : "", folder_len, path);
  SDL_snprintf(target, PRJ_BACKUP_PATH, "%s/%02x%02x%02x%02x-%s", folder, hash.bytes[0], hash.bytes[1],
               hash.bytes[2], hash.bytes[3], name);
  if (strlen(target) > TLS_PATH_MAX) {
    SDL_strlcpy(folder, PRJ_BACKUP_FOLDER, sizeof(folder));
    SDL_snprintf(target, PRJ_BACKUP_PATH, "%s/%02x%02x%02x%02x.toml", folder, hash.bytes[0], hash.bytes[1],
                 hash.bytes[2], hash.bytes[3]);
  }
  // Making the folders would make the project's own anew if it is gone.
  if (!prj_in_place(project)) return TLS_OS_NOT_FOUND;
  const tls_os *os = &project->os;
  tls_os_status status = os->make_folders(os->user, project->root, folder);
  return status == TLS_OS_OK ? tls_os_replace(os, project->root, target, text, size) : status;
}

bool prj_backup(spfx_project *project, const char *path, const void *text, size_t size) {
  char target[PRJ_BACKUP_PATH];
  tls_os_status status = prj_backup_as(project, path, text, size, target);
  spfx_diag diag = {.severity = SPFX_NOTE, .code = "save.backup", .path = path};
  if (status == TLS_OS_OK) {
    bas_report(project->diag, diag, "The other version of this file was kept as \"%s\".", target);
    return true;
  }
  diag.severity = SPFX_ERROR;
  diag.code = "save.backup-failed";
  bas_report(project->diag, diag,
             "The other version of this file can't be copied to \"%s\", so nothing was overwritten: %s.",
             target, tls_os_explain(status));
  return false;
}

// ---- Recovery ----

static bool is(const tls_sha256 *a, const tls_sha256 *b) {
  return !memcmp(a, b, sizeof(*a));
}

// Brings one file to its new version. False if that has to be tried again later.
static bool finish_item(spfx_project *project, const prj_manifest_item *item) {
  const tls_os *os = &project->os;
  char temporary[TLS_PATH_BUFFER];
  SDL_snprintf(temporary, sizeof(temporary), "%s%s", item->path, TLS_TEMP_SUFFIX);
  tls_sha256 now, waiting;
  tls_os_data text;
  if (!prj_hash_file(project, item->path, &now, NULL)) return false;
  if (is(&now, &item->new_hash)) return true;
  if (!prj_hash_file(project, temporary, &waiting, &text)) return false;
  bool whole = is(&waiting, &item->new_hash), old = is(&now, &item->old_hash), ok = true;
  spfx_diag diag = {.severity = SPFX_WARNING, .path = item->path};
  if (whole && old) {
    tls_os_status status = os->rename_file(os->user, project->root, temporary, item->path);
    ok = status == TLS_OS_OK;
    if (ok) {
      prj_sync_folder_of(project, item->path);
    } else {
      tls_os_info info;
      bool locked = os->info(os->user, project->root, item->path, &info) == TLS_OS_OK && info.read_only;
      diag.severity = SPFX_ERROR;
      diag.code = "save.unfinished";
      diag.hint = locked ? "Make the file writable, then save or open the project again."
                         : "Close programs that have the file open, then save or open the project again.";
      bas_report(project->diag, diag, "An earlier save of this file can't be finished yet: %s.",
                 tls_os_explain(status));
    }
  } else if (whole) {
    diag.code = "save.changed-since";
    diag.hint = "Compare the two versions if something is missing.";
    bas_report(project->diag, diag,
               "This file was changed after a save that was cut off, so it was left as it is.");
    ok = prj_backup(project, item->path, text.bytes, text.size);
    if (ok) os->remove_path(os->user, project->root, temporary);
  } else if (old) {
    diag.severity = SPFX_ERROR;
    diag.code = "save.lost";
    diag.hint = "Check the file: other files of the same save are newer.";
    bas_report(project->diag, diag, "A save was cut off, and its new version of this file is gone.");
  }
  tls_os_data_free(project->allocator, &text);
  return ok;
}

bool prj_recover(spfx_project *project, const prj_save_lock *lock) {
  const tls_os *os = &project->os;
  tls_os_data data;
  tls_os_status status =
      os->read_file(os->user, project->user_dir, lock->name, MANIFEST_LIMIT, project->allocator, &data);
  if (status == TLS_OS_NOT_FOUND) return true;
  if (status != TLS_OS_OK) {
    bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "save.manifest"},
               "An earlier save was cut off, and its list of files can't be read: %s.",
               tls_os_explain(status));
    return false;
  }
  prj_manifest manifest;
  bool whole = prj_manifest_decode(project->allocator, data.bytes, data.size, &manifest);
  tls_os_data_free(project->allocator, &data);
  if (!whole)
    bas_report(project->diag, (spfx_diag){.severity = SPFX_WARNING, .code = "save.manifest"},
               "An earlier save was cut off, and its list of files is damaged, so it can't be finished.");
  bool done = true;
  if (whole && manifest.project.value == project->id.value)
    for (int i = 0; i < manifest.items.count; i++) done &= finish_item(project, &manifest.items.items[i]);
  prj_manifest_free(project->allocator, &manifest);
  // Left in place it is harmless: every file in it is found to be done.
  if (done) os->remove_path(os->user, project->user_dir, lock->name);
  return done;
}
