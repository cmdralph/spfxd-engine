// Which lists of unsaved edits (draft.c) belong to a project folder.
//
// They lie in the user folder as drafts/<project ID>-<number of the folder>-<number>-<random>.draft, and the
// highest number counts. One that lies apart, because another window had the claim, is named
// <project ID>-<number of the folder>-<random>.apart. The folder's number alone is not enough: the top
// folders of two disks usually have the same one, so the path that stands in the list decides.
//
// A folder that was moved to another disk or unpacked from a copy has a new number, one whose project.toml
// was mended may have a new ID, and a disk may be there under another name. So if there is no list for this
// folder, those of folders that are gone or can't be seen are looked through. They are only borrowed: the
// folder they were written for may come back, so they are never changed or removed.
#include "project/draft.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#ifdef _WIN32
#include <wchar.h>
#endif

#define FOLDER "drafts"
#define ENDING ".draft"
#define APART  ".apart"

enum { ID_SIZE = SPFX_ID_TEXT_SIZE - 1, NUMBER_SIZE = 16, TURN_SIZE = 8, ENDING_SIZE = sizeof(ENDING) - 1 };
_Static_assert(sizeof(ENDING) == sizeof(APART), "one length for both");

// ---- Names ----

typedef struct list_name {
  spfx_id project;
  uint64_t number; // Of the folder.
  uint32_t turn;   // Zero for one that lies apart, which has `apart` instead.
  uint64_t apart;
} list_name;

static bool read_number(const char *text, int size, uint64_t *out) {
  *out = 0;
  for (int i = 0; i < size; i++) {
    char c = text[i];
    if ((c < '0' || c > '9') && (c < 'a' || c > 'f')) return false;
    *out = *out << 4 | (uint64_t)(c <= '9' ? c - '0' : c - 'a' + 10);
  }
  return true;
}

// False for anything that isn't a list, such as what a crash left of one that was being written.
static bool read_name(const char *path, list_name *out) {
  const size_t before = sizeof(FOLDER "/") - 1, plain = before + ID_SIZE + 1 + NUMBER_SIZE + 1;
  size_t size = strlen(path);
  char id[SPFX_ID_TEXT_SIZE] = "";
  *out = (list_name){0};
  if (size < plain + NUMBER_SIZE + ENDING_SIZE || strncmp(path, FOLDER "/", before) != 0) return false;
  bool apart = !strcmp(path + size - ENDING_SIZE, APART);
  if ((!apart && strcmp(path + size - ENDING_SIZE, ENDING) != 0) || path[before + ID_SIZE] != '-' ||
      path[plain - 1] != '-' || !read_number(path + before + ID_SIZE + 1, NUMBER_SIZE, &out->number))
    return false;
  memcpy(id, path + before, ID_SIZE);
  out->project = spfx_id_parse(id);
  if (!out->project.value) return false;
  const char *rest = path + plain;
  size_t length = size - plain - ENDING_SIZE;
  if (apart) return length == NUMBER_SIZE && read_number(rest, NUMBER_SIZE, &out->apart) && out->apart;
  uint64_t turn, unused;
  if (length != TURN_SIZE + 1 + TURN_SIZE || rest[TURN_SIZE] != '-' || !read_number(rest, TURN_SIZE, &turn) ||
      !read_number(rest + TURN_SIZE + 1, TURN_SIZE, &unused))
    return false;
  out->turn = (uint32_t)turn;
  return turn && turn < UINT32_MAX; // No list could be newer than the last one.
}

// The random part keeps folders with the same number on two disks from writing over each other's lists.
bool prj_draft_name(const spfx_project *project, uint32_t turn, prj_draft_list *out) {
  char ending[1 + TURN_SIZE + 1 + TURN_SIZE + sizeof(ENDING)];
  uint64_t random = 0;
  *out = (prj_draft_list){0};
  if (project->os.random_u64(project->os.user, &random) != TLS_OS_OK) return false;
  random |= !random;
  if (turn)
    SDL_snprintf(ending, sizeof(ending), "-%08x-%08x" ENDING, (unsigned)turn, (unsigned)(uint32_t)random);
  else
    SDL_snprintf(ending, sizeof(ending), "-%016llx" APART, (unsigned long long)random);
  out->apart = turn ? 0 : random;
  return prj_user_name(project, FOLDER, ending, out->path);
}

