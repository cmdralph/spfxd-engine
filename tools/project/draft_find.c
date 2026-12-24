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

// The ID of the project in a folder. Zero if its file doesn't tell.
static tls_os_status read_project_id(spfx_project *project, const char *root, spfx_id *id, bool *damaged) {
  const tls_os *os = &project->os;
  tls_os_data text;
  *id = (spfx_id){0};
  *damaged = false;
  tls_os_status status = os->read_file(os->user, root, PRJ_FILE, PRJ_MAX_TEXT, project->allocator, &text);
  if (status != TLS_OS_OK) return status;
  prj_identity found = prj_identify(project, PRJ_FILE, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  *damaged = found.damaged;
  if (!prj_project_id(&found, id) || (found.damaged && !found.id.value)) *id = (spfx_id){0};
  return TLS_OS_OK;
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
  // If the path was on this disk the folder was renamed. If not even the top of the path is there, the disk
  // got another letter or it is another.
  if (status == TLS_OS_NOT_FOUND || status == TLS_OS_WRONG_KIND)
    return same && disk_above(os, root) == project->device ? OWNER_US : OWNER_AWAY;
  *failed = status;
  if (status != TLS_OS_OK) return OWNER_UNKNOWN;
  // A folder that took the place of the one the list was written for has another number. That one may be
  // back under another name.
  if (there.device == project->device && there.file == project->number)
    return name->folder == project->number ? OWNER_US : OWNER_BEFORE;
  bool numbered = there.file == name->folder;
  if (same && !numbered && there.device != project->device) return OWNER_AWAY;
  // Its project file says whether the project is still in it. If that can't be read, the number decides.
  spfx_id id;
  bool damaged;
  status = read_project_id(project, root, &id, &damaged);
  bool holds_it = status == TLS_OS_OK && id.value == name->project.value;
  // This folder was renamed, and the other took its place. Or that one is the project, whose folder was
  // replaced, and this one a copy that got the number of the first: a number that is free may be given again.
  // But at the path where this window opened the project, the first folder was its own.
  const char *opened_at = prj_draft_state_of(project)->root;
  if (same && !numbered) return holds_it && !(opened_at && !strcmp(root, opened_at)) ? OWNER_AWAY : OWNER_US;
  if (status == TLS_OS_NOT_FOUND) return OWNER_AWAY;
  if (status != TLS_OS_OK && numbered) return OWNER_THERE;
  *failed = status;
  if (status != TLS_OS_OK) return OWNER_UNKNOWN;
  if (id.value) return holds_it ? OWNER_THERE : OWNER_AWAY;
  return numbered ? OWNER_THERE : damaged ? OWNER_UNKNOWN : OWNER_AWAY;
}

// ---- Reading the lists ----

// In the order in which they are dealt with.
typedef enum role {
  OWN = 0,
  LENT,   // Of the folder whose edits are put back, because this one has none of its own that come first.
  BESIDE, // Of this folder, but lies apart and is older than those.
  OLDER,  // Of any other folder that is gone. Only to be copied.
  LEFT    // Another folder's, or that can't be told.
} role;

typedef enum naming {
  NOT_NAMED = 0,
  NAMED_AWAY,      // By a folder that is away and may have been a copy. It is put back, and that is said.
  NAMED_ELSEWHERE, // Another folder of this project dealt with it. It is only copied, and said.
  NAMED            // It was dealt with here.
} naming;

typedef struct candidate {
  prj_draft_list file;
  list_name name;
  int64_t modified_ns;
  tls_os_status status; // Of reading it and of looking at its folder.
  tls_os_data damaged;  // Its bytes, if they are no list.
  owner owner;
  bool here; // It was written for this folder, though maybe for another project in it.
  role role;
  naming named;
  const char *dealt_in; // With NAMED_AWAY that folder. It belongs to the list that says so.
  prj_draft draft;
} candidate;

typedef struct search {
  spfx_project *project;
  prj_draft_state *state;
  BAS_ARRAY(candidate) found;
  BAS_ARRAY(prj_draft_list) skipped; // Lists that are nothing to this folder under the project's present ID.
  prj_drafts *out;
  int main;       // Which of them is the list that counts. It needn't be the first.
  bool lent_main; // One of the role LENT was dealt with.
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
    c.here = c.owner == OWNER_US;
    // The number alone means little: a new project may have got that of a folder that is gone, and the top
    // folders of all disks have the same one.
    if (name->project.value != project->id.value && !shares_document(project, &c.draft)) {
      c.status = TLS_OS_OK;
      c.owner = OWNER_THERE;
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
    if (!numbered && name.project.value != project->id.value) {
      prj_draft_list file = {.number = name.number};
      SDL_strlcpy(file.path, list->items[i].path, sizeof(file.path));
      BAS_PUSH(project->allocator, &s->skipped, file);
      continue;
    }
    // Whoever's they are, so that the higher turn is the newer one wherever two of them meet again.
    if (numbered) s->state->turn = BAS_MAX(s->state->turn, (uint32_t)name.turn);
    read_list(s, &list->items[i], &name);
  }
}

// ---- What is to become of them ----

static bool same_folder(const candidate *a, const candidate *b) {
  const char *x = a->draft.root ? a->draft.root : "", *y = b->draft.root ? b->draft.root : "";
  return a->name.project.value == b->name.project.value && a->name.folder == b->name.folder && !strcmp(x, y);
}

// What it means for `c` that `by` names it. One of this folder may only be passed over if another of its own
// says so. Whoever was in this place before dealt with it if this folder got back a number that was free. Any
// other folder may have been a copy, of which this one knows nothing. If it is away, not even that can be
// told.
static naming named_by(const spfx_project *project, const candidate *c, const candidate *by) {
  bool ours = c->owner == OWNER_US || (c->owner == OWNER_UNKNOWN && is_ours(project, &c->name));
  if (by->here) return NAMED;
  if (by->owner == OWNER_BEFORE) return ours ? NAMED_ELSEWHERE : NAMED;
  if (ours) return by->owner == OWNER_AWAY ? NAMED_AWAY : NOT_NAMED;
  return same_folder(c, by) ? NAMED : by->owner == OWNER_AWAY ? NAMED_ELSEWHERE : NOT_NAMED;
}

static void find_named(search *s) {
  bas_map places; // By the number of each, one more than where it is.
  bas_map_init(&places, s->project->allocator);
  for (int i = 0; i < s->found.count; i++)
    bas_map_set(&places, s->found.items[i].file.number, (uint64_t)i + 1);
  for (int i = 0; i < s->found.count; i++) {
    const candidate *by = &s->found.items[i];
    for (int k = 0; k < by->draft.taken.count; k++) {
      uint64_t place = 0;
      if (!bas_map_get(&places, by->draft.taken.items[k], &place)) continue;
      candidate *c = &s->found.items[place - 1];
      naming named = named_by(s->project, c, by);
      if (named == NAMED_AWAY) c->dealt_in = by->draft.root;
      c->named = BAS_MAX(c->named, named);
    }
  }
  bas_map_free(&places);
}

static bool is_settled(const candidate *c) {
  return c->named >= NAMED_ELSEWHERE;
}

static bool has_named(const candidate *by, const candidate *c) {
  for (int i = 0; i < by->draft.taken.count; i++)
    if (by->draft.taken.items[i] == c->file.number) return true;
  return false;
}

static bool is_lent(const spfx_project *project, const candidate *c) {
  // Every project without an ID of its own has this one, so it says nothing about who made the list.
  bool nameless = c->name.project.value == spfx_id_derive_name((spfx_id){0}, PRJ_FILE).value;
  return c->owner == OWNER_BEFORE ||
         (c->owner == OWNER_AWAY && (!nameless || c->name.folder == project->number));
}

// The newest list with edits of all that can be borrowed. NULL if there is none.
static const candidate *newest_borrowed(const search *s) {
  const candidate *newest = NULL;
  for (int i = 0; i < s->found.count; i++) {
    const candidate *c = &s->found.items[i];
    if (c->role == OLDER && !is_settled(c) && c->draft.items.count &&
        (!newest || c->modified_ns > newest->modified_ns))
      newest = c;
  }
  return newest;
}

// Whether a list holds edits of this folder that keep borrowed ones from being put back. Its main list always
// does, one apart if it is the newer one.
static bool comes_before(const candidate *c, const candidate *borrowed) {
  return c->owner == OWNER_US && !is_settled(c) && c->draft.items.count &&
         (c->name.turn || c->modified_ns > borrowed->modified_ns);
}

static void give_roles(search *s) {
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    c->role = c->owner == OWNER_US ? OWN : is_lent(s->project, c) ? OLDER : LEFT;
  }
  const candidate *newest = newest_borrowed(s);
  if (!newest) return;
  for (int i = 0; i < s->found.count; i++)
    if (comes_before(&s->found.items[i], newest)) return;
  for (int i = 0; i < s->found.count; i++) {
    candidate *c = &s->found.items[i];
    if (c->role == OLDER && !is_settled(c) && same_folder(c, newest)) c->role = LENT;
    if (c->role == OWN && !c->name.turn) c->role = BESIDE;
  }
  // What lies apart here is only copied if the edits that are put back were made on top of it.
  for (int i = 0; i < s->found.count; i++)
    for (int k = 0; k < s->found.count; k++) {
      candidate *c = &s->found.items[i];
      if (c->owner == OWNER_US && !is_settled(c) && s->found.items[k].role == LENT &&
          has_named(&s->found.items[k], c))
        c->named = NAMED_ELSEWHERE;
    }
}

