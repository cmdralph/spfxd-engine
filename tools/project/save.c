// Saving every unsaved document as one unit: write all new texts beside their files, check that nobody else
// changed the files meanwhile, then put them all in place. See manifest.c for what survives a crash.
#include "import/cook.h"
#include "project/project.h"

#include <SDL3/SDL.h>

enum {
  ATTEMPTS = 4,     // Of a save that finds other programs' changes on the way.
  NAME_BYTES = 255, // One name in a path, on every system.
};

typedef struct save_item {
  prj_file *file;
  bool open;                  // Its document is in the store.
  bool write_id;              // Something refers to it, so its ID must stand in it.
  bool written;               // The temporary file is there.
  bool placed;                // The new text is on disk.
  bool given_up;              // It could not be put in place, and stays unsaved.
  char path[TLS_PATH_BUFFER]; // Of the text.
  tls_os_data old, text;      // What is on disk, and what is to be there.
  tls_sha256 old_hash;        // Zero if there is no file.
} save_item;

typedef struct save {
  spfx_project *project;
  BAS_ARRAY(save_item) items;
} save;

typedef enum outcome { SAVE_OK, SAVE_FAILED, SAVE_AGAIN } outcome;

static bool same_hash(const tls_sha256 *a, const tls_sha256 *b) {
  return !memcmp(a, b, sizeof(*a));
}

static void temporary_path(const save_item *item, char out[TLS_PATH_BUFFER + sizeof(TLS_TEMP_SUFFIX)]) {
  SDL_snprintf(out, TLS_PATH_BUFFER + sizeof(TLS_TEMP_SUFFIX), "%s%s", item->path, TLS_TEMP_SUFFIX);
}

// ---- What to save ----

static bool refuse_new(spfx_project *project, bool report, const char *path, spfx_id id, const char *why) {
  if (report)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "save.new-path",
                           .hint = "Undo making it, or move what is at that path.",
                           .path = path,
                           .asset = id},
               "The new document \"%s\" can't be saved: %s.", path ? path : "", why);
  return false;
}

// A file, or a document that will be one, whose path is this one or differs only in letter case.
static bool path_holds(const spfx_project *project, const char *path, spfx_id doc) {
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (tls_path_compare_folded(file->path, path) != 0) continue;
    if (!prj_file_missing(file)) return true;
    if (file->id.value != doc.value && spfx_store_state(project->store, file->id) != SPFX_DOC_NONE)
      return true;
  }
  return false;
}

// Whether one of those lies inside a folder of this name, letter case aside. The folder of a document that
// isn't saved yet is not on disk to be found.
static bool path_holds_below(const spfx_project *project, const char *path, spfx_id doc) {
  int depth = 0;
  for (const char *c = path; *c; c++) depth += *c == '/';
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    const char *slash = strchr(file->path, '/');
    for (int k = 0; slash && k < depth; k++) slash = strchr(slash + 1, '/');
    char folder[TLS_PATH_MAX + 1];
    if (!slash || (size_t)(slash - file->path) >= sizeof(folder)) continue;
    memcpy(folder, file->path, (size_t)(slash - file->path));
    folder[slash - file->path] = 0;
    if (tls_path_compare_folded(folder, path) != 0) continue;
    if (!prj_file_missing(file)) return true;
    if (file->id.value != doc.value && spfx_store_state(project->store, file->id) != SPFX_DOC_NONE)
      return true;
  }
  return false;
}

const char *prj_new_path_fault(const spfx_project *project, const char *path, spfx_id doc) {
  static const char hidden[] = "a document's name must end in .toml and not be hidden";
  if (prj_home_of(path) == PRJ_HOME_SIDECAR || prj_is_sidecar(path) || prj_ignored(path)) return hidden;
  tls_os_info info;
  char part[TLS_PATH_MAX + 1];
  for (size_t end = 0, start = 0;; end++) {
    if (path[end] && path[end] != '/') continue;
    // The save writes the file beside itself first, under a longer name.
    if (end - start > NAME_BYTES - (sizeof(TLS_TEMP_SUFFIX) - 1)) return "its name is too long";
    if (!path[end]) break;
    memcpy(part, path, end);
    part[end] = 0;
    if (!start && !tls_path_compare_folded(part, "export")) return hidden;
    tls_os_status status = project->os.info(project->os.user, project->root, part, &info);
    if (status == TLS_OS_LINK || (status == TLS_OS_OK && info.kind != TLS_KIND_FOLDER) ||
        path_holds(project, part, doc))
      return "a part of its path is not a folder";
    start = end + 1;
  }
  if (path_holds(project, path, doc) || path_holds_below(project, path, doc) ||
      project->os.info(project->os.user, project->root, path, &info) != TLS_OS_NOT_FOUND)
    return "there is already something at that path";
  return NULL;
}

