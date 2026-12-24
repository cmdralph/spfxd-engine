// Unsaved edits across a close, for a program that asks for it: what was not saved is written to the user
// folder and put back when the project is opened again, still unsaved.
//
// Of all windows that have a project folder open, one looks after them: it holds a lock that the system drops
// if the program dies. Only the window that has the lock reads and writes the folder's lists. It deals with
// every list there is, in the order that prj_draft_find gives, and the next list names all of them. Whichever
// window can have the lock takes it, at the open or later. What was edited here meanwhile is newer and wins.
//
// Each document is kept with the text it was last saved as, so that what another program changes in between
// is merged with the edits, as it would be while the project is open.
//
// Nothing goes missing without a word. What can neither be put back nor copied stays in the list. What is
// said while closing is too late to be read, so it goes into the list as well and is said again at the next
// open.
#include "project/draft.h"
#include "document/model.h"
#include "document/store.h"

#include <SDL3/SDL.h>

enum {
  CLAIM_AGAIN_MS = 1000, // Between two tries to become the window that looks after the edits.
  UNREAD_AGAIN_MS = 500, // And to read a file that another program holds.
};

static const char STATE; // Its address is the key.

prj_draft_state *prj_draft_state_of(const spfx_project *project) {
  return prj_attached(project, &STATE);
}

static uint64_t clock_of(const spfx_project *project) {
  return project->os.clock_ns(project->os.user);
}

static bool is_over(const spfx_project *project, uint64_t since, uint64_t ms) {
  return clock_of(project) - since >= ms * 1000000;
}

// ---- What is newer here ----

// A key for the text that a document was last saved as.
static uint64_t saved_text(const spfx_project *project, spfx_id doc) {
  const doc_file *open = doc_file_find(project->store, doc);
  return bas_hash(open ? open->saved : NULL, open ? open->saved_size : 0, doc.value) | 1;
}

void prj_draft_saved(spfx_project *project, spfx_id doc) {
  prj_draft_state *state = prj_draft_state_of(project);
  if (!state) return;
  bas_map_set(&state->saved, doc.value, 1);
  bas_map_set(&state->replaced, saved_text(project, doc), 1);
}

// Whether the document was edited here since the item was kept. One that was made from what was saved here is
// newer than that, unless the file had said the same before: then it may come from that time.
static bool is_newer_here(const spfx_project *project, const prj_draft_item *item) {
  if (spfx_store_dirty(project->store, item->doc)) return true;
  if (!bas_map_get(&prj_draft_state_of(project)->saved, item->doc.value, NULL)) return false;
  const doc_file *open = doc_file_find(project->store, item->doc);
  bool made_from_it = open && open->saved && open->saved_size == item->base.size &&
                      !memcmp(open->saved, item->base.bytes, item->base.size);
  return !made_from_it ||
         bas_map_get(&prj_draft_state_of(project)->replaced, saved_text(project, item->doc), NULL);
}

// Whether the same is unsaved here, and so kept. A document without unsaved edits says nothing: the file may
// have changed since it was read.
static bool is_unsaved_too(const spfx_project *project, const prj_draft_item *item) {
  size_t size = 0;
  if (!spfx_store_dirty(project->store, item->doc)) return false;
  char *text = spfx_store_write(project->store, item->doc, &size);
  bool same = text && size == item->mine.size && !memcmp(text, item->mine.bytes, size);
  spfx_store_free(project->store, text);
  return same;
}

