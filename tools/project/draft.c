// Unsaved edits across a close, for a program that asks for it: what was not saved is written to the user
// folder and put back when the project is opened again, still unsaved.
//
// Each document is kept with the text it was last saved as, so that what another program changes in between
// is merged with the edits, as it would be while the project is open. The list stays until the edits are
// saved: putting them back a second time changes nothing.
//
// Nothing goes missing without a word. What can neither be put back nor copied stays in the list. What is
// said while closing is too late to be read, so it goes into the list as well and is said again at the next
// open. draft_keep.c writes the lists, draft_file.c has their bytes, and draft_find.c says which ones belong
// to a project.
#include "project/draft.h"
#include "document/model.h"
#include "document/store.h"

#include <SDL3/SDL.h>

#define COPIED "A copy of them is in \"%s\"."

static const char STATE; // Its address is the key.

prj_draft_state *prj_draft_state_of(const spfx_project *project) {
  return prj_attached(project, &STATE);
}

static void forget_state(spfx_project *project, void *data) {
  spfx_allocator a = project->allocator;
  prj_draft_state *state = data;
  if (state->root) bas_free(a, state->root, strlen(state->root) + 1);
  prj_draft_free(a, &state->waiting);
  prj_draft_free(a, &state->carried);
  BAS_ARRAY_FREE(a, &state->put_back);
  BAS_ARRAY_FREE(a, &state->taken);
  BAS_ARRAY_FREE(a, &state->known);
  BAS_ARRAY_FREE(a, &state->sources);
  BAS_ARRAY_FREE(a, &state->origins);
  BAS_DELETE(a, state);
}

static bool same_text(const tls_os_data *a, const char *b, size_t size) {
  return a->size == size && (!size || !memcmp(a->bytes, b, size));
}

static bool is_zero(const tls_sha256 *hash) {
  return !memcmp(hash, &(tls_sha256){0}, sizeof(*hash));
}

void prj_draft_know(spfx_project *project, const tls_sha256 *hash) {
  prj_hash_add(project->allocator, &prj_draft_state_of(project)->known, hash);
}