// ---- The folder a list was written for ----

char *prj_draft_root(const spfx_project *project) {
  spfx_allocator a = project->allocator;
  char *root = NULL;
#ifdef _WIN32
  // As the system resolves it, without the prefix that only the system's own calls understand.
  char text[PRJ_DRAFT_ROOT_MAX + 1];
  wchar_t *full = tls_win_path(project->root, "");
  if (full && tls_win_utf8(full, (int)wcslen(full), text, sizeof(text))) {
    char *start = text;
    if (!strncmp(start, "\\\\?\\UNC\\", 8)) {
      start += 6;
      *start = '\\';
    } else if (!strncmp(start, "\\\\?\\", 4)) {
      start += 4;
    }
    root = (char *)prj_draft_copy(a, start, strlen(start)).bytes;
  }
  free(full);
#else
  char *full = realpath(project->root, NULL);
  if (full) root = (char *)prj_draft_copy(a, full, strlen(full)).bytes;
  free(full);
#endif
  return root;
}

typedef enum owner {
  OWNER_UNKNOWN = 0, // That can't be told.
  OWNER_US,          // It is this folder's, which may have been renamed.
  OWNER_THERE,       // It belongs to another folder, which is there.
  OWNER_BEFORE,      // To another one, whose place this one took.
  OWNER_AWAY         // To another one, or to this one under another number, and that isn't there to ask.
} owner;

// Looks at the folder that `path` lies in, or with `any` at the nearest one above it that is there. False if
// there is none.
static bool look_above(const tls_os *os, const char *path, bool any, tls_os_info *out) {
  char above[PRJ_DRAFT_ROOT_MAX + 1];
  const char *slashes = path[0] == '/' ? "/" : "/\\"; // A backslash is part of a name except on Windows.
  size_t size = SDL_strlcpy(above, path, sizeof(above));
  if (size >= sizeof(above)) return false;
  for (;;) {
    while (size && strchr(slashes, above[size - 1])) size--;
    while (size && !strchr(slashes, above[size - 1])) size--;
    if (!size) return false;
    // The slash belongs to the name only at the very top: "/" and "C:\".
    while (size > 1 && strchr(slashes, above[size - 1]) && above[size - 2] != ':') size--;
    above[size] = 0;
    tls_os_status status = os->info(os->user, above, "", out);
    if (status == TLS_OS_OK) return true;
    if (status != TLS_OS_NOT_FOUND && status != TLS_OS_WRONG_KIND) {
      *out = (tls_os_info){0}; // It is there, but doesn't say on which disk.
      return true;
    }
    if (!any) return false;
  }
}

// Whether a folder with the number of this one is this one, judged by where its path was. Numbers are given
// once on each disk. If not even the top of the path is there, the disk got another letter or it is another.
static owner judge_renamed(const spfx_project *project, const char *root) {
  tls_os_info above;
  bool ours = look_above(&project->os, root, true, &above) && above.device == project->device;
  return ours ? OWNER_US : OWNER_AWAY;
}

