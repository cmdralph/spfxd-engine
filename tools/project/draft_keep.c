// Writing down what is unsaved, at each close and around each save, for the next open (draft.c).
//
// Each list says everything, has a name of its own with a higher turn than the one before, and names all that
// were dealt with. Only then those of this folder are removed. So one that can't be does no harm.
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

static void leave_mark(const spfx_project *project) {
  char name[64];
  const tls_os *os = &project->os;
  if (project->read_only || !mark_name(project, name) ||
      os->make_folders(os->user, project->root, ".spfx") != TLS_OS_OK)
    return;
  os->write_file(os->user, project->root, name, "", 0);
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
  if (!project->read_only) project->os.remove_path(project->os.user, project->root, name);
}

// ---- What is unsaved ----

// What one call of prj_draft_keep works on.
typedef struct keeping {
  spfx_project *project;
  prj_draft_state *state;
  spfx_diag_sink outer;
  prj_draft draft;         // Its items belong to the state and to `unsaved`, its root to the state.
  prj_draft_items unsaved; // Of this window.
  bool quiet;
} keeping;

static void gather_unsaved(keeping *k) {
  spfx_project *project = k->project;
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
      if (!k->quiet)
        prj_set_aside(project, docs[i], path, NULL, 0, "can't be kept, because its text can't be written",
                      PRJ_NO_COPY);
    } else if (!type || !usable) {
      if (!k->quiet)
        prj_set_aside(project, docs[i], path, text, size,
                      usable ? "can't be kept, because what kind of document it is can't be told"
                             : "can't be kept, because its path can't be used",
                      PRJ_NO_COPY);
    } else {
      prj_draft_item item =
          prj_draft_item_make(a, docs[i], type, normal, open->saved, open->saved_size, text, size);
      item.conflicted = file && file->conflicted;
      BAS_PUSH(a, &k->unsaved, item);
    }
    spfx_store_free(store, text);
  }
  BAS_FREE_ARRAY(a, docs, count + 1);
}

// ---- Writing ----

static void leave_out(void *user, const prj_draft_item *item, const char *why) {
  const keeping *k = user;
  if (!k->quiet) prj_set_item_aside(k->project, item, why, PRJ_NO_COPY);
}

// Names every list that was dealt with.
static void name_all(const keeping *k, prj_draft *draft) {
  spfx_allocator a = k->project->allocator;
  const prj_draft_state *state = k->state;
  if (state->list.path[0]) BAS_PUSH(a, &draft->taken, state->list.number);
  for (int i = 0; i < state->old.count; i++) BAS_PUSH(a, &draft->taken, state->old.items[i].number);
  for (int i = 0; i < state->borrowed.count; i++) BAS_PUSH(a, &draft->taken, state->borrowed.items[i].number);
}

static bool write_list(keeping *k, prj_draft *draft, const prj_draft_list *list) {
  const spfx_project *project = k->project;
  const tls_os *os = &project->os;
  tls_os_data data;
  tls_os_info info;
  name_all(k, draft);
  prj_draft_encode(project->allocator, draft, &data, leave_out, k);
  BAS_ARRAY_FREE(project->allocator, &draft->taken);
  tls_os_status status = os->make_folders(os->user, project->user_dir, "drafts");
  if (status == TLS_OS_OK) status = tls_os_replace(os, project->user_dir, list->path, data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  // Nobody else uses the name. So if it is there it is whole, even if it could not be synced.
  return status == TLS_OS_OK || os->info(os->user, project->user_dir, list->path, &info) == TLS_OS_OK;
}

// Under a name of its own, for whichever window has the claim next.
static bool write_apart(keeping *k) {
  prj_draft_list list;
  return prj_draft_name(k->project, 0, &list) && write_list(k, &k->draft, &list);
}

// Removes the older lists of this folder. True if none is left.
static bool drop_old(const keeping *k) {
  const spfx_project *project = k->project;
  prj_draft_state *state = k->state;
  int kept = 0;
  for (int i = 0; i < state->old.count; i++) {
    const prj_draft_list list = state->old.items[i];
    tls_os_status status = project->os.remove_path(project->os.user, project->user_dir, list.path);
    if (status != TLS_OS_OK && status != TLS_OS_NOT_FOUND) state->old.items[kept++] = list;
  }
  state->old.count = kept;
  return !kept;
}

// Writes the list that counts from now on.
static bool write_next(keeping *k, prj_draft *draft) {
  prj_draft_state *state = k->state;
  prj_draft_list next;
  uint32_t turn = state->turn + 1; // After the highest one it lies apart, which does as well.
  if (!prj_draft_name(k->project, turn, &next) || !write_list(k, draft, &next)) return false;
  if (state->list.path[0]) BAS_PUSH(k->project->allocator, &state->old, state->list);
  state->list = next;
  state->turn = turn;
  state->over = !draft->items.count && !draft->notes.count;
  drop_old(k);
  return true;
}

// Nothing is kept any more. If any list stays, one without edits says that it is over. The newest goes last,
// because it names the others. False if nothing says so.
static bool end_lists(keeping *k) {
  const spfx_project *project = k->project;
  prj_draft_state *state = k->state;
  if (drop_old(k) && !state->borrowed.count) {
    if (!state->list.path[0]) return true;
    tls_os_status status = project->os.remove_path(project->os.user, project->user_dir, state->list.path);
    if (status == TLS_OS_OK || status == TLS_OS_NOT_FOUND) {
      state->list = (prj_draft_list){0};
      return true;
    }
  }
  return state->over || write_next(k, &(prj_draft){.project = project->id, .root = state->root});
}

static void say_stale_list(const spfx_project *project, const char *path, bool borrowed) {
  char hint[TLS_PATH_BUFFER * 4 + 256];
  SDL_snprintf(hint, sizeof(hint),
               borrowed
                   ? "Make sure that your user folder can be written to, then open and close the project. "
                     "Delete the file \"%s/%s\" only if the folder they were made in is no longer needed."
                   : "Delete the file \"%s/%s\".",
               project->user_dir, path);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING, .code = "project.kept-changes-stale", .hint = hint},
             borrowed
                 ? "That unsaved changes from another folder were dealt with can't be written down in your "
                   "user folder, so the next start will bring them again."
                 : "Older unsaved changes that were saved or taken back since can't be removed from your "
                   "user folder, so the next start would bring them back.");
}