void prj_draft_note_put_back(spfx_project *project, spfx_id doc, const void *text, size_t size) {
  prj_put_back note = {.doc = doc, .text = tls_sha256_of(text, size)};
  BAS_PUSH(project->allocator, &prj_draft_state_of(project)->put_back, note);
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

// Moves an item to those that go into every new list.
static void hold(spfx_project *project, prj_draft_item *item) {
  BAS_PUSH(project->allocator, &prj_draft_state_of(project)->waiting.items, *item);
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
  bool good = become(project, item);
  if (good && !same_text(&item->base, (const char *)disk.bytes, disk.size)) {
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
  file->hash = was; // It is still the same text that is on disk.
  file->conflicted = good ? file->conflicted || item->conflicted : conflicted;
  tls_os_data_free(project->allocator, &disk);
  return good;
}

// Puts the item into a document that got unsaved changes from an earlier one. Where both changed the same
// thing, this one is newer.
static const char *join(spfx_project *project, const prj_draft_item *item) {
  spfx_store *store = project->store;
  spfx_allocator a = project->allocator;
  if (!has_type(store, item)) return "can't be put together with others to the same document";
  const doc_file *open = doc_file_find(store, item->doc);
  tls_os_data saved = prj_draft_copy(a, open->saved, open->saved_size);
  tls_os_data earlier = settle(project, item->doc);
  int conflicts = 0;
  if (!same_text(&item->mine, (const char *)earlier.bytes, earlier.size)) {
    bool there = become(project, item);
    conflicts = there ? spfx_store_reload(store, item->doc, earlier.bytes, earlier.size) : -1;
    if (there && conflicts < 0) go_back(project, item->doc, &earlier);
  }
  spfx_store_saved(store, item->doc, saved.bytes, saved.size);
  prj_file *file = prj_file_of(project, item->doc);
  if (file && conflicts >= 0) file->conflicted |= item->conflicted;
  if (conflicts > 0) {
    prj_draft_item old = prj_draft_item_make(a, item->doc, item->type, item->path, saved.bytes, saved.size,
                                             earlier.bytes, earlier.size);
    if (prj_set_item_aside(project, &old, "were replaced by newer ones where both changed the same thing",
                           PRJ_THEY_STAY))
      prj_draft_item_free(a, &old);
    else
      hold(project, &old);
  }
  tls_os_data_free(a, &earlier);
  tls_os_data_free(a, &saved);
  return conflicts < 0 ? "can't be put together with others to the same document" : NULL;
}

typedef enum absence {
  ABSENT_NOT = 0,
  ABSENT_AWAY, // As on another git branch.
  ABSENT_UNREADABLE
} absence;

// Whether the file of an item is only away for a while, and nothing can stand in for it: it can't be read
// right now, there are settings without what they belong to, or another document has the place.
static absence absence_of(const spfx_project *project, const prj_draft_item *item) {
  if (spfx_store_dirty(project->store, item->doc) || !strcmp(item->path, PRJ_FILE)) return ABSENT_NOT;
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

// Whether the project knows the file of an item but can't read it now, although it could when it was found.
static bool is_unread(spfx_project *project, const prj_draft_item *item) {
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
  if (spfx_store_dirty(store, item->doc)) return join(project, item);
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
  spfx_store_saved(store, loaded, item->base.bytes, item->base.size);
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
  hold(project, item);
}

// Puts an item back, or else copies it or lets it wait. True if it is back.
static bool restore_item(spfx_project *project, prj_draft_item *item) {
  absence why = absence_of(project, item);
  const char *fault = why ? NULL : put_back(project, item);
  if (fault && is_unread(project, item)) {
    why = ABSENT_UNREADABLE;
    prj_draft_state_of(project)->waiting_unread = true;
  }
  if (why) {
    wait_for_file(project, item, why);
    return false;
  }
  item->told = false;
  if (fault && !prj_set_item_aside(project, item, fault, PRJ_THEY_STAY)) hold(project, item);
  return !fault;
}

// ---- While the project is open ----

enum { UNREAD_AGAIN_MS = 500 }; // Between two tries to read a file that another program holds.

// A number that changes when something about the files does that items wait for.
static uint64_t look_at_waiting(const spfx_project *project, const prj_draft *waiting) {
  const prj_file none = {0};
  uint64_t seen = 0;
  for (int i = 0; i < waiting->items.count; i++) {
    const prj_draft_item *item = &waiting->items.items[i];
    const prj_file *file = prj_file_of(project, item->doc);
    if (!file) file = prj_file_at(project, item->path);
    if (!file) file = &none;
    const uint64_t facts[] = {seen,
                              item->doc.value,
                              file->id.value,
                              file->problem,
                              file->main.there,
                              file->main.file,
                              file->main.size,
                              (uint64_t)file->main.modified_ns,
                              file->sidecar.there,
                              file->sidecar.file,
                              file->sidecar.size,
                              (uint64_t)file->sidecar.modified_ns};
    seen = bas_hash_str((spfx_str){(const char *)facts, sizeof(facts)});
  }
  return seen;
}

// Puts a waiting item back into an open project. What was edited here meanwhile is newer, so it is taken out
// and put on top again.
static void bring_back(spfx_project *project, prj_draft_item *item) {
  spfx_allocator a = project->allocator;
  spfx_store *store = project->store;
  const prj_file *file = prj_file_of(project, item->doc);
  const doc_file *open = doc_file_find(store, item->doc);
  bool edited = spfx_store_dirty(store, item->doc), unread = is_unread(project, item);
  if (unread) prj_draft_state_of(project)->waiting_unread = true;
  if (unread || (edited && (!open->saved || !file || prj_file_missing(file)))) {
    hold(project, item);
    return;
  }
  prj_draft_item newer = {0};
  size_t size = 0;
  if (edited) {
    char *text = spfx_store_write(store, item->doc, &size);
    newer = prj_draft_item_make(a, item->doc, spfx_store_type(store, item->doc), file->path, open->saved,
                                open->saved_size, text, size);
    newer.conflicted = file->conflicted;
    spfx_store_free(store, text);
    go_back(project, item->doc, &newer.base);
  }
  spfx_id doc = item->doc;
  bool back = restore_item(project, item);
  if (edited) {
    restore_item(project, &newer);
    prj_draft_item_free(a, &newer);
  }
  if (!back) return;
  char *text = edited ? NULL : spfx_store_write(store, doc, &size);
  if (text) prj_draft_note_put_back(project, doc, text, size);
  spfx_store_free(store, text);
  prj_event(project, SPFX_PROJECT_RELOADED, doc);
  const char *path = spfx_store_path(store, doc);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_NOTE,
                         .code = "project.kept-changes",
                         .hint = "Look them over, then save.",
                         .path = path,
                         .asset = doc},
             "Your unsaved changes to %s are back.", path ? path : "a document");
}

// Edits that wait come back as soon as their file does.
static void try_waiting(spfx_project *project, void *data) {
  prj_draft_state *state = data;
  if (!state->waiting.items.count || spfx_doc_step_open(project->store)) return;
  uint64_t seen = look_at_waiting(project, &state->waiting), now = project->os.clock_ns(project->os.user);
  bool again = state->waiting_unread && now - state->waiting_tried_ns >= (uint64_t)UNREAD_AGAIN_MS * 1000000;
  if (seen == state->waiting_seen && !again) return;
  prj_draft tried = state->waiting;
  state->waiting = (prj_draft){0};
  state->waiting_unread = false;
  for (int i = 0; i < tried.items.count; i++) bring_back(project, &tried.items.items[i]);
  prj_draft_free(project->allocator, &tried);
  state->waiting_seen = look_at_waiting(project, &state->waiting);
  state->waiting_tried_ns = now;
}

// ---- The lists ----

static void count_left(void *user, const prj_draft_item *item, const char *why) {
  (void)item;
  (void)why;
  ++*(int *)user;
}

tls_os_status prj_draft_unchanged(const spfx_project *project, const prj_draft_named *list) {
  tls_os_data data;
  tls_os_status status = project->os.read_file(project->os.user, project->user_dir, list->path,
                                               PRJ_DRAFT_LIMIT, project->allocator, &data);
  if (status != TLS_OS_OK) return status;
  tls_sha256 hash = tls_sha256_of(data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  return memcmp(&hash, &list->hash, sizeof(hash)) != 0 ? TLS_OS_NOT_FOUND : TLS_OS_OK;
}

// Says what was said at the last close, and takes it out of the list, so that it's not said again.
static void say_notes(spfx_project *project, prj_draft_named *list, prj_draft *draft) {
  if (!draft->notes.count) return;
  for (int i = 0; i < draft->notes.count; i++) {
    const prj_draft_note *note = &draft->notes.items[i];
    bas_report(project->diag,
               (spfx_diag){.severity = note->severity,
                           .code = "project.kept-changes-closing",
                           .hint = *note->hint ? note->hint : NULL,
                           .path = *note->path ? note->path : NULL,
                           .asset = note->doc},
               "When this project was last closed: %s", note->what);
  }
  prj_draft_notes_free(project->allocator, draft);
  prj_save_lock lock;
  if (prj_save_lock_try(project, &lock) != TLS_OS_OK) return;
  const tls_os *os = &project->os;
  if (prj_draft_unchanged(project, list) == TLS_OS_OK) {
    int left = 0;
    tls_os_data data;
    prj_draft_encode(project->allocator, draft, &data, count_left, &left);
    if (!left && tls_os_replace(os, project->user_dir, list->path, data.bytes, data.size) == TLS_OS_OK)
      list->hash = tls_sha256_of(data.bytes, data.size);
    tls_os_data_free(project->allocator, &data);
  }
  prj_save_lock_drop(project, &lock);
}

bool prj_set_list_aside(spfx_project *project, const tls_os_data *data, const char *path, const char *what) {
  char target[PRJ_BACKUP_PATH], hint[PRJ_BACKUP_PATH + 64];
  bool copied = !project->read_only &&
                prj_backup_as(project, "unsaved.draft", data->bytes, data->size, target) == TLS_OS_OK;
  if (copied)
    SDL_snprintf(hint, sizeof(hint), "A copy of the file is in \"%s\".", target);
  else
    SDL_snprintf(hint, sizeof(hint), "The file stays in your user folder as \"%s\".", path);
  bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "project.kept-changes", .hint = hint},
             "%s", what);
  return copied;
}