static bool adopt(spfx_project *project, spfx_id doc, bool report) {
  const char *path = spfx_store_path(project->store, doc), *type = spfx_store_type(project->store, doc);
  char normal[TLS_PATH_MAX + 1];
  const char *why = path ? tls_path_normalise(bas_str(path), normal) : "it has none";
  if (!why) why = prj_new_path_fault(project, normal, doc);
  if (why) return refuse_new(project, report, path, doc, why);
  prj_file *file = prj_file_add(project, normal, type, prj_home_of(normal), doc);
  file->known = true;
  file->unborn = true;
  return true;
}

// Making a document can be undone. Then nothing of it was ever on disk, and nothing is left to remember.
static void drop_unborn(spfx_project *project) {
  for (int i = project->files.count; i-- > 0;) {
    prj_file *file = project->files.items[i];
    if (file->main.there || file->sidecar.there) file->unborn = false;
    if (!file->unborn || spfx_store_state(project->store, file->id) != SPFX_DOC_NONE) continue;
    spfx_id id = file->id;
    if (prj_file_of(project, id) == file) bas_map_remove(&project->by_id, id.value);
    prj_file_free(project, file);
    project->files.count--;
    memmove(&project->files.items[i], &project->files.items[i + 1],
            sizeof(file) * (size_t)(project->files.count - i));
    project->revision++;
    project->files_changed = true;
    prj_event(project, SPFX_PROJECT_REMOVED, id);
    prj_link_dropped(project, id);
  }
}

bool prj_adopt_documents(spfx_project *project, bool report) {
  drop_unborn(project);
  spfx_allocator a = project->allocator;
  size_t count = spfx_store_documents(project->store, NULL, 0);
  spfx_id *docs = BAS_NEW_ARRAY(a, spfx_id, count + 1);
  spfx_store_documents(project->store, docs, count);
  bool ok = true;
  for (size_t i = 0; i < count; i++)
    if (!prj_file_of(project, docs[i])) ok &= adopt(project, docs[i], report);
  BAS_FREE_ARRAY(a, docs, count + 1);
  project->documents = count;
  return ok;
}

static void add_item(save *s, prj_file *file, bool write_id) {
  for (int i = 0; i < s->items.count; i++) {
    if (s->items.items[i].file != file) continue;
    s->items.items[i].write_id |= write_id;
    return;
  }
  save_item item = {.file = file, .write_id = write_id};
  item.open = spfx_store_state(s->project->store, file->id) != SPFX_DOC_NONE;
  prj_text_path(file, item.path);
  BAS_PUSH(s->project->allocator, &s->items, item);
}

static void add_referenced(void *user, const spfx_ref *ref, const char *hint) {
  (void)hint;
  save *s = user;
  prj_file *file = ref->asset.value ? prj_file_of(s->project, ref->asset) : NULL;
  if (file && !file->id_written && !prj_file_missing(file)) add_item(s, file, true);
}

static void gather(save *s) {
  spfx_project *project = s->project;
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    if (file->problem != PRJ_FINE) continue;
    if (spfx_store_dirty(project->store, file->id)) add_item(s, file, file->home != PRJ_HOME_SCRIPT);
    if (file->id_wanted && !prj_file_missing(file)) add_item(s, file, true);
  }
  // An asset gets its ID written by the save that first stores a reference to it. The list grows meanwhile.
  for (int i = 0; i < s->items.count; i++) {
    const prj_file *file = s->items.items[i].file;
    tls_os_data text;
    if (file->home == PRJ_HOME_SCRIPT || prj_read_text(project, file, &text) != TLS_OS_OK) continue;
    prj_each_reference((const char *)text.bytes, text.size, add_referenced, s);
    tls_os_data_free(project->allocator, &text);
  }
}