// The path comes from a file that anyone may have changed. Nothing is done with it but this.
static owner find_owner(spfx_project *project, const char *root, const list_name *name) {
  const tls_os *os = &project->os;
  bool same = name->project.value == project->id.value && name->number == project->number;
  tls_os_info there;
  if (!root) return same ? OWNER_US : OWNER_UNKNOWN;
  tls_os_status status = os->info(os->user, root, "", &there);
  if (status == TLS_OS_NOT_FOUND || status == TLS_OS_WRONG_KIND)
    return same ? judge_renamed(project, root) : OWNER_AWAY;
  if (status != TLS_OS_OK) return OWNER_UNKNOWN;
  // A folder that took the place of the one the list was written for has another number. That one may be
  // back under another name.
  if (there.device == project->device && there.file == project->number)
    return name->number == project->number ? OWNER_US : OWNER_BEFORE;
  // The number says that it is the same folder, whatever is in its project.toml right now.
  if (there.file == name->number) return OWNER_THERE;
  if (same) return there.device == project->device ? OWNER_US : OWNER_AWAY;
  tls_os_data text;
  status = os->read_file(os->user, root, PRJ_FILE, PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_NOT_FOUND) return OWNER_AWAY;
  if (status != TLS_OS_OK) return OWNER_UNKNOWN;
  prj_identity found = prj_identify(project, PRJ_FILE, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  spfx_id id;
  bool known = prj_project_id(&found, &id) && (found.id.value || !found.damaged);
  if (known && id.value == name->project.value) return OWNER_THERE;
  return found.damaged ? OWNER_UNKNOWN : OWNER_AWAY;
}

// ---- Reading the lists ----

typedef struct candidate {
  prj_draft_list file;
  list_name name;
  int64_t modified_ns;
  tls_os_status status; // Of reading it.
  tls_os_data damaged;  // Its bytes, if they are no list.
  owner owner;
  bool taken; // Another list says everything about it. Only for those apart.
  bool other; // Not of the folder that edits are borrowed from.
  prj_draft draft;
} candidate;

typedef struct search {
  spfx_project *project;
  prj_draft_state *state;
  BAS_ARRAY(candidate) found;
  prj_drafts *out;
} search;

static bool no_folder(void *user, const char *path) {
  (void)user;
  (void)path;
  return false;
}

static void say_unknown(const spfx_project *project, const char *path, const char *root) {
  char hint[PRJ_DRAFT_ROOT_MAX + 256];
  SDL_snprintf(
      hint, sizeof(hint),
      "Open the project in the folder where they were made%s%s%s. If you don't need them, delete that "
      "file.",
      root ? ", \"" : "", root ? root : "", root ? "\"" : "");
  bas_report(
      project->diag,
      (spfx_diag){.severity = SPFX_WARNING, .code = "project.kept-changes-elsewhere", .hint = hint},
      "The file \"%s/%s\" holds unsaved changes that may belong to this project, but that can't be told "
      "for sure, so they were left there.",
      project->user_dir, path);
}

// Whether a document of the list is one of this project's.
static bool shares_document(const spfx_project *project, const prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++)
    if (prj_file_of(project, draft->items.items[i].doc)) return true;
  return false;
}

static bool is_ours(const spfx_project *project, const list_name *name) {
  return name->project.value == project->id.value && name->number == project->number;
}

static void read_list(search *s, const tls_os_entry *entry, const list_name *name) {
  spfx_project *project = s->project;
  spfx_allocator a = project->allocator;
  candidate c = {.name = *name, .file.apart = name->apart, .modified_ns = entry->info.modified_ns};
  SDL_strlcpy(c.file.path, entry->path, sizeof(c.file.path));
  tls_os_data data;
  c.status =
      project->os.read_file(project->os.user, project->user_dir, entry->path, PRJ_DRAFT_LIMIT, a, &data);
  if (c.status == TLS_OS_NOT_FOUND) return;
  if (c.status == TLS_OS_OK && (!prj_draft_decode(a, data.bytes, data.size, &c.draft) ||
                                c.draft.project.value != name->project.value)) {
    prj_draft_free(a, &c.draft);
    c.damaged = data;
    data = (tls_os_data){0};
  } else if (c.status == TLS_OS_OK) {
    c.owner = find_owner(project, c.draft.root, name);
  }
  tls_os_data_free(a, &data);
  // A new project may have got the place and the number of an old folder. That one's list has none of its
  // documents.
  if (name->project.value != project->id.value && !shares_document(project, &c.draft)) {
    if (c.owner == OWNER_US && c.draft.items.count) say_unknown(project, c.file.path, c.draft.root);
    prj_draft_free(a, &c.draft);
    tls_os_data_free(a, &c.damaged);
    return;
  }
  BAS_PUSH(a, &s->found, c);
}

static void find_taken(search *s) {
  bas_map taken;
  bas_map_init(&taken, s->project->allocator);
  for (int i = 0; i < s->found.count; i++)
    for (int k = 0; k < s->found.items[i].draft.taken.count; k++)
      bas_map_set(&taken, s->found.items[i].draft.taken.items[k], 1);
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    c->taken = c->file.apart && bas_map_get(&taken, c->file.apart, NULL);
  }
  bas_map_free(&taken);
}

