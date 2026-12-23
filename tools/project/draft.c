// Unsaved edits across a close, for a program that asks for it: what was not saved is written to the user
// folder and put back when the project is opened again, still unsaved.
//
// Each document is kept with the text it was last saved as, so that what another program changes in between
// is merged with the edits, as it would be while the project is open. The list stays until the edits are
// saved: putting them back a second time changes nothing.
//
// Nothing goes missing without a word. What can neither be put back nor copied stays in the list. What is
// said while closing is too late to be read, so it goes into the list as well and is said again at the next
// open. draft_file.c has the bytes of a list, draft_find.c says which ones belong to a project.
#include "document/model.h"
#include "document/store.h"
#include "project/project.h"

#include <SDL3/SDL.h>

#define COPIED  "A copy of them is in \"%s\"."
#define NO_COPY "No copy could be made either: make sure the project folder can be written to."
#define THEY_STAY                                                                                            \
  "No copy could be made in " PRJ_BACKUP_FOLDER                                                              \
  " either, so they stay in your user folder, and every start "                                              \
  "tries again."

// What this program knows of the lists besides project->draft_hash.
typedef struct kept_state {
  char *root;            // Of the project, for the list. NULL if it can't be told.
  prj_draft waiting;     // Items that can neither be put back nor copied now. They go into every new list.
  prj_draft_names taken; // Lists beside the project's own. They go once that one holds what was in them.
  bool marked;           // This program left the mark in the project folder.
} kept_state;

static const char STATE; // Its address is the key.

static void forget_state(spfx_project *project, void *data) {
  spfx_allocator a = project->allocator;
  kept_state *state = data;
  if (state->root) bas_free(a, state->root, strlen(state->root) + 1);
  prj_draft_free(a, &state->waiting);
  BAS_ARRAY_FREE(a, &state->taken);
  BAS_DELETE(a, state);
}

static bool same_text(const tls_os_data *a, const char *b, size_t size) {
  return a->size == size && (!size || !memcmp(a->bytes, b, size));
}

static bool same_hash(const tls_sha256 *a, const tls_sha256 *b) {
  return !memcmp(a, b, sizeof(*a));
}

// ---- What can't be put back or kept ----

// Puts a copy of an edited text where a person can find it, and says so. Without a path that can be used it
// is named after the document. False if there is no copy, and then `otherwise` says what that means.
static bool set_aside_text(spfx_project *project, spfx_id doc, const char *path, const void *text,
                           size_t size, const char *why, const char *otherwise) {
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

static bool set_aside(spfx_project *project, const prj_draft_item *item, const char *why,
                      const char *otherwise) {
  return set_aside_text(project, item->doc, item->path, item->mine.bytes, item->mine.size, why, otherwise);
}

// Moves an item to those that go into every new list.
static void hold(spfx_project *project, prj_draft_item *item) {
  kept_state *state = prj_attached(project, &STATE);
  BAS_PUSH(project->allocator, &state->waiting.items, *item);
  *item = (prj_draft_item){0};
}

static prj_draft_item make_item(spfx_allocator a, spfx_id doc, const char *type, const char *path,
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
    prj_draft_item old =
        make_item(a, item->doc, item->type, item->path, saved.bytes, saved.size, earlier.bytes, earlier.size);
    if (set_aside(project, &old, "were replaced by newer ones where both changed the same thing", THEY_STAY))
      prj_draft_item_free(a, &old);
    else
      hold(project, &old);
  }
  tls_os_data_free(a, &earlier);
  tls_os_data_free(a, &saved);
  return conflicts < 0 ? "can't be put together with others to the same document" : NULL;
}