static void drop_items(save *s) {
  spfx_allocator a = s->project->allocator;
  for (int i = 0; i < s->items.count; i++) {
    tls_os_data_free(a, &s->items.items[i].old);
    tls_os_data_free(a, &s->items.items[i].text);
  }
  BAS_ARRAY_FREE(a, &s->items);
}

// Of everything that is not in place, or only of what was given up.
static void remove_temporary(save *s, bool given_up) {
  for (int i = 0; i < s->items.count; i++) {
    save_item *item = &s->items.items[i];
    if (!item->written || item->placed || (given_up && !item->given_up)) continue;
    char temporary[TLS_PATH_BUFFER + sizeof(TLS_TEMP_SUFFIX)];
    temporary_path(item, temporary);
    s->project->os.remove_path(s->project->os.user, s->project->root, temporary);
    item->written = false;
  }
}

static outcome failed(save *s, const save_item *item, const char *what, tls_os_status status) {
  bas_report(s->project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "save.failed",
                         .hint = "The files are as they were, and everything unsaved is still open here.",
                         .path = item->path,
                         .asset = item->file->id},
             "Nothing was saved, because %s: %s.", what, tls_os_explain(status));
  return SAVE_FAILED;
}

// ---- What is on disk ----

// The file is not where it was. It may only have been renamed, so everything is looked at. Files may be freed
// by that, so the caller must start again or stop.
static outcome look_for(save *s, spfx_id id) {
  spfx_project *project = s->project;
  prj_sync(project, (const char *const[]){""}, 1);
  prj_file *file = prj_file_of(project, id);
  if (!file || !prj_file_missing(file) || !spfx_store_dirty(project->store, id)) return SAVE_AGAIN;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "save.removed",
                         .hint = "Save once more to write it again.",
                         .path = file->path,
                         .asset = id},
             "Nothing was saved, because another program has just removed this file.");
  return SAVE_FAILED;
}

// Reads what is there now and takes in what another program changed. moved says that the items are no longer
// valid.
static outcome take_in(save *s, save_item *item, bool *moved) {
  spfx_project *project = s->project;
  prj_file *file = item->file;
  if (!prj_hash_file(project, item->path, &item->old_hash, &item->old)) return SAVE_FAILED;
  if (!item->open) {
    if (!item->old.bytes) return SAVE_OK;
    prj_identity found = prj_identify(project, item->path, item->old.bytes, item->old.size);
    if (!found.id.value) return SAVE_OK;
    *moved = true; // Another program has written an ID since.
    prj_sync(project, (const char *const[]){file->path}, 1);
    return SAVE_AGAIN;
  }
  if (same_hash(&item->old_hash, &file->hash)) return SAVE_OK;
  if (!item->old.bytes) {
    *moved = true;
    return look_for(s, file->id);
  }
  switch (prj_take_in(project, file, item->old.bytes, item->old.size)) {
  case PRJ_TAKE_SAME: return SAVE_OK;
  case PRJ_TAKE_DONE:
  case PRJ_TAKE_CONFLICT: return SAVE_AGAIN; // It may refer to other assets now, or be saved already.
  case PRJ_TAKE_LATER:
  case PRJ_TAKE_DAMAGED: break;
  }
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "save.damaged-outside",
                         .hint = "Repair the file or undo the other program's change, then save again.",
                         .path = file->path,
                         .asset = file->id},
             "Nothing was saved, because another program changed this file and it can't be read any more.");
  return SAVE_FAILED;
}

static outcome take_in_all(save *s) {
  outcome result = SAVE_OK;
  for (int i = 0; i < s->items.count; i++) {
    bool moved = false;
    outcome taken = take_in(s, &s->items.items[i], &moved);
    if (taken == SAVE_FAILED || moved) return taken;
    if (taken == SAVE_AGAIN) result = SAVE_AGAIN;
  }
  return result;
}

// ---- The new texts ----

// The text a sidecar or script that isn't open starts from.
static tls_os_data closed_text(const save_item *item, char *fresh, size_t size) {
  if (item->old.bytes) return item->old;
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(item->file->id, id);
  SDL_snprintf(fresh, size, "spfx = \"asset 1\"\nid = \"%s\"\n", id);
  return (tls_os_data){(uint8_t *)fresh, strlen(fresh)};
}