// Puts back what one list holds. Its hash is zero afterwards if it is not to be replaced or removed.
static void restore_list(spfx_project *project, prj_draft_state *state, prj_draft_named *list) {
  spfx_allocator a = project->allocator;
  tls_os_data data;
  prj_draft draft;
  tls_os_status status =
      project->os.read_file(project->os.user, project->user_dir, list->path, PRJ_DRAFT_LIMIT, a, &data);
  list->hash = (tls_sha256){0};
  if (status == TLS_OS_NOT_FOUND) return;
  if (status != TLS_OS_OK) {
    bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "project.kept-changes"},
               "The unsaved changes from last time can't be read: %s. They stay where they are.",
               tls_os_explain(status));
    return;
  }
  char id[SPFX_ID_TEXT_SIZE];
  bool whole = prj_draft_decode(a, data.bytes, data.size, &draft);
  spfx_id_format(draft.project, id);
  if (!whole || strncmp(strchr(list->path, '/') + 1, id, strlen(id)) != 0) {
    if (prj_set_list_aside(project, &data, list->path,
                           "The unsaved changes from last time are damaged and were not put back."))
      list->hash = tls_sha256_of(data.bytes, data.size);
  } else {
    list->hash = tls_sha256_of(data.bytes, data.size);
    for (int i = 0; i < draft.contains.count; i++) prj_draft_know(project, &draft.contains.items[i]);
    prj_draft_know(project, &list->hash);
    say_notes(project, list, &draft);
    if (!draft.items.count) state->empty = list->hash;
    if (!project->focus.value) project->focus = draft.focus;
    for (int i = 0; i < draft.items.count; i++) restore_item(project, &draft.items.items[i]);
  }
  prj_draft_free(a, &draft);
  tls_os_data_free(a, &data);
}