static void take_out(search *s, candidate *c) {
  BAS_PUSH(s->project->allocator, s->out, c->draft);
  c->draft = (prj_draft){0};
}

// The highest number first, then what lies apart, the newest first.
static int by_age(const void *a, const void *b) {
  const candidate *x = a, *y = b;
  if (!x->file.apart != !y->file.apart) return x->file.apart ? 1 : -1;
  if (x->name.turn != y->name.turn) return x->name.turn > y->name.turn ? -1 : 1;
  if (x->modified_ns != y->modified_ns) return x->modified_ns > y->modified_ns ? -1 : 1;
  return strcmp(x->file.path, y->file.path);
}

// ---- This folder's own lists ----

static bool set_list_aside(spfx_project *project, const tls_os_data *data, const char *path) {
  char target[PRJ_BACKUP_PATH], hint[PRJ_BACKUP_PATH + 64];
  bool copied = !project->read_only &&
                prj_backup_as(project, "unsaved.draft", data->bytes, data->size, target) == TLS_OS_OK;
  if (copied)
    SDL_snprintf(hint, sizeof(hint), "A copy of the file is in \"%s\".", target);
  else
    SDL_snprintf(hint, sizeof(hint), "The file stays in your user folder as \"%s\".", path);
  bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "project.kept-changes", .hint = hint},
             "A list of unsaved changes from last time is damaged, so they were not put back.");
  return copied;
}

// Also one that can't be read or is damaged, since only its name is left to go by.
static bool is_own(const spfx_project *project, const candidate *c) {
  return c->owner == OWNER_US || (is_ours(project, &c->name) && (c->status != TLS_OS_OK || c->damaged.bytes));
}

// Takes this folder's own lists, which are sorted. Not OK, with the state as it was, if one that may count
// can't be read.
static tls_os_status take_own(search *s, char path[PRJ_USER_NAME]) {
  spfx_project *project = s->project;
  prj_draft_state *state = s->state;
  spfx_allocator a = project->allocator;
  const candidate *newest = NULL;
  for (int i = 0; i < s->found.count && !newest; i++)
    if (s->found.items[i].owner == OWNER_US && !s->found.items[i].file.apart) newest = &s->found.items[i];
  for (int i = 0; i < s->found.count; i++) {
    const candidate *c = &s->found.items[i];
    bool counts = c->file.apart ? !c->taken : !newest || c->name.turn > newest->name.turn;
    if (c->status == TLS_OS_OK || !is_ours(project, &c->name) || !counts) continue;
    SDL_strlcpy(path, c->file.path, PRJ_USER_NAME);
    return c->status;
  }
  bool apart = false;
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    if (!is_own(project, c)) continue;
    state->turn = BAS_MAX(state->turn, c->name.turn);
    if (c == newest) {
      state->list = c->file;
      state->over = !c->draft.items.count && !c->draft.notes.count;
      state->borrowed = c->draft.borrowed;
      take_out(s, c);
      continue;
    }
    if (c->damaged.bytes && !c->taken)
      c->file.stays = !set_list_aside(project, &c->damaged, c->file.path);
    else if (c->status != TLS_OS_OK && !c->taken)
      c->file.stays = true; // It counts for nothing here, but it may be another disk's.
    BAS_PUSH(a, &state->old, c->file);
    if (!c->file.apart || c->taken || c->damaged.bytes) continue;
    apart = true;
    state->borrowed |= c->draft.borrowed;
    take_out(s, c);
  }
  state->over &= !apart && newest && newest->name.turn == state->turn;
  return TLS_OS_OK;
}

// ---- Those of other folders ----

static bool same_folder(const candidate *a, const candidate *b) {
  const char *x = a->draft.root ? a->draft.root : "", *y = b->draft.root ? b->draft.root : "";
  return a->name.project.value == b->name.project.value && a->name.number == b->name.number && !strcmp(x, y);
}

// Whether edits in a list are this project's to borrow. Says so if that can't be told.
static bool may_borrow(const search *s, const candidate *c) {
  const spfx_project *project = s->project;
  // Every project without an ID of its own has this one, so it says nothing about who made the list.
  bool nameless = c->name.project.value == spfx_id_derive_name((spfx_id){0}, PRJ_FILE).value;
  if (c->owner == OWNER_BEFORE || (c->owner == OWNER_AWAY && (is_ours(project, &c->name) || !nameless)))
    return c->draft.items.count > 0;
  if (c->owner != OWNER_THERE) say_unknown(project, c->file.path, c->draft.root);
  return false;
}