// Whether the item was saved, so that its file says just that.
static bool is_saved(const spfx_project *project, const prj_draft_item *item) {
  const tls_os *os = &project->os;
  const prj_file *file = prj_file_of(project, item->doc);
  char path[TLS_PATH_BUFFER];
  tls_os_data text;
  if (!file || prj_file_missing(file) ||
      os->read_file(os->user, project->root, prj_text_path(file, path), PRJ_MAX_TEXT, project->allocator,
                    &text) != TLS_OS_OK)
    return false;
  bool same = text.size == item->mine.size && !memcmp(text.bytes, item->mine.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  return same;
}

#define REPLACED "were replaced by newer ones"

// What became of an item, or the best that became of several.
typedef enum fate {
  FATE_NOTHING = 0, // It is saved or unsaved here anyway, or it waits.
  FATE_COPIED,
  FATE_BACK
} fate;

// Copies an item that is the older version of its document, or lets it wait for the next try.
static fate set_older(spfx_project *project, prj_draft_item *item, const char *why) {
  item->told &= item->older;
  item->older = true;
  if (is_unsaved_too(project, item) || is_saved(project, item)) return FATE_NOTHING;
  if (prj_set_item_aside(project, item, why, item->told ? NULL : PRJ_THEY_STAY)) return FATE_COPIED;
  item->told = true;
  prj_draft_hold(project, item);
  return FATE_NOTHING;
}

void prj_draft_settle(spfx_project *project, bool quiet) {
  prj_draft_state *state = prj_draft_state_of(project);
  prj_draft_items held = state->held;
  state->held = (prj_draft_items){0};
  for (int i = 0; i < held.count; i++) {
    prj_draft_item *item = &held.items[i];
    bool newly = !item->older && is_newer_here(project, item);
    if (quiet && newly) item->older = true, item->told = false;
    if (!quiet && (newly || item->older))
      set_older(project, item, REPLACED);
    else
      prj_draft_hold(project, item);
  }
  prj_draft_items_free(project->allocator, &held);
}

// ---- What waits ----

// A number that changes when something about the files does that items wait for.
static uint64_t look_at_waiting(const spfx_project *project, const prj_draft_items *waiting) {
  const prj_file none = {0};
  uint64_t seen = 0;
  for (int i = 0; i < waiting->count; i++) {
    const prj_draft_item *item = &waiting->items[i];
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

// Puts an item back, or else copies it or lets it wait.
static fate put_back(spfx_project *project, prj_draft_item *item) {
  const prj_draft_state *state = prj_draft_state_of(project);
  spfx_id doc = item->doc;
  int held = state->held.count;
  if (prj_draft_put_back(project, item)) // The file may say the same by now.
    return spfx_store_dirty(project->store, doc) ? FATE_BACK : FATE_NOTHING;
  return state->held.count > held ? FATE_NOTHING : FATE_COPIED;
}

// The same in a project that has been open for a while.
static fate bring_back(spfx_project *project, prj_draft_item *item) {
  if (prj_draft_unread(project, item)) { // Asked first, so that nothing is said each time.
    prj_draft_state_of(project)->waiting_unread = true;
    prj_draft_hold(project, item);
    return FATE_NOTHING;
  }
  spfx_id doc = item->doc;
  fate became = put_back(project, item);
  if (became != FATE_BACK) return became;
  prj_event(project, SPFX_PROJECT_RELOADED, doc);
  const char *path = spfx_store_path(project->store, doc);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_NOTE,
                         .code = "project.kept-changes-back", // The editor tells the person by it.
                         .hint = "Look them over, then save.",
                         .path = path,
                         .asset = doc},
             "Your unsaved changes to %s are back.", path ? path : "a document");
  return FATE_BACK;
}

static void note_waiting(const spfx_project *project, prj_draft_state *state) {
  state->waiting_seen = look_at_waiting(project, &state->held);
  state->waiting_tried_ns = clock_of(project);
}

// Edits that wait come back as soon as their file does.
static void try_waiting(spfx_project *project, prj_draft_state *state) {
  if (!state->held.count) return;
  bool again = state->waiting_unread && is_over(project, state->waiting_tried_ns, UNREAD_AGAIN_MS);
  if (look_at_waiting(project, &state->held) == state->waiting_seen && !again) return;
  prj_draft_items tried = state->held;
  state->held = (prj_draft_items){0};
  state->waiting_unread = false;
  for (int i = 0; i < tried.count; i++) {
    prj_draft_item *item = &tried.items[i];
    if (item->older)
      prj_draft_hold(project, item);
    else if (is_newer_here(project, item))
      set_older(project, item, REPLACED);
    else
      bring_back(project, item);
  }
  prj_draft_items_free(project->allocator, &tried);
  note_waiting(project, state);
}

// ---- Taking over ----

// Says what was said at the last close, and of which folder if it wasn't this one: copies of edits lie there.
// While this window closes too, that is for the next open again.
static void pass_on_notes(spfx_project *project, const prj_draft *draft) {
  char words[PRJ_DRAFT_ROOT_MAX + 1024];
  const char *root = draft->lent && draft->root ? draft->root : NULL;
  prj_draft *closing = prj_draft_state_of(project)->closing;
  for (int i = 0; i < draft->notes.count; i++) {
    const prj_draft_note *note = &draft->notes.items[i];
    spfx_diag diag = {.severity = note->severity,
                      .code = "project.kept-changes-closing",
                      .hint = *note->hint ? note->hint : NULL,
                      .path = *note->path ? note->path : NULL,
                      .asset = note->doc,
                      .message = note->what};
    if (closing && root) {
      SDL_snprintf(words, sizeof(words), "In \"%s\": %s", root, note->what);
      diag.message = words;
    }
    if (closing)
      prj_draft_note_add(project->allocator, closing, &diag);
    else if (root)
      bas_report(project->diag, diag, "When this project was last closed in \"%s\": %s", root, note->what);
    else
      bas_report(project->diag, diag, "When this project was last closed: %s", note->what);
  }
}

// Deals with an item from a list. `seen` has the documents that a list before it had something to say of.
static fate take_item(spfx_project *project, const prj_draft_state *state, const char *older,
                      prj_draft_item *item, bas_map *seen) {
  if (older) return set_older(project, item, older);
  if (item->older || bas_map_get(seen, item->doc.value, NULL) || is_newer_here(project, item))
    return set_older(project, item, REPLACED);
  bas_map_set(seen, item->doc.value, 1);
  if (!state->closing) return state->opened ? bring_back(project, item) : put_back(project, item);
  prj_draft_hold(project, item); // The next open puts it back, and passes on what is said of it now.
  return FATE_BACK;
}

// Says that edits came from another folder, or that one had dealt with them.
static void say_where(const spfx_project *project, const prj_draft *draft, fate best) {
  if (draft->lent && best == FATE_BACK)
    bas_report(
        project->diag,
        (spfx_diag){.severity = SPFX_WARNING,
                    .code = "project.kept-changes",
                    .hint = "That happens if the folder was moved or replaced, or can't be found. Look them "
                            "over, then save. That folder keeps them too, if it comes back."},
        "The unsaved changes made in \"%s\" were put back here.", draft->root);
  else if (draft->lent && best == FATE_COPIED)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes-elsewhere",
                           .hint = "They are not put back, but copied to " PRJ_BACKUP_FOLDER "."},
               "There are other unsaved changes to this project too, made in \"%s\".", draft->root);
  else if (draft->dealt_in && best == FATE_BACK)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes",
                           .hint = "Whether they were saved or taken back there isn't known here. Look them "
                                   "over, then save them or take them back."},
               "The unsaved changes made here were put back, although they had been dealt with in \"%s\".",
               draft->dealt_in);
}