// Everything unsaved is from the lists now.
static void note_all_put_back(spfx_project *project, const prj_draft_state *state) {
  spfx_store *store = project->store;
  for (int i = 0; i < state->waiting.items.count; i++) {
    const prj_draft_item *item = &state->waiting.items.items[i];
    prj_draft_note_put_back(project, item->doc, item->mine.bytes, item->mine.size);
  }
  size_t count = spfx_store_documents(store, NULL, 0);
  spfx_id *docs = BAS_NEW_ARRAY(project->allocator, spfx_id, count + 1);
  spfx_store_documents(store, docs, count);
  for (size_t i = 0; i < count; i++) {
    size_t size;
    char *text = spfx_store_dirty(store, docs[i]) ? spfx_store_write(store, docs[i], &size) : NULL;
    if (text) prj_draft_note_put_back(project, docs[i], text, size);
    spfx_store_free(store, text);
  }
  BAS_FREE_ARRAY(project->allocator, docs, count + 1);
}

void prj_draft_restore(spfx_project *project) {
  spfx_allocator a = project->allocator;
  prj_draft_state *state = BAS_NEW(a, prj_draft_state);
  state->root = prj_draft_root(project);
  prj_attach(project, &(prj_attachment){
                          .key = &STATE, .data = state, .updated = try_waiting, .closing = forget_state});
  prj_draft_say_mark(project);
  if (!prj_draft_name(project, state->root, false, state->own)) {
    state->own[0] = 0;
    return;
  }
  prj_draft_names lists;
  prj_draft_find(project, state->own, &lists);
  for (int i = 0; i < lists.count; i++) {
    prj_draft_named *list = &lists.items[i];
    if (!list->contained) restore_list(project, state, list);
    if (is_zero(&list->hash)) continue;
    prj_draft_know(project, &list->hash);
    if (!list->contained) {
      prj_hash_add(a, &state->sources, &list->hash);
      prj_hash_add(a, &state->origins, &list->hash);
    }
    if (strcmp(list->path, state->own) != 0) BAS_PUSH(a, &state->taken, *list);
  }
  BAS_ARRAY_FREE(a, &lists);
  prj_adopt_documents(project, true);
  note_all_put_back(project, state);
  state->waiting_seen = look_at_waiting(project, &state->waiting);
  state->waiting_tried_ns = project->os.clock_ns(project->os.user);
}

// ---- The document being worked on ----

void spfx_project_set_focus(spfx_project *project, spfx_id doc) {
  project->focus = doc;
}

spfx_id spfx_project_focus(const spfx_project *project) {
  return project->focus;
}