// Drops everything but what counts of each folder.
static void drop_others(search *s) {
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    bool counts = !c->taken;
    for (int k = 0; k < i && counts && !c->file.apart; k++) // Sorted, so a newer one came before.
      counts = s->found.items[k].file.apart || s->found.items[k].status != TLS_OS_OK ||
               !same_folder(&s->found.items[k], c);
    if (!counts) c->owner = OWNER_THERE;
  }
  for (int i = 0; i < s->found.count; i++)
    if (!may_borrow(s, &s->found.items[i])) s->found.items[i].owner = OWNER_THERE;
}

static void make_older(const spfx_project *project, prj_draft *draft) {
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.kept-changes-elsewhere",
                         .hint = "They are not put back, but copied to " PRJ_BACKUP_FOLDER "."},
             "There are older unsaved changes to this project too, made in \"%s\".", draft->root);
  for (int i = 0; i < draft->items.count; i++) draft->items.items[i].older = true;
  prj_draft_notes_free(project->allocator, draft); // They were meant for that folder.
}

// Takes the edits of the folder that was worked on last. Those of others are only to be copied, since they
// may not go together.
static void borrow(search *s) {
  const spfx_project *project = s->project;
  const candidate *newest = NULL;
  drop_others(s);
  for (int i = 0; i < s->found.count; i++) {
    const candidate *c = &s->found.items[i];
    if (c->owner != OWNER_THERE && (!newest || c->modified_ns > newest->modified_ns)) newest = c;
  }
  if (!newest) return;
  s->state->borrowed = true;
  for (int i = 0; i < s->found.count; i++) s->found.items[i].other = !same_folder(&s->found.items[i], newest);
  bas_report(
      project->diag,
      (spfx_diag){.severity = SPFX_WARNING,
                  .code = "project.kept-changes",
                  .hint = "Look them over, then save. That folder keeps them too, if it comes back."},
      "The unsaved changes made in \"%s\" are here now, because that folder is gone or can't be found.",
      newest->draft.root);
  for (int other = 0; other < 2; other++)
    for (int i = 0; i < s->found.count; i++) {
      candidate *c = &s->found.items[i];
      if (c->owner == OWNER_THERE || c->other != other) continue;
      if (other) make_older(project, &c->draft);
      take_out(s, c);
    }
}

// ---- All of them ----

tls_os_status prj_draft_find(spfx_project *project, prj_drafts *out, char path[PRJ_USER_NAME]) {
  spfx_allocator a = project->allocator;
  search s = {.project = project, .state = prj_draft_state_of(project), .out = out};
  *out = (prj_drafts){0};
  SDL_strlcpy(path, FOLDER, PRJ_USER_NAME);
  tls_os_list list;
  tls_os_status status = project->os.list(project->os.user, project->user_dir, FOLDER,
                                          &(tls_os_list_desc){.enter = no_folder}, a, &list);
  if (status != TLS_OS_OK) return status;
  bool own = false;
  for (int others = 0; others < 2 && !own; others++) {
    for (int i = 0; i < list.count; i++) {
      list_name name;
      if (read_name(list.items[i].path, &name) && is_ours(project, &name) == !others &&
          (name.project.value == project->id.value || name.number == project->number))
        read_list(&s, &list.items[i], &name);
    }
    for (int i = 0; i < s.found.count; i++) own |= is_own(project, &s.found.items[i]);
  }
  tls_os_list_free(&list);
  if (s.found.count) qsort(s.found.items, (size_t)s.found.count, sizeof(candidate), by_age);
  find_taken(&s);
  if (own)
    status = take_own(&s, path);
  else
    borrow(&s);
  for (int i = 0; i < s.found.count; i++) {
    prj_draft_free(a, &s.found.items[i].draft);
    tls_os_data_free(a, &s.found.items[i].damaged);
  }
  BAS_ARRAY_FREE(a, &s.found);
  return status;
}