static bool compose(save *s, save_item *item) {
  spfx_project *project = s->project;
  const prj_file *file = item->file;
  spfx_allocator a = project->allocator;
  char fresh[64];
  tls_os_data base;
  if (!item->open)
    base = closed_text(item, fresh, sizeof(fresh));
  else if (prj_read_text(project, file, &base) != TLS_OS_OK)
    return false;

  bool sidecar = file->home == PRJ_HOME_SIDECAR, known = false, ok = true;
  prj_source_facts facts;
  tls_os_data source;
  if (sidecar && project->os.read_file(project->os.user, project->root, file->path, PRJ_MAX_SOURCE, a,
                                       &source) == TLS_OS_OK) {
    facts = (prj_source_facts){source.size, tls_sha256_of(source.bytes, source.size)};
    known = true;
    tls_os_data_free(a, &source);
  }
  if (item->write_id || sidecar) {
    ok = prj_write_identity(project, file, base.bytes, base.size, known ? &facts : NULL, &item->text);
  } else {
    item->text = (tls_os_data){bas_alloc(a, base.size + 1), base.size};
    memcpy(item->text.bytes, base.bytes, base.size + 1);
  }
  if (item->open) tls_os_data_free(a, &base);
  return ok;
}

static bool unchanged(const save_item *item) {
  return item->old.bytes && item->old.size == item->text.size &&
         !memcmp(item->old.bytes, item->text.bytes, item->text.size);
}

static outcome write_item(save *s, save_item *item) {
  spfx_project *project = s->project;
  const tls_os *os = &project->os;
  tls_os_info info;
  if (os->info(os->user, project->root, item->path, &info) == TLS_OS_OK && info.read_only) {
    bas_report(
        project->diag,
        (spfx_diag){.severity = SPFX_ERROR,
                    .code = "save.read-only-file",
                    .hint = "Make the file writable, then save again. Everything unsaved is still open.",
                    .path = item->path,
                    .asset = item->file->id},
        "Nothing was saved, because %s is read-only.", item->path);
    return SAVE_FAILED;
  }
  if (item->file->conflicted && item->old.bytes &&
      !prj_backup(project, item->path, item->old.bytes, item->old.size))
    return SAVE_FAILED;
  char temporary[TLS_PATH_BUFFER + sizeof(TLS_TEMP_SUFFIX)];
  temporary_path(item, temporary);
  char *slash = strrchr(temporary, '/');
  if (slash) {
    *slash = 0;
    tls_os_status status = os->make_folders(os->user, project->root, temporary);
    *slash = '/';
    if (status != TLS_OS_OK) return failed(s, item, "the folder of this file can't be made", status);
  }
  item->written = true;
  tls_os_status status =
      os->write_file(os->user, project->root, temporary, item->text.bytes, item->text.size);
  return status == TLS_OS_OK ? SAVE_OK : failed(s, item, "this file can't be written", status);
}

static outcome write_all(save *s) {
  for (int i = 0; i < s->items.count; i++) {
    save_item *item = &s->items.items[i];
    if (!compose(s, item)) {
      bas_report(s->project->diag,
                 (spfx_diag){.severity = SPFX_ERROR,
                             .code = "save.damaged",
                             .hint = "Repair the file first.",
                             .path = item->path,
                             .asset = item->file->id},
                 "Nothing was saved, because this file has errors and its ID can't be written into it.");
      return SAVE_FAILED;
    }
    item->placed = unchanged(item);
    outcome result = item->placed ? SAVE_OK : write_item(s, item);
    if (result != SAVE_OK) return result;
  }
  return SAVE_OK;
}

static outcome check_again(save *s) {
  for (int i = 0; i < s->items.count; i++) {
    const save_item *item = &s->items.items[i];
    tls_sha256 now;
    if (!prj_hash_file(s->project, item->path, &now, NULL)) return SAVE_FAILED;
    if (!same_hash(&now, &item->old_hash)) return SAVE_AGAIN;
  }
  return SAVE_OK;
}

// ---- Putting them in place ----

// The first file that is still to be put in place. *count says how many there are.
static const save_item *first_left(const save *s, int *count) {
  const save_item *first = NULL;
  *count = 0;
  for (int i = 0; i < s->items.count; i++) {
    const save_item *item = &s->items.items[i];
    if (item->placed || item->given_up) continue;
    if (!first) first = item;
    ++*count;
  }
  return first;
}