// Whether two lists would have the same said of them.
static bool same_words(const prj_draft *a, const prj_draft *b) {
  const char *x = a->lent ? a->root : a->dealt_in, *y = b->lent ? b->root : b->dealt_in;
  return a->lent == b->lent && x && y && !strcmp(x, y);
}

static void take_over(spfx_project *project, prj_draft_state *state, prj_drafts *lists) {
  bas_map seen;
  const prj_draft *said = NULL; // Of what was put back last.
  bas_map_init(&seen, project->allocator);
  for (int i = 0; i < lists->count; i++) {
    prj_draft *draft = &lists->items[i];
    pass_on_notes(project, draft);
    if (!project->focus.value) project->focus = draft->focus;
    fate best = FATE_NOTHING;
    for (int k = 0; k < draft->items.count; k++) {
      fate became = take_item(project, state, draft->older, &draft->items.items[k], &seen);
      best = BAS_MAX(best, became);
    }
    if (best == FATE_BACK && said && same_words(said, draft)) continue;
    say_where(project, draft, best);
    if (best == FATE_BACK) said = draft;
  }
  for (int i = 0; i < lists->count; i++) prj_draft_free(project->allocator, &lists->items[i]);
  BAS_ARRAY_FREE(project->allocator, lists);
  bas_map_free(&seen);
  note_waiting(project, state);
}

// ---- The claim ----

bool spfx_project_keeps_unsaved(const spfx_project *project) {
  const prj_draft_state *state = project ? prj_draft_state_of(project) : NULL;
  return state && state->lock;
}

static void say_taken(const spfx_project *project, prj_draft_state *state) {
  state->unclaimed = "were not kept for the next start, because another window has this project open";
  if (state->said_taken || state->closing) return;
  state->said_taken = true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.kept-changes-other-window",
                         .hint = "Work in one window only, or save here before you close this one. What is "
                                 "unsaved here then is only copied to " PRJ_BACKUP_FOLDER "."},
             "This project is open in another window, which looks after its unsaved changes. If it has any, "
             "they are not shown here.");
}

static void say_unreadable(const spfx_project *project, prj_draft_state *state, tls_os_status status,
                           const char *where) {
  char hint[PRJ_DRAFT_WHERE + 128];
  state->unclaimed = "were not kept for the next start, because the earlier ones can't be read";
  if (state->said_unread) return;
  state->said_unread = true;
  SDL_snprintf(hint, sizeof(hint),
               "They stay in your user folder and come back once \"%s\" can be read. Check that you may "
               "open it.",
               where);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR, .code = "project.kept-changes-waiting", .hint = hint},
             "The unsaved changes from last time can't be read: %s.", tls_os_explain(status));
}

