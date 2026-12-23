// Which lists of unsaved edits (draft.c) belong to a project folder.
//
// They lie in the user folder as drafts/<project ID>-<number of the folder>.draft. A window that could not
// write there puts its list beside it, with one more number behind these.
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

// ---- Looking through the lists ----

typedef struct candidate {
  const char *path;
  list_name name;
  int64_t modified_ns;
} candidate;

typedef struct search {
  BAS_ARRAY(candidate) found;
} search;

static bool no_folder(void *user, const char *path) {
  (void)user;
  (void)path;
  return false;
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
  search s = {0};
  for (int i = 0; i < list.count; i++)
    if (read_name(list.items[i].path, &name) && same_folder(&name, &mine))
      BAS_PUSH(a, &s.found, (candidate){list.items[i].path, name, list.items[i].info.modified_ns});
  if (s.found.count) qsort(s.found.items, (size_t)s.found.count, sizeof(candidate), by_age);
  for (int i = 0; i < s.found.count; i++) add_name(out, a, s.found.items[i].path);
  BAS_ARRAY_FREE(a, &s.found);
  tls_os_list_free(&list);
}