// Writes the list of the files that are still to be put in place.
static tls_os_status write_manifest(const save *s, const prj_save_lock *lock) {
  const spfx_project *project = s->project;
  prj_manifest manifest = {.project = project->id};
  for (int i = 0; i < s->items.count; i++) {
    save_item *item = &s->items.items[i];
    if (item->placed || item->given_up) continue;
    prj_manifest_item entry = {item->path, item->old_hash, tls_sha256_of(item->text.bytes, item->text.size)};
    BAS_PUSH(project->allocator, &manifest.items, entry);
  }
  tls_os_data data;
  prj_manifest_encode(project->allocator, &manifest, &data);
  BAS_ARRAY_FREE(project->allocator, &manifest.items); // The paths belong to the items.
  tls_os_status status = tls_os_replace(&project->os, project->user_dir, lock->name, data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  return status;
}

// Writes the list of files, which decides that the save happens. *listed says whether it is there.
static outcome decide(save *s, const prj_save_lock *lock, bool *listed) {
  const spfx_project *project = s->project;
  int count;
  const save_item *first = first_left(s, &count);
  *listed = count > 1; // One file is replaced as a whole anyway.
  if (!*listed) return SAVE_OK;
  tls_os_status status = write_manifest(s, lock);
  if (status == TLS_OS_OK) return SAVE_OK;
  // It may be in place all the same. If it can't be removed, the save counts and is finished later.
  tls_os_status gone = project->os.remove_path(project->os.user, project->user_dir, lock->name);
  *listed = gone != TLS_OS_OK && gone != TLS_OS_NOT_FOUND;
  return failed(s, first, "the list of files can't be written", status);
}

// Whether the edits in a file that can't be replaced outlive this window as unsaved ones. The new version
// then need not wait beside the file. It must not either: the edits may be taken back or replaced here, and
// whoever opens the project next would still put it in place.
static bool stays_unsaved(const spfx_project *project, const save_item *item) {
  return project->keeping && item->open && spfx_store_dirty(project->store, item->file->id);
}

static outcome place(save *s, bool listed) {
  spfx_project *project = s->project;
  outcome result = SAVE_OK;
  for (int i = 0; i < s->items.count; i++) {
    save_item *item = &s->items.items[i];
    if (item->placed) continue;
    char temporary[TLS_PATH_BUFFER + sizeof(TLS_TEMP_SUFFIX)];
    temporary_path(item, temporary);
    tls_os_status status = project->os.rename_file(project->os.user, project->root, temporary, item->path);
    if (status == TLS_OS_OK) {
      item->placed = true;
      prj_sync_folder_of(project, item->path);
      continue;
    }
    if (!listed) return failed(s, item, "this file can't be replaced", status);
    result = SAVE_FAILED;
    item->given_up = stays_unsaved(project, item);
    if (item->given_up) {
      bas_report(project->diag,
                 (spfx_diag){.severity = SPFX_ERROR,
                             .code = "save.unfinished",
                             .hint = "Close programs that have the file open and save again.",
                             .path = item->path,
                             .asset = item->file->id},
                 "This file can't be replaced yet: %s. What you changed in it is still unsaved.",
                 tls_os_explain(status));
      continue;
    }
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "save.unfinished",
                           .hint = "Close programs that have the file open and save again.",
                           .path = item->path,
                           .asset = item->file->id},
               "This file can't be replaced yet: %s. Its new version is kept beside it.",
               tls_os_explain(status));
  }
  return result;
}

// Brings the list of files up to date with what was put in place. If it can't be, whoever finds it learns
// that the versions that were given up are gone. What they held is written down first, since a crash could
// follow.
static void settle_list(save *s, const prj_save_lock *lock) {
  spfx_project *project = s->project;
  int left;
  bool given_up = false;
  for (int i = 0; i < s->items.count; i++) given_up |= s->items.items[i].given_up;
  if (given_up) prj_draft_keep(project, PRJ_KEEP_REFUSED);
  if (first_left(s, &left))
    write_manifest(s, lock);
  else
    project->os.remove_path(project->os.user, project->user_dir, lock->name);
  remove_temporary(s, true);
}