// Whether the file of an item is only away, as on another git branch, and nothing can stand in for it: there
// are settings without what they belong to, or another document has the place.
static bool is_away(const spfx_project *project, const prj_draft_item *item) {
  if (!item->based || spfx_store_dirty(project->store, item->doc) || !strcmp(item->path, PRJ_FILE))
    return false;
  const prj_file *file = prj_file_of(project, item->doc);
  if (file) return file->home == PRJ_HOME_SIDECAR && prj_file_missing(file);
  if (prj_home_of(item->path) == PRJ_HOME_SIDECAR) return true;
  const prj_file *other = prj_file_at(project, item->path);
  return other && !prj_file_missing(other) && other->id_written && !other->suspect;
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

static void put_items_back(spfx_project *project, prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++) {
    prj_draft_item *item = &draft->items.items[i];
    if (is_away(project, item)) {
      if (!item->told)
        bas_report(project->diag,
                   (spfx_diag){.severity = SPFX_WARNING,
                               .code = "project.kept-changes",
                               .hint = "They are kept, and come back with the file.",
                               .path = item->path,
                               .asset = item->doc},
                   "%s is gone or another file took its place, and you had unsaved changes to it.",
                   item->path);
      item->told = true;
      hold(project, item);
      continue;
    }
    const char *why = put_back(project, item);
    item->told = false;
    if (why && !set_aside(project, item, why, THEY_STAY)) hold(project, item);
  }
}

// ---- The lists ----

static void leave_out(void *user, const prj_draft_item *item, const char *why) {
  set_aside(user, item, why, NO_COPY);
}

static void count_left(void *user, const prj_draft_item *item, const char *why) {
  (void)item;
  (void)why;
  ++*(int *)user;
}

static bool write_list(spfx_project *project, prj_draft_named *list, const prj_draft *draft) {
  const tls_os *os = &project->os;
  tls_os_data data;
  prj_draft_encode(project->allocator, draft, &data, leave_out, project);
  tls_os_status status = os->make_folders(os->user, project->user_dir, "drafts");
  if (status == TLS_OS_OK) status = tls_os_replace(os, project->user_dir, list->path, data.bytes, data.size);
  if (status == TLS_OS_OK) list->hash = tls_sha256_of(data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  return status == TLS_OS_OK;
}

// Whether a list is still as it was when it was read or written here.
static bool is_unchanged(const spfx_project *project, const prj_draft_named *list) {
  tls_os_data data;
  if (project->os.read_file(project->os.user, project->user_dir, list->path, PRJ_DRAFT_LIMIT,
                            project->allocator, &data) != TLS_OS_OK)
    return false;
  tls_sha256 hash = tls_sha256_of(data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  return same_hash(&hash, &list->hash);
}

// Says what was said at the last close, and takes it out of the list, so that it's not said again. The hash
// is zero afterwards if nothing was left to keep.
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
  if (is_unchanged(project, list) && !draft->items.count) {
    if (os->remove_path(os->user, project->user_dir, list->path) == TLS_OS_OK) list->hash = (tls_sha256){0};
  } else if (is_unchanged(project, list)) {
    int left = 0;
    tls_os_data data;
    prj_draft_encode(project->allocator, draft, &data, count_left, &left);
    if (!left && tls_os_replace(os, project->user_dir, list->path, data.bytes, data.size) == TLS_OS_OK)
      list->hash = tls_sha256_of(data.bytes, data.size);
    tls_os_data_free(project->allocator, &data);
  }
  prj_save_lock_drop(project, &lock);
}

// Copies a list that can't be read and says so with these words. False if there is no copy.
static bool set_list_aside(spfx_project *project, const tls_os_data *data, const char *path,
                           const char *what) {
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
static void restore_list(spfx_project *project, prj_draft_named *list) {
  spfx_allocator a = project->allocator;
  tls_os_data data;
  prj_draft draft;
  tls_os_status status =
      project->os.read_file(project->os.user, project->user_dir, list->path, PRJ_DRAFT_LIMIT, a, &data);
  if (status == TLS_OS_NOT_FOUND) return;
  if (status != TLS_OS_OK) {
    bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "project.kept-changes"},
               "The unsaved changes from last time can't be read: %s. They stay where they are.",
               tls_os_explain(status));
    return;
  }
  list->hash = tls_sha256_of(data.bytes, data.size);
  char id[SPFX_ID_TEXT_SIZE];
  bool whole = prj_draft_decode(a, data.bytes, data.size, &draft);
  spfx_id_format(draft.project, id);
  if (!whole || strncmp(strchr(list->path, '/') + 1, id, strlen(id)) != 0) {
    if (!set_list_aside(project, &data, list->path,
                        "The unsaved changes from last time are damaged and were not put back."))
      list->hash = (tls_sha256){0};
  } else {
    say_notes(project, list, &draft);
    if (!project->focus.value) project->focus = draft.focus;
    put_items_back(project, &draft);
  }
  prj_draft_free(a, &draft);
  tls_os_data_free(a, &data);
}

