// Putting one kept item back into its document, still unsaved (draft.c). What another program changed in the
// file meanwhile is merged with it, as it would be while the project is open. What can't be put back is
// copied into the backup folder or waits, and is never dropped without a word.
#include "document/model.h"
#include "document/store.h"
#include "project/draft.h"

#include <SDL3/SDL.h>

#define COPIED "A copy of them is in \"%s\"."

static bool same_text(const tls_os_data *a, const char *b, size_t size) {
  return a->size == size && (!size || !memcmp(a->bytes, b, size));
}

// ---- What can't be put back or kept ----

bool prj_set_aside(spfx_project *project, spfx_id doc, const char *path, const void *text, size_t size,
                   const char *why, const char *otherwise) {
  char normal[TLS_PATH_MAX + 1], id[SPFX_ID_TEXT_SIZE], name[SPFX_ID_TEXT_SIZE + 8];
  char target[PRJ_BACKUP_PATH], hint[PRJ_BACKUP_PATH + sizeof(COPIED)];
  spfx_id_format(doc, id);
  SDL_snprintf(name, sizeof(name), "%s.toml", id);
  bool usable = path && !tls_path_normalise(bas_str(path), normal);
  bool copied = text && !project->read_only &&
                prj_backup_as(project, usable ? normal : name, text, size, target) == TLS_OS_OK;
  if (copied) SDL_snprintf(hint, sizeof(hint), COPIED, target);
  if (!copied && !otherwise) return false;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.kept-changes-aside",
                         .hint = copied ? hint
                                 : text ? otherwise
                                        : "Nothing of them could be written down.",
                         .path = usable ? normal : NULL,
                         .asset = doc},
             "Your unsaved changes to %s %s.", path && *path ? path : id, why);
  return copied;
}

bool prj_set_item_aside(spfx_project *project, const prj_draft_item *item, const char *why,
                        const char *otherwise) {
  return prj_set_aside(project, item->doc, item->path, item->mine.bytes, item->mine.size, why, otherwise);
}

void prj_draft_hold(spfx_project *project, prj_draft_item *item) {
  BAS_PUSH(project->allocator, &prj_draft_state_of(project)->held, *item);
  *item = (prj_draft_item){0};
}

prj_draft_item prj_draft_item_make(spfx_allocator a, spfx_id doc, const char *type, const char *path,
                                   const void *base, size_t base_size, const void *mine, size_t mine_size) {
  prj_draft_item item = {.doc = doc, .based = base_size > 0};
  item.type = (char *)prj_draft_copy(a, type, strlen(type)).bytes;
  item.path = (char *)prj_draft_copy(a, path, strlen(path)).bytes;
  item.base = prj_draft_copy(a, base, base_size);
  item.mine = prj_draft_copy(a, mine, mine_size);
  return item;
}

// ---- Putting back ----

static bool has_type(const spfx_store *store, const prj_draft_item *item) {
  const char *type = spfx_store_type(store, item->doc);
  return type && !strcmp(type, item->type);
}

// Makes a document count as saved the way it is, and returns that text.
static tls_os_data settle(spfx_project *project, spfx_id doc) {
  size_t size;
  char *text = spfx_store_write(project->store, doc, &size);
  tls_os_data out = prj_draft_copy(project->allocator, text, size);
  if (text) spfx_store_saved(project->store, doc, text, size);
  spfx_store_free(project->store, text);
  return out;
}

// Turns a document that has no unsaved changes into the item's. False, with the document as it was, if it
// can't be read.
static bool become(spfx_project *project, const prj_draft_item *item) {
  if (spfx_store_reload(project->store, item->doc, item->mine.bytes, item->mine.size) < 0) return false;
  spfx_store_saved(project->store, item->doc, item->base.bytes, item->base.size);
  return true;
}

// Makes a document say this again, without the item's changes.
static void go_back(spfx_project *project, spfx_id doc, const tls_os_data *text) {
  tls_os_data dropped = settle(project, doc);
  spfx_store_reload(project->store, doc, text->bytes, text->size);
  tls_os_data_free(project->allocator, &dropped);
}