// Records what is on disk now.
static void settle_item(spfx_project *project, const save_item *item) {
  prj_file *file = item->file;
  spfx_store *store = project->store;
  if (item->open) {
    size_t size;
    char *text = spfx_store_write(store, file->id, &size);
    if (spfx_store_dirty(store, file->id)) prj_draft_saved(project, file->id);
    if (text) {
      spfx_store_saved(store, file->id, text, size);
      // An ID was written into it that the document doesn't have yet.
      if (size != item->text.size || memcmp(text, item->text.bytes, size) != 0)
        spfx_store_reload(store, file->id, item->text.bytes, item->text.size);
      spfx_store_free(store, text);
    }
    file->known = true;
    file->hash = tls_sha256_of(item->text.bytes, item->text.size);
    file->refused = (tls_sha256){0};
    file->conflicted = false;
  }
  file->unborn = false;
  if (item->write_id || file->home == PRJ_HOME_SIDECAR) {
    file->id_written = true;
    file->id_wanted = false;
  }
  tls_os_info info;
  tls_os_status status = project->os.info(project->os.user, project->root, item->path, &info);
  prj_stamp_of(prj_text_stamp(file), status, &info);
}

static outcome attempt(save *s, const prj_save_lock *lock) {
  spfx_project *project = s->project;
  if (!prj_adopt_documents(project, true)) return SAVE_FAILED;
  gather(s);
  if (!s->items.count) return SAVE_OK;
  outcome result = take_in_all(s);
  if (result == SAVE_OK) result = write_all(s);
  if (result == SAVE_OK) result = check_again(s);
  bool listed = false;
  if (result == SAVE_OK) result = decide(s, lock, &listed);
  bool decided = result == SAVE_OK;
  if (decided) result = place(s, listed);
  // Once the list is there, the temporary files belong to it.
  if (!listed) remove_temporary(s, false);
  if (!decided) return result;
  for (int i = 0; i < s->items.count; i++)
    if (s->items.items[i].placed) settle_item(project, &s->items.items[i]);
  if (listed) settle_list(s, lock);
  project->revision++;
  project->files_changed = true;
  return result;
}

// Whether a settings file has come to belong to a file that is there, which the project may not know yet.
static bool taken_over(spfx_project *project, const char *path) {
  size_t suffix = sizeof(PRJ_SIDECAR_SUFFIX) - 1;
  if (!prj_is_sidecar(path)) return false;
  char base[TLS_PATH_BUFFER];
  SDL_snprintf(base, sizeof(base), "%.*s", (int)(strlen(path) - suffix), path);
  tls_os_info info;
  return prj_owned_sidecar(project, path) ||
         project->os.info(project->os.user, project->root, base, &info) != TLS_OS_NOT_FOUND;
}

static void remove_strays(spfx_project *project) {
  for (int i = 0; i < project->strays.count; i++)
    if (!taken_over(project, project->strays.items[i]))
      project->os.remove_path(project->os.user, project->root, project->strays.items[i]);
  project->strays.count = 0;
  bas_arena_reset(&project->stray_names);
}

bool spfx_project_save(spfx_project *project) {
  spfx_diag diag = {.severity = SPFX_ERROR};
  if (project->read_only) {
    diag.code = "save.read-only";
    bas_report(project->diag, diag, "This project was opened for reading only, so it can't be saved.");
    return false;
  }
  if (spfx_doc_step_open(project->store)) {
    diag.code = "save.step-open";
    diag.hint = "Finish or cancel it first.";
    bas_report(project->diag, diag, "Nothing was saved, because a change is still being made.");
    return false;
  }
  prj_draft_keep(project, PRJ_KEEP_BEFORE_SAVE);
  prj_save_lock lock;
  if (!prj_save_lock_take(project, &lock)) return false;
  outcome result = prj_recover(project, &lock) ? SAVE_AGAIN : SAVE_FAILED;
  for (int i = 0; i < ATTEMPTS && result == SAVE_AGAIN; i++) {
    save s = {.project = project};
    result = attempt(&s, &lock);
    drop_items(&s);
  }
  if (result == SAVE_AGAIN) {
    diag.code = "save.restless";
    diag.hint = "Try again once the other program has finished.";
    bas_report(project->diag, diag, "Nothing was saved, because another program keeps changing these files.");
  }
  if (result == SAVE_OK) remove_strays(project);
  prj_save_lock_drop(project, &lock);
  if (result == SAVE_OK) prj_draft_keep(project, PRJ_KEEP_AFTER_SAVE); // What was kept is saved now.
  return result == SAVE_OK;
}