// ---- A mark in the project folder ----

// When the user folder can't be written, this empty file is what tells the next open that not everything
// could be kept. It holds no words: whoever made the project could have written them. And it carries the
// number of the folder, so that one which came with a download means nothing here.
static bool mark_name(const spfx_project *project, char out[64]) {
  tls_os_info info;
  if (project->os.info(project->os.user, project->root, "", &info) != TLS_OS_OK) return false;
  SDL_snprintf(out, 64, ".spfx/unkept-%016llx", (unsigned long long)info.file);
  return true;
}

static void leave_mark(spfx_project *project, kept_state *state) {
  char name[64];
  const tls_os *os = &project->os;
  if (project->read_only || !mark_name(project, name) ||
      os->make_folders(os->user, project->root, ".spfx") != TLS_OS_OK)
    return;
  state->marked = os->write_file(os->user, project->root, name, "", 0) == TLS_OS_OK;
}

static void remove_mark(const spfx_project *project) {
  char name[64];
  if (!project->read_only && mark_name(project, name))
    project->os.remove_path(project->os.user, project->root, name);
}

static void say_mark(const spfx_project *project) {
  char name[64];
  tls_os_info info;
  if (!mark_name(project, name) ||
      project->os.info(project->os.user, project->root, name, &info) != TLS_OS_OK ||
      info.kind != TLS_KIND_FILE)
    return;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.kept-changes-closing",
                         .hint =
                             "Look for copies of them in " PRJ_BACKUP_FOLDER ", and make sure that your user "
                             "folder can be written to."},
             "When this project was last closed, unsaved changes could not be kept for this start.");
  remove_mark(project);
}

void prj_draft_restore(spfx_project *project) {
  spfx_allocator a = project->allocator;
  kept_state *state = BAS_NEW(a, kept_state);
  state->root = prj_draft_root(project);
  prj_attach(project, &(prj_attachment){.key = &STATE, .data = state, .closing = forget_state});
  say_mark(project);
  char own[PRJ_USER_NAME];
  if (!prj_draft_name(project, false, own)) return;
  prj_draft_names lists;
  prj_draft_find(project, &lists);
  for (int i = 0; i < lists.count; i++) {
    prj_draft_named *list = &lists.items[i];
    restore_list(project, list);
    if (!strcmp(list->path, own))
      project->draft_hash = list->hash;
    else if (!same_hash(&list->hash, &(tls_sha256){0}))
      BAS_PUSH(a, &state->taken, *list);
  }
  BAS_ARRAY_FREE(a, &lists);
  prj_adopt_documents(project, true);
}

// ---- Keeping ----

