// Writing down what is unsaved, at each close and after each save, for the next open (draft.c).
//
// All of it goes into the project's own list. Another window may have written that one meanwhile: what it
// says of documents that nobody touched here is newer and goes along, and only where both worked on the same
// document is the other one's copied into the backup folder. Each list names those it says everything about,
// so that one which can't be removed counts for nothing at the next open instead of bringing old edits back.
#include "document/model.h"
#include "document/store.h"
#include "project/draft.h"

#include <SDL3/SDL.h>

// ---- A mark in the project folder ----

// When the user folder can't be written, this empty file is what tells the next open that not everything
// could be kept. It holds no words: whoever made the project could have written them. And it carries the
// number of the folder, so that one which came with a download means nothing here.
static bool mark_name(const spfx_project *project, char out[64]) {
  SDL_snprintf(out, 64, ".spfx/unkept-%016llx", (unsigned long long)project->number);
  return prj_in_place(project);
}

static void leave_mark(spfx_project *project, prj_draft_state *state) {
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

void prj_draft_say_mark(const spfx_project *project) {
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

// ---- What is unsaved ----

// What one call of prj_draft_keep writes.
typedef struct keeping {
  spfx_project *project;
  prj_draft_state *state;
  spfx_diag_sink outer;
  prj_draft draft;   // Its items belong to the state and to the ones below, its root to the state.
  prj_draft unsaved; // Of this window.
  prj_draft other;   // The list that another window has written meanwhile.
  prj_draft coming;  // The items that `draft` takes from it.
  bool newer;        // It is newer than what was put back here and not touched since.
  bool named;        // A list was written, so that all older ones count for nothing.
} keeping;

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
      prj_set_aside(project, docs[i], path, NULL, 0, "can't be kept, because its text can't be written",
                    PRJ_NO_COPY);
    } else if (!type || !usable) {
      prj_set_aside(project, docs[i], path, text, size,
                    usable ? "can't be kept, because what kind of document it is can't be told"
                           : "can't be kept, because its path can't be used",
                    PRJ_NO_COPY);
    } else {
      prj_draft_item item =
          prj_draft_item_make(a, docs[i], type, normal, open->saved, open->saved_size, text, size);
      item.conflicted = file && file->conflicted;
      BAS_PUSH(a, &out->items, item);
    }
    spfx_store_free(store, text);
  }
  BAS_FREE_ARRAY(a, docs, count + 1);
}

// ---- Writing ----

static void leave_out(void *user, const prj_draft_item *item, const char *why) {
  prj_set_item_aside(user, item, why, PRJ_NO_COPY);
}

static bool write_list(keeping *k, prj_draft *draft, const char *path, tls_sha256 *hash) {
  spfx_project *project = k->project;
  prj_draft_state *state = k->state;
  const tls_os *os = &project->os;
  spfx_allocator a = project->allocator;
  // At the end, because only the last ones are written: those that may still be on disk.
  for (int i = 0; i < state->sources.count; i++) prj_draft_know(project, &state->sources.items[i]);
  for (int i = 0; i < state->taken.count; i++) prj_draft_know(project, &state->taken.items[i].hash);
  tls_os_data data;
  draft->contains = state->known;
  prj_draft_encode(a, draft, &data, leave_out, project);
  draft->contains = (prj_hashes){0};
  tls_os_status status = os->make_folders(os->user, project->user_dir, "drafts");
  if (status == TLS_OS_OK) status = tls_os_replace(os, project->user_dir, path, data.bytes, data.size);
  *hash = tls_sha256_of(data.bytes, data.size);
  tls_os_data_free(a, &data);
  prj_draft_know(project, hash); // It may be there even if that failed.
  if (status != TLS_OS_OK) return false;
  state->sources.count = 0;
  prj_hash_add(a, &state->sources, hash);
  if (!draft->items.count) state->empty = *hash;
  k->named = true;
  return true;
}

// Under a name that nobody else uses, so that needs no lock.
static bool write_beside(keeping *k, prj_draft *draft, prj_draft_named *out) {
  *out = (prj_draft_named){0};
  return prj_draft_name(k->project, k->state->root, true, out->path) &&
         write_list(k, draft, out->path, &out->hash);
}

static bool is_empty(const prj_draft *draft) {
  return !draft->items.count && !draft->notes.count;
}

// ---- The list of another window ----

