// Which lists of unsaved edits (draft.c) belong to a project folder.
//
// They lie in the user folder as drafts/<project ID>-<number of the folder>.draft. A window that could not
// write there puts its list beside it, with one more number behind these. A folder that was moved to another
// disk or unpacked from a copy has a new number, and one whose project.toml was mended may have a new ID. So
// if nothing has this folder's name, the lists of folders that are gone are looked through.
#include "project/project.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#ifdef _WIN32
#include <wchar.h>
#endif

#define FOLDER "drafts"
#define ENDING ".draft"

enum { ID_SIZE = SPFX_ID_TEXT_SIZE - 1, NUMBER_SIZE = 16 };

// ---- Names ----

typedef struct list_name {
  spfx_id project;
  uint64_t number; // Of the folder.
  bool beside;
} list_name;

static bool read_number(const char *text, uint64_t *out) {
  *out = 0;
  for (int i = 0; i < NUMBER_SIZE; i++) {
    char c = text[i];
    if ((c < '0' || c > '9') && (c < 'a' || c > 'f')) return false;
    *out = *out << 4 | (uint64_t)(c <= '9' ? c - '0' : c - 'a' + 10);
  }
  return true;
}

// False for anything that isn't a list, such as what a crash left of one that was being written.
static bool read_name(const char *path, list_name *out) {
  size_t size = strlen(path);
  const size_t before = sizeof(FOLDER "/") - 1, plain = before + ID_SIZE + 1 + NUMBER_SIZE;
  const size_t ending = sizeof(ENDING) - 1, longer = 1 + NUMBER_SIZE;
  if ((size != plain + ending && size != plain + longer + ending) || size >= PRJ_USER_NAME ||
      strncmp(path, FOLDER "/", before) != 0 || strcmp(path + size - ending, ENDING) != 0)
    return false;
  char id[SPFX_ID_TEXT_SIZE] = "";
  uint64_t unused;
  memcpy(id, path + before, ID_SIZE);
  out->project = spfx_id_parse(id);
  out->beside = size != plain + ending;
  return out->project.value && path[before + ID_SIZE] == '-' &&
         read_number(path + before + ID_SIZE + 1, &out->number) &&
         (!out->beside || (path[plain] == '-' && read_number(path + plain + 1, &unused)));
}