static void gather_unsaved(spfx_project *project, prj_draft *out) {
  spfx_allocator a = project->allocator;
  spfx_store *store = project->store;
  size_t count = spfx_store_documents(store, NULL, 0);
  spfx_id *docs = BAS_NEW_ARRAY(a, spfx_id, count + 1);
  spfx_store_documents(store, docs, count);
  for (size_t i = 0; i < count; i++) {
    if (!spfx_store_dirty(store, docs[i])) continue;
    const prj_file *file = prj_file_of(project, docs[i]);
    const doc_file *open = doc_file_find(store, docs[i]);
    const char *type = spfx_store_type(store, docs[i]);
    const char *path = file ? file->path : spfx_store_path(store, docs[i]);
    size_t size = 0;
    char *text = spfx_store_write(store, docs[i], &size);
    char normal[TLS_PATH_MAX + 1];
    bool usable = path && !tls_path_normalise(bas_str(path), normal);
    if (!text) {
      set_aside_text(project, docs[i], path, NULL, 0, "can't be kept, because its text can't be written",
                     NO_COPY);
    } else if (!type || !usable) {
      set_aside_text(project, docs[i], path, text, size,
                     usable ? "can't be kept, because what kind of document it is can't be told"
                            : "can't be kept, because its path can't be used",
                     NO_COPY);
    } else {
      prj_draft_item item = make_item(a, docs[i], type, normal, open->saved, open->saved_size, text, size);
      item.conflicted = file && file->conflicted;
      BAS_PUSH(a, &out->items, item);
    }
    spfx_store_free(store, text);
  }
  BAS_FREE_ARRAY(a, docs, count + 1);
}

static bool holds(const prj_draft *draft, const prj_draft_item *item) {
  for (int i = 0; i < draft->items.count; i++) {
    const prj_draft_item *own = &draft->items.items[i];
    if (own->doc.value == item->doc.value &&
        same_text(&own->mine, (const char *)item->mine.bytes, item->mine.size))
      return true;
  }
  return false;
}

// The list another program wrote for this project, which `draft` is about to replace: its edits are copied,
// and what it had to say goes along. False if they could not all be copied, and so the list has to stay.
static bool set_others_aside(spfx_project *project, const tls_os_data *data, const char *path,
                             prj_draft *draft) {
  spfx_allocator a = project->allocator;
  prj_draft other;
  if (!prj_draft_decode(a, data->bytes, data->size, &other))
    return set_list_aside(project, data, path,
                          "The unsaved changes from another window are damaged and were not put back.");
  bool all = true;
  for (int i = 0; i < other.items.count; i++)
    if (!holds(draft, &other.items.items[i]))
      all &= set_aside(project, &other.items.items[i], "from another window were not put back", THEY_STAY);
  for (int i = 0; all && i < other.notes.count; i++) {
    const prj_draft_note *note = &other.notes.items[i];
    prj_draft_note_add(a, draft,
                       &(spfx_diag){.severity = note->severity,
                                    .message = note->what,
                                    .hint = note->hint,
                                    .path = note->path,
                                    .asset = note->doc});
  }
  prj_draft_free(a, &other);
  return all;
}

// Whether another program's list already holds everything that this one would.
static bool covers(spfx_allocator a, const tls_os_data *data, const prj_draft *draft) {
  prj_draft other;
  if (draft->notes.count || !prj_draft_decode(a, data->bytes, data->size, &other)) return false;
  bool all = true;
  for (int i = 0; i < draft->items.count; i++) all &= holds(&other, &draft->items.items[i]);
  prj_draft_free(a, &other);
  return all;
}

static bool is_empty(const prj_draft *draft) {
  return !draft->items.count && !draft->notes.count;
}

// Makes the project's own list say this. False if that can't be, or if another program's list is there that
// has to stay.
static bool keep_in_own(spfx_project *project, const char *path, prj_draft *draft) {
  const tls_os *os = &project->os;
  prj_draft_named own = {.hash = project->draft_hash};
  SDL_strlcpy(own.path, path, sizeof(own.path));
  tls_os_data old;
  tls_os_status status =
      os->read_file(os->user, project->user_dir, path, PRJ_DRAFT_LIMIT, project->allocator, &old);
  tls_sha256 hash = status == TLS_OS_OK ? tls_sha256_of(old.bytes, old.size) : (tls_sha256){0};
  bool foreign = status != TLS_OS_NOT_FOUND && (status != TLS_OS_OK || !same_hash(&hash, &own.hash));
  bool good = true;
  if (is_empty(draft)) {
    if (status == TLS_OS_OK && !foreign)
      good = os->remove_path(os->user, project->user_dir, path) == TLS_OS_OK;
    if (good) project->draft_hash = (tls_sha256){0};
  } else if (!foreign || status != TLS_OS_OK || !covers(project->allocator, &old, draft)) {
    if (foreign)
      good = draft->items.count && status == TLS_OS_OK && set_others_aside(project, &old, path, draft);
    good = good && write_list(project, &own, draft);
    if (good) project->draft_hash = own.hash;
  }
  tls_os_data_free(project->allocator, &old);
  return good;
}