// Another program has changed the file since: that is taken in as it is while a project is open.
static bool take_in(spfx_project *project, prj_file *file, const prj_draft_item *item,
                    const tls_os_data *disk) {
  file->hash = tls_sha256_of(item->base.bytes, item->base.size);
  prj_take taken = prj_take_in(project, file, disk->bytes, disk->size);
  if (taken == PRJ_TAKE_DAMAGED || taken == PRJ_TAKE_LATER) return false;
  // The file had the edits already, for example from a save that a crash cut off.
  if (!spfx_store_dirty(project->store, item->doc)) return true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.kept-changes",
                         .hint = taken == PRJ_TAKE_CONFLICT
                                     ? "Where both changed the same thing, yours is kept, and saving puts a "
                                       "copy of the other one in " PRJ_BACKUP_FOLDER "."
                                     : "Look it over, then save.",
                         .path = file->path,
                         .asset = item->doc},
             "Another program changed %s while you had unsaved changes to it. Both are in it now.",
             file->path);
  return true;
}

// Puts the item into the open document of a file that is there.
static bool merge_into(spfx_project *project, prj_file *file, const prj_draft_item *item) {
  const doc_file *open = doc_file_find(project->store, item->doc);
  tls_os_data disk = prj_draft_copy(project->allocator, open->saved, open->saved_size);
  tls_sha256 was = file->hash;
  bool conflicted = file->conflicted;
  // Settings may have lost their own file while the picture they belong to is there.
  bool absent = !prj_text_stamp(file)->there && !prj_left_sidecar(file);
  bool good = become(project, item), same = same_text(&item->base, (const char *)disk.bytes, disk.size);
  if (good && same && item->conflicted) // Said while the project was open, but maybe in a window nobody saw.
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes",
                           .hint = "Saving puts a copy of the other version in " PRJ_BACKUP_FOLDER ".",
                           .path = file->path,
                           .asset = item->doc},
               "Another program changed %s in the same place as your unsaved changes. Yours are kept.",
               file->path);
  if (good && !same) {
    if (absent)
      bas_report(
          project->diag,
          (spfx_diag){.severity = SPFX_WARNING,
                      .code = "project.kept-changes",
                      .hint = "Saving writes them again.",
                      .path = file->path,
                      .asset = item->doc},
          "Another program removed the settings of %s, which you had unsaved changes to. They are here "
          "with them.",
          file->path);
    else
      good = take_in(project, file, item, &disk);
    if (!good) {
      go_back(project, item->doc, &disk);
      file->refused = (tls_sha256){0};
    }
  }
  file->hash = was; // It is still the same text that is on disk, or none for settings left at an old place.
  file->conflicted = good ? file->conflicted || item->conflicted : conflicted;
  tls_os_data_free(project->allocator, &disk);
  return good;
}

typedef enum absence {
  ABSENT_NOT = 0,
  ABSENT_AWAY, // As on another git branch.
  ABSENT_UNREADABLE
} absence;

// Whether the file of an item is only away for a while, and nothing can stand in for it: it can't be read
// right now, there are settings without what they belong to, or another document has the place.
static absence absence_of(const spfx_project *project, const prj_draft_item *item) {
  if (!strcmp(item->path, PRJ_FILE)) return ABSENT_NOT;
  const prj_file *file = prj_file_of(project, item->doc), *other = prj_file_at(project, item->path);
  bool taken = other && !prj_file_missing(other);
  // Which document an unreadable file holds isn't known, so it may well be this one.
  if ((!file || prj_file_missing(file)) && taken && other->problem == PRJ_UNREADABLE)
    return ABSENT_UNREADABLE;
  bool away = false;
  if (file)
    away = file->home == PRJ_HOME_SIDECAR && prj_file_missing(file);
  else
    away = prj_home_of(item->path) == PRJ_HOME_SIDECAR || (taken && other->id_written && !other->suspect);
  return item->based && away ? ABSENT_AWAY : ABSENT_NOT;
}