bool prj_draft_name(spfx_project *project, bool beside, char out[PRJ_USER_NAME]) {
  char ending[1 + NUMBER_SIZE + sizeof(ENDING)] = ENDING;
  uint64_t number;
  if (beside) {
    if (project->os.random_u64(project->os.user, &number) != TLS_OS_OK) return false;
    SDL_snprintf(ending, sizeof(ending), "-%016llx" ENDING, (unsigned long long)number);
  }
  return prj_user_file(project, FOLDER, ending, out);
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

typedef enum whereabouts {
  FOLDER_HERE,   // It is this one, whatever its number was.
  FOLDER_THERE,  // It is still there, so its list is not ours.
  FOLDER_GONE,   // No project with that ID is there any more.
  FOLDER_UNKNOWN // That can't be told.
} whereabouts;

// The path comes from a file that anyone may have changed. Nothing is done with it but this.
static whereabouts look_for(spfx_project *project, const char *root, spfx_id id) {
  const tls_os *os = &project->os;
  tls_os_info there, here;
  if (!root || os->info(os->user, project->root, "", &here) != TLS_OS_OK) return FOLDER_UNKNOWN;
  tls_os_status status = os->info(os->user, root, "", &there);
  if (status == TLS_OS_NOT_FOUND || status == TLS_OS_WRONG_KIND) return FOLDER_GONE;
  if (status != TLS_OS_OK) return FOLDER_UNKNOWN;
  if (there.device == here.device && there.file == here.file) return FOLDER_HERE;
  tls_os_data text;
  status = os->read_file(os->user, root, PRJ_FILE, PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_NOT_FOUND) return FOLDER_GONE;
  if (status != TLS_OS_OK) return FOLDER_UNKNOWN;
  prj_identity found = prj_identify(project, PRJ_FILE, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  if (found.id.value == id.value) return FOLDER_THERE;
  return found.damaged ? FOLDER_UNKNOWN : FOLDER_GONE;
}

// ---- Looking through the lists ----

typedef struct candidate {
  const char *path;
  list_name name;
  int64_t modified_ns;
  char *root;
  bool items; // It holds changes, not only notes.
} candidate;

typedef struct search {
  spfx_project *project;
  BAS_ARRAY(candidate) found;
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

static void add(search *s, const tls_os_entry *entry, const list_name *name, prj_draft *draft) {
  candidate found = {entry->path, *name, entry->info.modified_ns, draft->root, draft->items.count > 0};
  draft->root = NULL;
  BAS_PUSH(s->project->allocator, &s->found, found);
}

// Judges a list with the ID or the folder number of this project, but not with both.
static void judge(search *s, const tls_os_entry *entry, const list_name *name) {
  spfx_project *project = s->project;
  spfx_allocator a = project->allocator;
  tls_os_data data;
  prj_draft draft = {0};
  tls_os_status status =
      project->os.read_file(project->os.user, project->user_dir, entry->path, PRJ_DRAFT_LIMIT, a, &data);
  if (status == TLS_OS_NOT_FOUND) return;
  bool good = status == TLS_OS_OK && prj_draft_decode(a, data.bytes, data.size, &draft) &&
              draft.project.value == name->project.value;
  tls_os_data_free(a, &data);
  whereabouts place = good ? look_for(project, draft.root, name->project) : FOLDER_UNKNOWN;
  // A new project may have got the number of an old folder. That one's list has none of its documents.
  bool same_id = name->project.value == project->id.value;
  bool related = same_id || shares_document(project, &draft);
  // Every project without an ID of its own has this one, so it says nothing about who made the list.
  bool nameless = same_id && name->project.value == spfx_id_derive_name((spfx_id){0}, PRJ_FILE).value;
  if (related && (place == FOLDER_HERE || (place == FOLDER_GONE && !nameless)))
    add(s, entry, name, &draft);
  else if (place != FOLDER_THERE && (related || place == FOLDER_HERE))
    say_unknown(project, entry->path, draft.root);
  prj_draft_free(a, &draft);
}

static bool same_folder(const list_name *a, const list_name *b) {
  return a->project.value == b->project.value && a->number == b->number;
}

// In the order to put them back: what lies beside a list was written because that one was in the way, so it
// is newer whatever the clock said.
static int by_age(const void *a, const void *b) {
  const candidate *x = a, *y = b;
  if (x->name.beside != y->name.beside) return (int)x->name.beside - (int)y->name.beside;
  if (x->modified_ns != y->modified_ns) return x->modified_ns < y->modified_ns ? -1 : 1;
  return strcmp(x->path, y->path);
}

static void add_name(prj_draft_names *out, spfx_allocator a, const char *path) {
  prj_draft_named named = {0};
  SDL_strlcpy(named.path, path, sizeof(named.path));
  BAS_PUSH(a, out, named);
}

// Of the lists of other folders, takes those of the one that was worked on last, and says where the rest are.
static void choose(const search *s, const list_name *mine, prj_draft_names *out) {
  const spfx_project *project = s->project;
  const candidate *newest = NULL;
  for (int i = 0; i < s->found.count; i++)
    if (!newest || s->found.items[i].modified_ns > newest->modified_ns) newest = &s->found.items[i];
  bool said = same_folder(&newest->name, mine);
  for (int i = 0; i < s->found.count; i++) {
    const candidate *c = &s->found.items[i];
    if (!same_folder(&c->name, &newest->name)) {
      bas_report(project->diag,
                 (spfx_diag){.severity = SPFX_WARNING,
                             .code = "project.kept-changes-elsewhere",
                             .hint =
                                 "They come back when the project is opened with nothing else unsaved. If "
                                 "you don't need them, delete that file."},
                 "There are older unsaved changes to this project, made in \"%s\". They are in \"%s/%s\".",
                 c->root, project->user_dir, c->path);
      continue;
    }
    add_name(out, project->allocator, c->path);
    if (said || !c->items) continue;
    said = true;
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes",
                           .hint = "Look them over, then save."},
               "The unsaved changes made in \"%s\" are here now, because this folder took the place of that "
               "one.",
               c->root);
  }
}

void prj_draft_find(spfx_project *project, prj_draft_names *out) {
  spfx_allocator a = project->allocator;
  char own[PRJ_USER_NAME];
  list_name mine, name;
  *out = (prj_draft_names){0};
  if (!prj_draft_name(project, false, own) || !read_name(own, &mine)) return;
  tls_os_list list;
  tls_os_status status = project->os.list(project->os.user, project->user_dir, FOLDER,
                                          &(tls_os_list_desc){.enter = no_folder}, a, &list);
  if (status != TLS_OS_OK) { // Reading the one with our name says why, if there is anything to say.
    add_name(out, a, own);
    return;
  }
  search s = {.project = project};
  prj_draft none = {0};
  for (int i = 0; i < list.count; i++)
    if (read_name(list.items[i].path, &name) && same_folder(&name, &mine))
      add(&s, &list.items[i], &name, &none);
  bool looked = s.found.count > 0;
  for (int i = 0; i < list.count && !looked; i++)
    if (read_name(list.items[i].path, &name) &&
        (name.project.value == mine.project.value || name.number == mine.number))
      judge(&s, &list.items[i], &name);
  if (s.found.count) {
    qsort(s.found.items, (size_t)s.found.count, sizeof(candidate), by_age);
    choose(&s, &mine, out);
  }
  for (int i = 0; i < s.found.count; i++)
    if (s.found.items[i].root) bas_free(a, s.found.items[i].root, strlen(s.found.items[i].root) + 1);
  BAS_ARRAY_FREE(a, &s.found);
  tls_os_list_free(&list);
}
