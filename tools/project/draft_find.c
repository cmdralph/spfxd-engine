// Which lists of unsaved edits (draft.c) there are for a project folder, and what is to become of each.
//
// No list is passed over or removed unless a list of this folder names it as dealt with, it belongs to
// another folder that is there, or it is dealt with now. All of that is decided in prj_draft_find.
//
// They lie in the user folder as drafts/<project ID>-<number of the folder>-<turn>-<own number>.draft. The
// highest turn comes first. One that was written without the claim lies apart: it has the turn 0 and ends in
// .apart. The folder's number alone doesn't say whose list it is: the top folders of two disks usually have
// the same one, so the path that stands in the list decides.
//
// A folder that was moved to another disk or unpacked from a copy has a new number, one whose project.toml
// was mended may have a new ID, and a disk may be there under another name. So the lists of folders that are
// gone or can't be seen are borrowed. The folder they were written for may come back, so they are never
// changed or removed.
#include "project/draft.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#ifdef _WIN32
#include <wchar.h>
#endif

#define FOLDER "drafts"
#define ENDING ".draft"
#define APART  ".apart"

enum { ID_SIZE = SPFX_ID_TEXT_SIZE - 1, NUMBER_SIZE = 16, TURN_SIZE = 8 };

// ---- Names ----

typedef struct list_name {
  spfx_id project;
  uint64_t folder; // Its number.
  uint64_t turn;   // Zero for one that lies apart.
  uint64_t number; // Its own.
} list_name;

static bool read_number(const char **at, int size, char end, uint64_t *out) {
  *out = 0;
  for (int i = 0; i < size; i++, ++*at) {
    char c = **at;
    if ((c < '0' || c > '9') && (c < 'a' || c > 'f')) return false;
    *out = *out << 4 | (uint64_t)(c <= '9' ? c - '0' : c - 'a' + 10);
  }
  return *(*at)++ == end;
}

// False for anything that isn't a list, such as what a crash left of one that was being written.
static bool read_name(const char *path, list_name *out) {
  char id[SPFX_ID_TEXT_SIZE] = "";
  *out = (list_name){0};
  if (strncmp(path, FOLDER "/", sizeof(FOLDER)) != 0) return false;
  const char *at = path + sizeof(FOLDER);
  if (strlen(at) <= ID_SIZE || at[ID_SIZE] != '-') return false;
  memcpy(id, at, ID_SIZE);
  out->project = spfx_id_parse(id);
  at += ID_SIZE + 1;
  return out->project.value && read_number(&at, NUMBER_SIZE, '-', &out->folder) &&
         read_number(&at, TURN_SIZE, '-', &out->turn) && read_number(&at, NUMBER_SIZE, '.', &out->number) &&
         out->number && !strcmp(at - 1, out->turn ? ENDING : APART);
}

bool prj_draft_name(const spfx_project *project, uint32_t turn, prj_draft_list *out) {
  char ending[1 + TURN_SIZE + 1 + NUMBER_SIZE + sizeof(ENDING)];
  *out = (prj_draft_list){0};
  if (project->os.random_u64(project->os.user, &out->number) != TLS_OS_OK) return false;
  out->number |= !out->number;
  SDL_snprintf(ending, sizeof(ending), "-%08x-%016llx%s", (unsigned)turn, (unsigned long long)out->number,
               turn ? ENDING : APART);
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
  OWNER_UNKNOWN = 0, // That can't be told now.
  OWNER_US,          // It is this folder's, which may have been renamed.
  OWNER_THERE,       // It belongs to another folder, which is there.
  OWNER_BEFORE,      // To another one, whose place this one took.
  OWNER_AWAY         // To another one, or to this one under another number, and that isn't there to ask.
} owner;

// The disk of the nearest folder above `path` that is there. Zero if there is none, or if it can't be told.
static uint64_t disk_above(const tls_os *os, const char *path) {
  char above[PRJ_DRAFT_ROOT_MAX + 1];
  const char *slashes = path[0] == '/' ? "/" : "/\\"; // A backslash is part of a name except on Windows.
  size_t size = SDL_strlcpy(above, path, sizeof(above));
  if (size >= sizeof(above)) return 0;
  for (;;) {
    while (size && strchr(slashes, above[size - 1])) size--;
    while (size && !strchr(slashes, above[size - 1])) size--;
    if (!size) return 0;
    // The slash belongs to the name only at the very top: "/" and "C:\".
    while (size > 1 && strchr(slashes, above[size - 1]) && above[size - 2] != ':') size--;
    above[size] = 0;
    tls_os_info info;
    tls_os_status status = os->info(os->user, above, "", &info);
    if (status == TLS_OS_OK) return info.device;
    if (status != TLS_OS_NOT_FOUND && status != TLS_OS_WRONG_KIND) return 0;
  }
}