static bool same_text(const prj_draft_item *a, const prj_draft_item *b) {
  return a->mine.size == b->mine.size &&
         (!a->mine.size || !memcmp(a->mine.bytes, b->mine.bytes, a->mine.size));
}

// The last item of a document, which is the newest. NULL if there is none.
static const prj_draft_item *item_of(const prj_draft *draft, spfx_id doc) {
  for (int i = draft->items.count; i-- > 0;)
    if (draft->items.items[i].doc.value == doc.value) return &draft->items.items[i];
  return NULL;
}

// Whether the item says what was put back here from a list. With `still`, only if it was left at that.
static bool was_put_back(const prj_draft_state *state, const prj_draft_item *item, bool still) {
  tls_sha256 hash = tls_sha256_of(item->mine.bytes, item->mine.size);
  for (int i = 0; i < state->put_back.count; i++) {
    const prj_put_back *note = &state->put_back.items[i];
    if (note->doc.value == item->doc.value && !(still && note->settled) &&
        !memcmp(&note->text, &hash, sizeof(hash)))
      return true;
  }
  return false;
}

static bool contains_all(const prj_draft *draft, const prj_hashes *lists) {
  for (int i = 0; i < lists->count; i++)
    if (!prj_hash_in(&draft->contains, &lists->items[i])) return false;
  return true;
}

typedef enum other_list {
  OTHER_STAYS, // It says everything that this window would.
  OTHER_GOES,  // What it says is in the draft now, or copied.
  OTHER_BLOCKS // Something of it could not be copied, so it may not be replaced.
} other_list;

// Puts the draft together with the list that another window has written since.
static other_list take_over(keeping *k, const tls_os_data *data) {
  spfx_project *project = k->project;
  prj_draft_state *state = k->state;
  spfx_allocator a = project->allocator;
  prj_draft *draft = &k->draft, *other = &k->other;
  if (!prj_draft_decode(a, data->bytes, data->size, other))
    return prj_set_list_aside(project, data, state->own,
                              "The unsaved changes from another window are damaged and were not put back.")
               ? OTHER_GOES
               : OTHER_BLOCKS;
  // Whoever wrote it had the edits that were put back here, so it is newer than those that nobody touched.
  k->newer = contains_all(other, &state->sources);
  bool same_start = state->origins.count && contains_all(other, &state->origins);
  bool over = false, copied = true;
  for (int i = 0; i < other->items.count; i++) {
    prj_draft_item *item = &other->items.items[i];
    const prj_draft_item *mine = item_of(draft, item->doc);
    // What was only put back there too is older than what became of it here.
    bool old = same_start && was_put_back(state, item, false);
    if (mine ? k->newer && was_put_back(state, mine, true) : !old) {
      BAS_PUSH(a, &k->coming.items, *item);
      *item = (prj_draft_item){0};
    } else if (!mine || !same_text(mine, item)) {
      over = true;
      if (!old)
        copied &= prj_set_item_aside(project, item, "from another window were not put back", PRJ_THEY_STAY);
    }
  }
  int kept = 0;
  for (int i = 0; i < draft->items.count; i++)
    if (!k->newer || !was_put_back(state, &draft->items.items[i], true))
      draft->items.items[kept++] = draft->items.items[i];
  draft->items.count = kept;
  if (!copied) return OTHER_BLOCKS;
  bool covered = !over && !draft->notes.count;
  for (int i = 0; i < draft->items.count && covered; i++) {
    const prj_draft_item *item = item_of(other, draft->items.items[i].doc);
    covered = item && same_text(item, &draft->items.items[i]);
  }
  if (covered) return OTHER_STAYS;
  for (int i = 0; i < k->coming.items.count; i++) BAS_PUSH(a, &draft->items, k->coming.items.items[i]);
  for (int i = 0; i < other->notes.count; i++) {
    const prj_draft_note *note = &other->notes.items[i];
    prj_draft_note_add(a, draft,
                       &(spfx_diag){.severity = note->severity,
                                    .message = note->what,
                                    .hint = note->hint,
                                    .path = note->path,
                                    .asset = note->doc});
  }
  return OTHER_GOES;
}

static void drop_untouched(const keeping *k, prj_draft *from) {
  int kept = 0;
  for (int i = 0; i < from->items.count; i++) {
    prj_draft_item *item = &from->items.items[i];
    if (was_put_back(k->state, item, true))
      prj_draft_item_free(k->project->allocator, item);
    else
      from->items.items[kept++] = *item;
  }
  from->items.count = kept;
}