// Removes the lists whose changes are now in another one, or saved.
static void drop_taken(spfx_project *project, kept_state *state) {
  for (int i = 0; i < state->taken.count; i++)
    if (is_unchanged(project, &state->taken.items[i]))
      project->os.remove_path(project->os.user, project->user_dir, state->taken.items[i].path);
  state->taken.count = 0;
}

static bool keep_in_user_folder(spfx_project *project, kept_state *state, prj_draft *draft) {
  prj_draft_named own, beside = {0};
  if (!prj_draft_name(project, false, own.path)) return is_empty(draft);
  prj_save_lock lock;
  bool locked = prj_save_lock_try(project, &lock) == TLS_OS_OK;
  bool kept = locked && keep_in_own(project, own.path, draft);
  if (!kept && !is_empty(draft)) {
    // Under a name that nobody else uses, so that needs no lock.
    kept = prj_draft_name(project, true, beside.path) && write_list(project, &beside, draft);
  } else {
    kept = true;
  }
  if (kept) drop_taken(project, state);
  if (kept && beside.path[0]) BAS_PUSH(project->allocator, &state->taken, beside);
  if (locked) prj_save_lock_drop(project, &lock);
  return kept;
}

// Passes on what is said and writes it down.
typedef struct hearing {
  spfx_project *project;
  spfx_diag_sink outer;
  prj_draft *draft;
} hearing;

static void hear(void *user, const spfx_diag *diag) {
  hearing *h = user;
  if (diag->severity != SPFX_NOTE) prj_draft_note_add(h->project->allocator, h->draft, diag);
  bas_report(h->outer, *diag, "%s", diag->message);
}

void prj_draft_keep(spfx_project *project) {
  if (!project->keeping) return;
  spfx_allocator a = project->allocator;
  kept_state *state = prj_attached(project, &STATE);
  prj_draft unsaved = {0}, draft = {.project = project->id, .focus = project->focus, .root = state->root};
  hearing h = {project, project->outer_diag, &draft};
  project->outer_diag = (spfx_diag_sink){hear, &h};
  gather_unsaved(project, &unsaved);
  // What is unsaved now is newer than what waits, and the last one wins when they are put back.
  for (int i = 0; i < state->waiting.items.count; i++)
    BAS_PUSH(a, &draft.items, state->waiting.items.items[i]);
  for (int i = 0; i < unsaved.items.count; i++) BAS_PUSH(a, &draft.items, unsaved.items.items[i]);
  if (keep_in_user_folder(project, state, &draft)) {
    if (state->marked) remove_mark(project);
    state->marked = false;
  } else { // What waits is still in the list it came from.
    for (int i = 0; i < unsaved.items.count; i++)
      set_aside(project, &unsaved.items.items[i], "can't be written to your user folder", NO_COPY);
    leave_mark(project, state);
  }
  project->outer_diag = h.outer;
  BAS_ARRAY_FREE(a, &draft.items); // The items belong to the two others, the root to the state.
  prj_draft_notes_free(a, &draft);
  prj_draft_free(a, &unsaved);
}

// ---- The document being worked on ----

void spfx_project_set_focus(spfx_project *project, spfx_id doc) {
  project->focus = doc;
}

spfx_id spfx_project_focus(const spfx_project *project) {
  return project->focus;
}