static bool is_ours(const spfx_project *project, const list_name *name) {
  return name->project.value == project->id.value && name->folder == project->number;
}

// The path comes from a file that anyone may have changed. Nothing is done with it but this. If something
// can't be looked at, *failed says why.
static owner find_owner(spfx_project *project, const char *root, const list_name *name,
                        tls_os_status *failed) {
  const tls_os *os = &project->os;
  bool same = is_ours(project, name);
  tls_os_info there;
  if (!root) return same ? OWNER_US : OWNER_UNKNOWN;
  tls_os_status status = os->info(os->user, root, "", &there);
  // Numbers are given once on each disk, so if the path was on this one the folder was renamed. If not even
  // the top of the path is there, the disk got another letter or it is another.
  if (status == TLS_OS_NOT_FOUND || status == TLS_OS_WRONG_KIND)
    return same && disk_above(os, root) == project->device ? OWNER_US : OWNER_AWAY;
  *failed = status;
  if (status != TLS_OS_OK) return OWNER_UNKNOWN;
  // A folder that took the place of the one the list was written for has another number. That one may be
  // back under another name.
  if (there.device == project->device && there.file == project->number)
    return name->folder == project->number ? OWNER_US : OWNER_BEFORE;
  bool numbered = there.file == name->folder;
  if (same && !numbered) return there.device == project->device ? OWNER_US : OWNER_AWAY;
  // The number says that it is the same folder, whatever is in its project.toml right now. But if it is this
  // folder's number too, it may be the top of any disk.
  if (numbered && !same) return OWNER_THERE;
  tls_os_data text;
  status = os->read_file(os->user, root, PRJ_FILE, PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_NOT_FOUND) return OWNER_AWAY;
  *failed = status;
  if (status != TLS_OS_OK) return OWNER_UNKNOWN;
  prj_identity found = prj_identify(project, PRJ_FILE, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  spfx_id id;
  bool known = prj_project_id(&found, &id) && (found.id.value || !found.damaged);
  if (known && id.value == name->project.value) return OWNER_THERE;
  return found.damaged && !same ? OWNER_UNKNOWN : OWNER_AWAY;
}

// ---- Reading the lists ----

// In the order in which they are dealt with.
typedef enum role {
  OWN_MAIN = 0,
  OWN_APART,
  LENT_MAIN, // Of the folder whose edits are put back, because this one has none of its own.
  LENT_APART,
  LENT_OTHER, // Only to be copied.
  LEFT        // Another folder's, or that can't be told.
} role;

typedef struct candidate {
  prj_draft_list file;
  list_name name;
  int64_t modified_ns;
  tls_os_status status; // Of reading it and of looking at its folder.
  tls_os_data damaged;  // Its bytes, if they are no list.
  owner owner;
  role role;
  bool named; // A list that counts here says that it was dealt with.
  prj_draft draft;
} candidate;

typedef struct search {
  spfx_project *project;
  prj_draft_state *state;
  BAS_ARRAY(candidate) found;
  prj_drafts *out;
} search;

static bool is_empty(const prj_draft *draft) {
  return !draft->items.count && !draft->notes.count;
}

// Whether something in the list is about a document of this project.
static bool shares_document(const spfx_project *project, const prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++)
    if (prj_file_of(project, draft->items.items[i].doc)) return true;
  for (int i = 0; i < draft->notes.count; i++)
    if (prj_file_of(project, draft->notes.items[i].doc)) return true;
  return false;
}

static void read_list(search *s, const tls_os_entry *entry, const list_name *name) {
  spfx_project *project = s->project;
  spfx_allocator a = project->allocator;
  candidate c = {.name = *name, .file.number = name->number, .modified_ns = entry->info.modified_ns};
  SDL_strlcpy(c.file.path, entry->path, sizeof(c.file.path));
  tls_os_data data;
  c.status =
      project->os.read_file(project->os.user, project->user_dir, entry->path, PRJ_DRAFT_LIMIT, a, &data);
  if (c.status == TLS_OS_NOT_FOUND) return;
  bool read = c.status == TLS_OS_OK;
  if (read && (!prj_draft_decode(a, data.bytes, data.size, &c.draft) ||
               c.draft.project.value != name->project.value)) {
    prj_draft_free(a, &c.draft);
    c.damaged = data;
    data = (tls_os_data){0};
    c.owner = is_ours(project, name) ? OWNER_US : OWNER_UNKNOWN; // Only its name is left to go by.
  } else if (read) {
    c.owner = find_owner(project, c.draft.root, name, &c.status);
    // The number alone means little: a new project may have got that of a folder that is gone, and the top
    // folders of all disks have the same one.
    if (name->project.value != project->id.value && !shares_document(project, &c.draft)) {
      c.status = TLS_OS_OK;
      if (c.owner != OWNER_US)
        c.owner = OWNER_THERE;
      else if (c.draft.items.count)
        c.owner = OWNER_UNKNOWN;
    }
  }
  tls_os_data_free(a, &data);
  BAS_PUSH(a, &s->found, c);
}