// The other window's items are in this one's list now, so they go into every later one too, in place of the
// older ones to the same documents.
static void carry_on(keeping *k) {
  if (k->newer) {
    drop_untouched(k, &k->state->waiting);
    drop_untouched(k, &k->state->carried);
  }
  for (int i = 0; i < k->coming.items.count; i++) {
    const prj_draft_item *item = &k->coming.items.items[i];
    prj_draft_note_put_back(k->project, item->doc, item->mine.bytes, item->mine.size);
    BAS_PUSH(k->project->allocator, &k->state->carried.items, *item);
  }
  k->coming.items.count = 0;
}

// ---- The project's own list ----

// The hash of the project's own list. False if there is none that could be read.
static bool read_own(const keeping *k, tls_os_data *data, tls_sha256 *hash, tls_os_status *status) {
  const spfx_project *project = k->project;
  *status = project->os.read_file(project->os.user, project->user_dir, k->state->own, PRJ_DRAFT_LIMIT,
                                  project->allocator, data);
  if (*status == TLS_OS_OK) *hash = tls_sha256_of(data->bytes, data->size);
  return *status == TLS_OS_OK;
}

// Makes the project's own list say this. False if that can't be, or if another program's list is there that
// has to stay.
static bool keep_in_own(keeping *k) {
  spfx_project *project = k->project;
  prj_draft_state *state = k->state;
  const tls_os *os = &project->os;
  tls_os_data old;
  tls_sha256 hash;
  tls_os_status status;
  bool there = read_own(k, &old, &hash, &status);
  if (!there && status != TLS_OS_NOT_FOUND) return false;
  if (there && !prj_hash_in(&state->known, &hash)) {
    other_list what = take_over(k, &old);
    if (what == OTHER_GOES) prj_draft_know(project, &hash);
    if (what != OTHER_GOES) {
      tls_os_data_free(project->allocator, &old);
      return what == OTHER_STAYS;
    }
  }
  tls_os_data_free(project->allocator, &old);
  if (is_empty(&k->draft)) {
    // If that fails, whoever called this finds it still there.
    if (there) os->remove_path(os->user, project->user_dir, state->own);
    return true;
  }
  if (!write_list(k, &k->draft, state->own, &hash)) return false;
  carry_on(k);
  return true;
}

// Removes the lists beside the project's own whose edits are now in another one, or saved. Those that can't
// be removed stay in mind.
static void drop_taken(const keeping *k) {
  const spfx_project *project = k->project;
  const tls_os *os = &project->os;
  prj_draft_names *taken = &k->state->taken;
  int kept = 0;
  for (int i = 0; i < taken->count; i++) {
    prj_draft_named list = taken->items[i];
    tls_os_status status = prj_draft_unchanged(project, &list);
    if (status == TLS_OS_OK) status = os->remove_path(os->user, project->user_dir, list.path);
    if (status != TLS_OS_OK && status != TLS_OS_NOT_FOUND) taken->items[kept++] = list;
  }
  taken->count = kept;
}

// Whether an old list is still there that no other one names. ours says whether the project's own is one that
// may be written over.
static bool is_left(const keeping *k, bool *ours) {
  const prj_draft_state *state = k->state;
  tls_os_data data;
  tls_sha256 hash;
  tls_os_status status;
  bool there = read_own(k, &data, &hash, &status);
  tls_os_data_free(k->project->allocator, &data);
  *ours = there && prj_hash_in(&state->known, &hash);
  bool old = there ? *ours && memcmp(&hash, &state->empty, sizeof(hash)) != 0
                   : status != TLS_OS_NOT_FOUND && state->sources.count;
  *ours |= status == TLS_OS_NOT_FOUND;
  return old || state->taken.count;
}

static void say_stale(const keeping *k, const char *path) {
  char hint[TLS_PATH_BUFFER * 4 + 32];
  SDL_snprintf(hint, sizeof(hint), "Delete the file \"%s/%s\".", k->project->user_dir, path);
  bas_report(k->project->diag,
             (spfx_diag){.severity = SPFX_WARNING, .code = "project.kept-changes-stale", .hint = hint},
             "Older unsaved changes that were saved or taken back since can't be removed from your user "
             "folder, so the next start would bring them back.");
}