// Those apart come last of their role, because they have the turn 0.
static int by_role(const void *a, const void *b) {
  const candidate *x = a, *y = b;
  if (x->role != y->role) return x->role < y->role ? -1 : 1;
  if (x->name.turn != y->name.turn) return x->name.turn > y->name.turn ? -1 : 1;
  if (x->modified_ns != y->modified_ns) return x->modified_ns > y->modified_ns ? -1 : 1;
  return strcmp(x->file.path, y->file.path);
}

static void say_left(const spfx_project *project, const candidate *c) {
  char hint[PRJ_DRAFT_ROOT_MAX + 256] = "If you don't need them, delete that file.";
  const char *root = c->draft.root;
  if (!c->here)
    SDL_snprintf(hint, sizeof(hint),
                 "Open the project in the folder where they were made%s%s%s. If you don't need them, delete "
                 "that file.",
                 root ? ", \"" : "", root ? root : "", root ? "\"" : "");
  bas_report(
      project->diag,
      (spfx_diag){.severity = SPFX_WARNING, .code = "project.kept-changes-elsewhere", .hint = hint},
      c->here
          ? "The file \"%s/%s\" holds unsaved changes to another project that was in this folder, so they "
            "were left there."
          : "The file \"%s/%s\" holds unsaved changes that may belong to this project, but that can't be "
            "told for sure, so they were left there.",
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
  spfx_allocator a = s->project->allocator;
  if (c->named == NAMED_ELSEWHERE)
    c->draft.older = "were not put back, because another folder of this project had dealt with them";
  else if (older)
    c->draft.older = "were not put back, because others come first";
  c->draft.lent = c->owner != OWNER_US;
  if (c->named == NAMED_AWAY)
    c->draft.dealt_in = (char *)prj_draft_copy(a, c->dealt_in, strlen(c->dealt_in)).bytes;
  BAS_PUSH(a, s->out, c->draft);
  c->draft = (prj_draft){0};
}

// Whatever a list of this folder names stays named when it goes, also what isn't looked at now: the project
// may get the ID again under which that counts.
static void keep_names(search *s, const candidate *c) {
  for (int i = 0; i < c->draft.taken.count; i++)
    for (int k = 0; k < s->skipped.count; k++) {
      if (s->skipped.items[k].number != c->draft.taken.items[i]) continue;
      BAS_PUSH(s->project->allocator, &s->state->borrowed, s->skipped.items[k]);
      s->skipped.items[k] = s->skipped.items[--s->skipped.count];
      break;
    }
}

// One of this folder. The first main one counts, and all others go once a newer list is written.
static void deal_with_own(search *s, candidate *c) {
  prj_draft_state *state = s->state;
  bool whole = !c->damaged.bytes, main = c->name.turn;
  keep_names(s, c);
  if (main && whole && !is_settled(c) && !state->list.path[0]) {
    state->list = c->file;
    s->main = s->out->count;
    take_out(s, c, false);
    return;
  }
  // Without a copy it stays, unnamed, and the next open tries again.
  if (!whole && c->named != NAMED && !set_list_aside(s->project, &c->damaged, c->file.path)) return;
  BAS_PUSH(s->project->allocator, &state->old, c->file);
  if (whole && c->named != NAMED) take_out(s, c, main);
}

// One of another folder, or of nobody that is known. It stays.
static void deal_with_other(search *s, candidate *c) {
  bool known = c->status == TLS_OS_OK && !c->damaged.bytes;
  bool older = c->role == OLDER || (c->name.turn && s->lent_main);
  if (c->role == LENT && c->name.turn) s->lent_main = true;
  if (known && is_empty(&c->draft)) return;
  if (c->role == LEFT && c->named != NAMED) {
    if (c->owner != OWNER_THERE || (c->here && c->draft.items.count)) say_left(s->project, c);
    return;
  }
  BAS_PUSH(s->project->allocator, &s->state->borrowed, c->file);
  if (c->named != NAMED) take_out(s, c, older);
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
  give_roles(s);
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
  const prj_draft *list = state->list.path[0] ? &s->out->items[s->main] : NULL;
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
    if (c->status == TLS_OS_OK || c->named == NAMED || !is_ours(project, &c->name)) continue;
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
  BAS_ARRAY_FREE(a, &s.skipped);
  return status;
}