static void read_all(search *s, const tls_os_list *list) {
  const spfx_project *project = s->project;
  for (int i = 0; i < list->count; i++) {
    list_name name;
    if (!read_name(list->items[i].path, &name)) continue;
    bool numbered = name.folder == project->number;
    if (!numbered && name.project.value != project->id.value) continue;
    // Whoever's they are, so that the higher turn is the newer one wherever two of them meet again.
    if (numbered) s->state->turn = BAS_MAX(s->state->turn, (uint32_t)name.turn);
    read_list(s, &list->items[i], &name);
  }
}

// ---- What is to become of them ----

// Marks those that a list names which was read by this folder. For one that isn't this folder's own, a list
// is enough that was read under this path or, as far as can be told, under another name of this disk. This
// folder's own ones are another matter: that may have been a copy, which must not hide them.
static void find_named(search *s) {
  enum { ELSEWHERE = 1, HERE };
  bas_map names;
  bas_map_init(&names, s->project->allocator);
  for (int i = 0; i < s->found.count; i++) {
    const candidate *c = &s->found.items[i];
    bool ours = c->owner == OWNER_US;
    if (!ours && c->owner != OWNER_BEFORE && (c->owner != OWNER_AWAY || !is_ours(s->project, &c->name)))
      continue;
    for (int k = 0; k < c->draft.taken.count; k++)
      if (ours || !bas_map_get(&names, c->draft.taken.items[k], NULL))
        bas_map_set(&names, c->draft.taken.items[k], ours ? HERE : ELSEWHERE);
  }
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    bool ours = c->owner == OWNER_US || (c->owner == OWNER_UNKNOWN && is_ours(s->project, &c->name));
    uint64_t by = 0;
    c->named = bas_map_get(&names, c->file.number, &by) && (!ours || by == HERE);
  }
  bas_map_free(&names);
}

static bool same_folder(const candidate *a, const candidate *b) {
  const char *x = a->draft.root ? a->draft.root : "", *y = b->draft.root ? b->draft.root : "";
  return a->name.project.value == b->name.project.value && a->name.folder == b->name.folder && !strcmp(x, y);
}

static bool is_lent(const spfx_project *project, const candidate *c) {
  // Every project without an ID of its own has this one, so it says nothing about who made the list.
  bool nameless = c->name.project.value == spfx_id_derive_name((spfx_id){0}, PRJ_FILE).value;
  return c->owner == OWNER_BEFORE ||
         (c->owner == OWNER_AWAY && (!nameless || c->name.folder == project->number));
}

// Gives each its role, and returns the one whose folder edits are borrowed from, if they are.
static const candidate *give_roles(search *s) {
  const candidate *newest = NULL;
  bool own = false;
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    bool lent = is_lent(s->project, c);
    c->role = c->owner == OWNER_US ? (c->name.turn ? OWN_MAIN : OWN_APART) : lent ? LENT_OTHER : LEFT;
    own |= c->role == OWN_MAIN;
    if (lent && !c->named && c->draft.items.count && (!newest || c->modified_ns > newest->modified_ns))
      newest = c;
  }
  if (own || !newest) return NULL;
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    if (c->role == LENT_OTHER && same_folder(c, newest)) c->role = c->name.turn ? LENT_MAIN : LENT_APART;
  }
  return newest;
}

static int by_role(const void *a, const void *b) {
  const candidate *x = a, *y = b;
  if (x->role != y->role) return x->role < y->role ? -1 : 1;
  if (x->name.turn != y->name.turn) return x->name.turn > y->name.turn ? -1 : 1;
  if (x->modified_ns != y->modified_ns) return x->modified_ns > y->modified_ns ? -1 : 1;
  return strcmp(x->file.path, y->file.path);
}

static void say_unknown(const spfx_project *project, const candidate *c) {
  char hint[PRJ_DRAFT_ROOT_MAX + 256];
  const char *root = c->draft.root;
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
      project->user_dir, c->file.path);
}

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