static void say_unusable(const spfx_project *project, prj_draft_state *state, tls_os_status status) {
  state->unclaimed = PRJ_UNWRITTEN;
  if (state->said_failing || state->closing) return;
  state->said_failing = true;
  bas_report(
      project->diag,
      (spfx_diag){.severity = SPFX_WARNING,
                  .code = "project.kept-changes-waiting",
                  .hint = "Save before you close, and make sure that your user folder can be written to."},
      "Unsaved changes can't be kept or brought back right now: %s.", tls_os_explain(status));
}

// Named like the lists, and after the disk: the top folders of all disks have one number. Two computers give
// a network disk different ones, so each has a claim. That costs nothing, since every list is named or stays.
static tls_os_status take_lock(const spfx_project *project, prj_draft_state *state) {
  const tls_os *os = &project->os;
  char ending[32];
  SDL_snprintf(ending, sizeof(ending), "-%016llx.lock", (unsigned long long)project->device);
  prj_user_name(project, "drafts", ending, state->lock_name);
  tls_os_status status = os->make_folders(os->user, project->user_dir, "drafts");
  return status == TLS_OS_OK ? os->lock(os->user, project->user_dir, state->lock_name, &state->lock) : status;
}

// The file goes with the lock. After a crash it stays, empty, until a window has the claim under the same
// name.
static void drop_lock(const spfx_project *project, prj_draft_state *state) {
  const tls_os *os = &project->os;
  if (!state->lock) return;
  os->remove_path(os->user, project->user_dir, state->lock_name);
  os->unlock(os->user, state->lock);
  state->lock = NULL;
}

// Whether the disk at the project's path has another number than when it was opened. It may be the same one,
// mounted anew, or another. So whose the lists are that were written there since can't be told, and what is
// unsaved goes into a list apart.
static bool is_on_another_disk(const spfx_project *project) {
  tls_os_info info;
  return project->os.info(project->os.user, project->root, "", &info) == TLS_OS_OK &&
         info.device != project->device;
}

bool prj_draft_claim(spfx_project *project) {
  prj_draft_state *state = prj_draft_state_of(project);
  if (state->lock) return true;
  state->unclaimed = PRJ_UNWRITTEN;
  state->elsewhere = false;
  if (!project->user_dir) return false; // Which was said when it was looked for.
  state->tried_ns = clock_of(project);
  // While its folder is away nothing can be put back. At the close that doesn't matter: all goes into a list.
  if (state->opened && (state->closing ? is_on_another_disk(project) : !prj_in_place(project))) return false;
  tls_os_status status = take_lock(project, state);
  if (status != TLS_OS_OK) {
    state->elsewhere = status == TLS_OS_BUSY;
    if (state->elsewhere)
      say_taken(project, state);
    else
      say_unusable(project, state, status);
    return false;
  }
  prj_drafts lists;
  char where[PRJ_DRAFT_WHERE];
  status = prj_draft_find(project, &lists, where);
  if (status != TLS_OS_OK) {
    say_unreadable(project, state, status, where);
    drop_lock(project, state);
    return false;
  }
  // What is open may be older than its file, if nobody has looked since. An edit is only over if the file
  // says the same now.
  if (state->opened && !state->closing && lists.count) prj_sync(project, (const char *const[]){""}, 1);
  take_over(project, state, &lists);
  prj_user_sweep(project);
  return true;
}

// ---- Opening and updating ----

static void update(spfx_project *project, void *data) {
  prj_draft_state *state = data;
  if (spfx_doc_step_open(project->store)) return;
  if (!state->lock && is_over(project, state->tried_ns, CLAIM_AGAIN_MS)) prj_draft_claim(project);
  try_waiting(project, state);
}

static void forget_state(spfx_project *project, void *data) {
  spfx_allocator a = project->allocator;
  prj_draft_state *state = data;
  drop_lock(project, state);
  if (state->root) bas_free(a, state->root, strlen(state->root) + 1);
  prj_draft_items_free(a, &state->held);
  BAS_ARRAY_FREE(a, &state->old);
  BAS_ARRAY_FREE(a, &state->borrowed);
  bas_map_free(&state->saved);
  bas_map_free(&state->replaced);
  BAS_DELETE(a, state);
}

void prj_draft_restore(spfx_project *project) {
  prj_draft_state *state = BAS_NEW(project->allocator, prj_draft_state);
  state->root = prj_draft_root(project);
  bas_map_init(&state->saved, project->allocator);
  bas_map_init(&state->replaced, project->allocator);
  prj_attach(project,
             &(prj_attachment){.key = &STATE, .data = state, .updated = update, .closing = forget_state});
  prj_draft_say_mark(project);
  prj_draft_claim(project);
  state->opened = true;
}

// ---- The document being worked on ----

void spfx_project_set_focus(spfx_project *project, spfx_id doc) {
  project->focus = doc;
}

spfx_id spfx_project_focus(const spfx_project *project) {
  return project->focus;
}