bool prj_draft_unread(spfx_project *project, const prj_draft_item *item) {
  const prj_file *file = prj_file_of(project, item->doc);
  char path[TLS_PATH_BUFFER];
  tls_os_data text;
  if (!file || prj_file_missing(file) || spfx_store_state(project->store, item->doc) != SPFX_DOC_NONE)
    return false;
  tls_os_status status = project->os.read_file(project->os.user, project->root, prj_text_path(file, path),
                                               PRJ_MAX_TEXT, project->allocator, &text);
  tls_os_data_free(project->allocator, &text);
  return status != TLS_OS_OK && status != TLS_OS_NOT_FOUND;
}

// NULL, or why it can't be put back.
static const char *put_back(spfx_project *project, const prj_draft_item *item) {
  spfx_store *store = project->store;
  prj_file *file = prj_file_of(project, item->doc);
  if (file && file->problem != PRJ_FINE) return "can't be put back, because of a problem with that file";
  if (file && !prj_file_missing(file)) {
    if (!prj_load(project, item->doc) || spfx_store_state(store, item->doc) != SPFX_DOC_OK ||
        !has_type(store, item))
      return "can't be put back, because the file can't be read as what it was";
    const doc_file *open = doc_file_find(store, item->doc);
    if (same_text(&item->mine, open->saved, open->saved_size)) return NULL; // Saved meanwhile.
    // An empty script is a file that says as little as none.
    if (!item->based && open->saved_size)
      return "can't be put back, because another program has made that file since";
    return merge_into(project, file, item) ? NULL : "can't be put together with what the file says now";
  }
  // Its document was never saved, or another program has removed the file.
  if (file && file->home == PRJ_HOME_SIDECAR) return "can't be put back, because the file is gone";
  if (!file && prj_new_path_fault(project, item->path, item->doc))
    return "can't be put back, because there is something else at that path now";
  const char *path = file ? file->path : item->path;
  spfx_id loaded = spfx_store_load(store, path, item->doc, item->mine.bytes, item->mine.size);
  if (loaded.value != item->doc.value || spfx_store_state(store, loaded) != SPFX_DOC_OK ||
      !has_type(store, item)) {
    if (loaded.value && spfx_store_state(store, loaded) == SPFX_DOC_OK)
      spfx_store_saved(store, loaded, item->mine.bytes, item->mine.size);
    if (loaded.value) spfx_store_removed(store, loaded);
    return "can't be read any more";
  }
  // What it was based on stays known, so that the edits can be merged if the file comes back.
  if (item->based)
    spfx_store_saved(store, loaded, item->base.bytes, item->base.size);
  else
    doc_file_set_never_saved(store, doc_file_find(store, loaded));
  if (file)
    file->known = true;
  else
    prj_adopt_documents(project, true); // So that the next one can't take its place.
  if (item->based)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes",
                           .hint = "Saving writes it again.",
                           .path = path,
                           .asset = item->doc},
               "Another program removed %s, which you had unsaved changes to. It is here with them.", path);
  return NULL;
}

static void wait_for_file(spfx_project *project, prj_draft_item *item, absence why) {
  bool unreadable = why == ABSENT_UNREADABLE;
  if (!item->told)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes",
                           .hint = unreadable
                                       ? "They are kept, and come back as soon as it can be read. Check "
                                         "that you may open it and that no other program holds it."
                                       : "They are kept, and come back with the file.",
                           .path = item->path,
                           .asset = item->doc},
               unreadable ? "%s can't be read right now, and you had unsaved changes to it."
                          : "%s is gone or another file took its place, and you had unsaved changes to it.",
               item->path);
  item->told = true;
  prj_draft_hold(project, item);
}

bool prj_draft_put_back(spfx_project *project, prj_draft_item *item) {
  absence why = absence_of(project, item);
  const char *fault = why ? NULL : put_back(project, item);
  if (fault && prj_draft_unread(project, item)) {
    why = ABSENT_UNREADABLE;
    prj_draft_state_of(project)->waiting_unread = true;
  }
  if (why) {
    wait_for_file(project, item, why);
    return false;
  }
  item->told = false;
  if (fault && !prj_set_item_aside(project, item, fault, PRJ_THEY_STAY)) prj_draft_hold(project, item);
  return !fault;
}