static void take_out(search *s, candidate *c, bool older) {
  c->draft.older = older;
  if (c->role == LENT_OTHER && c->draft.items.count)
    bas_report(s->project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes-elsewhere",
                           .hint = "They are not put back, but copied to " PRJ_BACKUP_FOLDER "."},
               "There are other unsaved changes to this project too, made in \"%s\".", c->draft.root);
  BAS_PUSH(s->project->allocator, s->out, c->draft);
  c->draft = (prj_draft){0};
}

// One of this folder. The first main one counts, and all others go once a newer list is written.
static void deal_with_own(search *s, candidate *c) {
  prj_draft_state *state = s->state;
  bool whole = !c->damaged.bytes, main = c->role == OWN_MAIN;
  if (main && whole && !c->named && !state->list.path[0]) {
    state->list = c->file;
    take_out(s, c, false);
    return;
  }
  // Without a copy it stays, unnamed, and the next open tries again.
  if (!whole && !c->named && !set_list_aside(s->project, &c->damaged, c->file.path)) return;
  BAS_PUSH(s->project->allocator, &state->old, c->file);
  if (whole && !c->named) take_out(s, c, main);
}

// One of another folder, or of nobody that is known. It stays.
static void deal_with_other(search *s, candidate *c) {
  bool known = c->status == TLS_OS_OK && !c->damaged.bytes;
  if ((known && is_empty(&c->draft)) || (c->owner == OWNER_THERE && !c->named)) return;
  if (!c->named && c->role == LEFT) {
    say_unknown(s->project, c);
    return;
  }
  BAS_PUSH(s->project->allocator, &s->state->borrowed, c->file);
  if (!c->named) take_out(s, c, c->role == LENT_OTHER);
}

static bool names_all(const prj_draft *list, const prj_draft_list *files, int count) {
  for (int i = 0; i < count; i++) {
    int k = 0;
    while (k < list->taken.count && list->taken.items[k] != files[i].number) k++;
    if (k == list->taken.count) return false;
  }
  return true;
}

static void deal_with_all(search *s) {
  const candidate *newest = give_roles(s);
  if (newest)
    bas_report(
        s->project->diag,
        (spfx_diag){.severity = SPFX_WARNING,
                    .code = "project.kept-changes",
                    .hint = "Look them over, then save. That folder keeps them too, if it comes back."},
        "The unsaved changes made in \"%s\" are here now, because that folder is gone or can't be found.",
        newest->draft.root);
  if (s->found.count) qsort(s->found.items, (size_t)s->found.count, sizeof(candidate), by_role);
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    if (c->owner == OWNER_US)
      deal_with_own(s, c);
    else
      deal_with_other(s, c);
  }
  // If the list that counts keeps nothing and names all the others, no newer one is needed.
  prj_draft_state *state = s->state;
  const prj_draft *list = state->list.path[0] ? &s->out->items[0] : NULL;
  state->over = list && is_empty(list) && names_all(list, state->old.items, state->old.count) &&
                names_all(list, state->borrowed.items, state->borrowed.count);
}

tls_os_status prj_draft_find(spfx_project *project, prj_drafts *out, char where[PRJ_DRAFT_WHERE]) {
  spfx_allocator a = project->allocator;
  search s = {.project = project, .state = prj_draft_state_of(project), .out = out};
  *out = (prj_drafts){0};
  SDL_snprintf(where, PRJ_DRAFT_WHERE, "%s/%s", project->user_dir, FOLDER);
  tls_os_list list;
  tls_os_status status = prj_user_list(project, FOLDER, &list);
  if (status != TLS_OS_OK) return status;
  read_all(&s, &list);
  tls_os_list_free(&list);
  find_named(&s);
  for (int i = 0; i < s.found.count && status == TLS_OS_OK; i++) {
    const candidate *c = &s.found.items[i];
    if (c->status == TLS_OS_OK || c->named || !is_ours(project, &c->name)) continue;
    status = c->status;
    if (c->draft.root) // It could be read, but not whose it is.
      SDL_strlcpy(where, c->draft.root, PRJ_DRAFT_WHERE);
    else
      SDL_snprintf(where, PRJ_DRAFT_WHERE, "%s/%s", project->user_dir, c->file.path);
  }
  if (status == TLS_OS_OK) deal_with_all(&s);
  for (int i = 0; i < s.found.count; i++) {
    prj_draft_free(a, &s.found.items[i].draft);
    tls_os_data_free(a, &s.found.items[i].damaged);
  }
  BAS_ARRAY_FREE(a, &s.found);
  return status;
}