// Nothing is unsaved, but old lists are still there: a list without edits says that they are over.
static void end_old_lists(keeping *k, bool locked) {
  prj_draft_state *state = k->state;
  bool ours;
  if (!is_left(k, &ours)) return;
  prj_draft none = {.project = k->project->id, .root = state->root};
  prj_draft_named beside;
  tls_sha256 hash;
  if (locked && ours && write_list(k, &none, state->own, &hash)) return;
  if (write_beside(k, &none, &beside)) {
    BAS_PUSH(k->project->allocator, &state->taken, beside);
    return;
  }
  if (state->stale_said) return;
  state->stale_said = true;
  if (!state->taken.count) say_stale(k, state->own);
  for (int i = 0; i < state->taken.count; i++) say_stale(k, state->taken.items[i].path);
}

static bool keep_in_user_folder(keeping *k) {
  if (!k->state->own[0]) return is_empty(&k->draft);
  prj_draft_named beside = {0};
  prj_save_lock lock;
  bool locked = prj_save_lock_try(k->project, &lock) == TLS_OS_OK;
  bool kept = (locked && keep_in_own(k)) || is_empty(&k->draft);
  bool aside = !kept && write_beside(k, &k->draft, &beside);
  if (kept || aside) {
    drop_taken(k);
    if (aside) BAS_PUSH(k->project->allocator, &k->state->taken, beside);
    if (!k->named) end_old_lists(k, locked);
  }
  if (locked) prj_save_lock_drop(k->project, &lock);
  return kept || aside;
}

// ---- Keeping ----

// Passes on what is said and writes it down.
static void hear(void *user, const spfx_diag *diag) {
  keeping *k = user;
  if (diag->severity != SPFX_NOTE) prj_draft_note_add(k->project->allocator, &k->draft, diag);
  bas_report(k->outer, *diag, "%s", diag->message);
}

// What is unsaved now is newer than what waits, and the last one wins when they are put back.
static void gather(keeping *k) {
  spfx_allocator a = k->project->allocator;
  const prj_draft_state *state = k->state;
  gather_unsaved(k->project, &k->unsaved);
  for (int i = 0; i < state->waiting.items.count; i++)
    BAS_PUSH(a, &k->draft.items, state->waiting.items.items[i]);
  for (int i = 0; i < state->carried.items.count; i++)
    BAS_PUSH(a, &k->draft.items, state->carried.items.items[i]);
  for (int i = 0; i < k->unsaved.items.count; i++) {
    const prj_draft_item *item = &k->unsaved.items.items[i];
    if (!item_of(&state->carried, item->doc) || !was_put_back(state, item, true))
      BAS_PUSH(a, &k->draft.items, *item);
  }
}

// What was put back and isn't unsaved any more was saved or taken back.
static void settle_put_back(const keeping *k) {
  for (int i = 0; i < k->state->put_back.count; i++) {
    prj_put_back *note = &k->state->put_back.items[i];
    note->settled |= !item_of(&k->unsaved, note->doc) && !item_of(&k->state->waiting, note->doc) &&
                     !item_of(&k->state->carried, note->doc);
  }
}

void prj_draft_keep(spfx_project *project) {
  if (!project->keeping) return;
  spfx_allocator a = project->allocator;
  prj_draft_state *state = prj_draft_state_of(project);
  keeping k = {.project = project,
               .state = state,
               .outer = project->outer_diag,
               .draft = {.project = project->id, .focus = project->focus, .root = state->root}};
  project->outer_diag = (spfx_diag_sink){hear, &k};
  gather(&k);
  if (keep_in_user_folder(&k)) {
    if (state->marked) remove_mark(project);
    state->marked = false;
    settle_put_back(&k);
  } else { // What waits is still in the list it came from.
    for (int i = 0; i < k.unsaved.items.count; i++)
      prj_set_item_aside(project, &k.unsaved.items.items[i], "can't be written to your user folder",
                         PRJ_NO_COPY);
    leave_mark(project, state);
  }
  project->outer_diag = k.outer;
  BAS_ARRAY_FREE(a, &k.draft.items);
  prj_draft_notes_free(a, &k.draft);
  prj_draft_free(a, &k.unsaved);
  prj_draft_free(a, &k.other);
  prj_draft_free(a, &k.coming);
}