static void say_stale(const spfx_project *project, prj_draft_state *state) {
  if (state->stale_said) return;
  state->stale_said = true;
  if (state->list.path[0]) say_stale_list(project, state->list.path, false);
  for (int i = 0; i < state->old.count; i++) say_stale_list(project, state->old.items[i].path, false);
  for (int i = 0; i < state->borrowed.count; i++)
    say_stale_list(project, state->borrowed.items[i].path, true);
}

// ---- Keeping ----

// Passes on what is said and writes it down.
static void hear(void *user, const spfx_diag *diag) {
  keeping *k = user;
  if (diag->severity != SPFX_NOTE) prj_draft_note_add(k->project->allocator, &k->draft, diag);
  bas_report(k->outer, *diag, "%s", diag->message);
}

// Copies what is unsaved, and drops from it what could be copied.
static void copy_unsaved(keeping *k, const char *why, const char *otherwise) {
  int kept = 0;
  for (int i = 0; i < k->unsaved.count; i++) {
    prj_draft_item *item = &k->unsaved.items[i];
    if (prj_set_item_aside(k->project, item, why, otherwise))
      prj_draft_item_free(k->project->allocator, item);
    else
      k->unsaved.items[kept++] = *item;
  }
  k->unsaved.count = kept;
}

static void keep(keeping *k, bool closing) {
  spfx_project *project = k->project;
  prj_draft_state *state = k->state;
  bool claimed = closing ? prj_draft_claim(project) : true;
  gather_unsaved(k);
  if (claimed)
    prj_draft_settle(project, k->quiet);
  else if (prj_in_place(project)) // Else there is nowhere to copy them to, and a list apart keeps them.
    copy_unsaved(k, state->unclaimed, PRJ_THEY_STAY);
  for (int i = 0; i < state->held.count; i++)
    BAS_PUSH(project->allocator, &k->draft.items, state->held.items[i]);
  for (int i = 0; i < k->unsaved.count; i++)
    BAS_PUSH(project->allocator, &k->draft.items, k->unsaved.items[i]);
  bool empty = !k->draft.items.count && !k->draft.notes.count;
  // If the disk of the folder was away meanwhile, it may be there under another number, and another window
  // may have the claim to that.
  bool apart = !claimed || !prj_in_place(project), kept = true, ended = true;
  if (!empty) kept = project->user_dir && (apart ? write_apart(k) : write_next(k, &k->draft));
  if (claimed && (empty || (apart && kept))) ended = end_lists(k);
  if (!kept && closing) { // What was held is still in the list it came from.
    copy_unsaved(k, PRJ_UNWRITTEN, PRJ_NO_COPY);
    leave_mark(project);
  } else if (!claimed && !empty && !state->elsewhere) {
    leave_mark(project); // Whatever keeps the claim away may also keep the next open from reading that list.
  }
  if (!ended && !k->quiet) say_stale(project, state);
}

void prj_draft_keep(spfx_project *project, prj_keep_when when) {
  if (!project->keeping) return;
  spfx_allocator a = project->allocator;
  prj_draft_state *state = prj_draft_state_of(project);
  bool closing = when == PRJ_KEEP_AT_CLOSE;
  if (!closing && (!state->lock || !prj_in_place(project))) return;
  // Without a list there is nothing older that could come back.
  if (when == PRJ_KEEP_BEFORE_SAVE && !state->list.path[0] && !state->old.count && !state->borrowed.count)
    return;
  keeping k = {.project = project,
               .state = state,
               .outer = project->outer_diag,
               .quiet = when == PRJ_KEEP_BEFORE_SAVE || when == PRJ_KEEP_REFUSED,
               .draft = {.project = project->id, .focus = project->focus, .root = state->root}};
  if (closing) {
    project->outer_diag = (spfx_diag_sink){hear, &k};
    state->closing = &k.draft;
  }
  keep(&k, closing);
  state->closing = NULL;
  project->outer_diag = k.outer;
  BAS_ARRAY_FREE(a, &k.draft.items);
  prj_draft_notes_free(a, &k.draft);
  prj_draft_items_free(a, &k.unsaved);
}
