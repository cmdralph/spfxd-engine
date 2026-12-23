// Which lists of unsaved edits (draft.c) belong to a project folder.
//
// They lie in the user folder as drafts/<project ID>-<number of the folder>-<hash of its path>.draft. The
// number alone is not enough: the top folders of two disks usually have the same one. A window that could not
// write there puts its list beside it, with a random number in place of the hash, and older versions wrote
// neither. So of all lists with this folder's ID and number, the path that stands in them decides.
//
// A folder that was moved to another disk or unpacked from a copy has a new number, and one whose
// project.toml was mended may have a new ID. So if there is no list for this folder, those of folders that
// are gone are looked through.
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
  return out->project.value && path[before + ID_SIZE] == '-' &&
         read_number(path + before + ID_SIZE + 1, &out->number) &&
         (size == plain + ending || (path[plain] == '-' && read_number(path + plain + 1, &unused)));
}

bool prj_draft_name(const spfx_project *project, const char *root, bool beside, char out[PRJ_USER_NAME]) {
  char ending[1 + NUMBER_SIZE + sizeof(ENDING)] = ENDING;
  uint64_t number = 0;
  if (beside && project->os.random_u64(project->os.user, &number) != TLS_OS_OK) return false;
  if (!beside && root) {
    char folded[PRJ_DRAFT_ROOT_MAX + 1];
    SDL_strlcpy(folded, root, sizeof(folded));
    // Windows finds a folder under every spelling, and two windows must not take one for two.
    for (char *c = folded; *root != '/' && *c; c++) *c = (char)SDL_tolower((unsigned char)*c);
    tls_sha256 hash = tls_sha256_of(folded, strlen(folded));
    for (int i = 0; i < 8; i++) number = number << 8 | hash.bytes[i];
  }
  if (beside || root) SDL_snprintf(ending, sizeof(ending), "-%016llx" ENDING, (unsigned long long)number);
  return prj_user_name(project, FOLDER, ending, out);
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
  FOLDER_GONE,   // It isn't there any more, and this one may have taken its place.
  FOLDER_AWAY,   // It can't be seen now, as when its disk isn't connected.
  FOLDER_UNKNOWN // That can't be told.
} whereabouts;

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

// Where a folder that isn't at its path can be. A renamed one is this one if it was on the same disk, since
// numbers are given once on each. For any other, only a parent that is still there shows that it was removed:
// otherwise its whole disk may be away.
static whereabouts judge_missing(const spfx_project *project, const char *root, bool same_number) {
  tls_os_info above;
  if (!same_number) return look_above(&project->os, root, false, &above) ? FOLDER_GONE : FOLDER_AWAY;
  // Not even a top: the disk got another letter, or it is another disk. Then it is taken, but said.
  if (!look_above(&project->os, root, true, &above)) return FOLDER_GONE;
  return above.device == project->device ? FOLDER_HERE : FOLDER_AWAY;
}

// The path comes from a file that anyone may have changed. Nothing is done with it but this.
static whereabouts look_for(spfx_project *project, const char *root, const list_name *name) {
  const tls_os *os = &project->os;
  bool same_number = name->project.value == project->id.value && name->number == project->number;
  tls_os_info there;
  if (!root) return same_number ? FOLDER_HERE : FOLDER_UNKNOWN; // As the first version wrote it.
  tls_os_status status = os->info(os->user, root, "", &there);
  if (status == TLS_OS_NOT_FOUND || status == TLS_OS_WRONG_KIND)
    return judge_missing(project, root, same_number);
  if (status != TLS_OS_OK) return FOLDER_UNKNOWN;
  if (there.device == project->device && there.file == project->number) return FOLDER_HERE;
  // The number says that it is the same folder, whatever is in its project.toml right now.
  if (there.file == name->number) return FOLDER_THERE;
  if (same_number) return FOLDER_GONE; // Another folder took that place, and the one of the list is here.
  tls_os_data text;
  status = os->read_file(os->user, root, PRJ_FILE, PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_NOT_FOUND) return FOLDER_GONE;
  if (status != TLS_OS_OK) return FOLDER_UNKNOWN;
  prj_identity found = prj_identify(project, PRJ_FILE, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  spfx_id id;
  bool known = prj_project_id(&found, &id) && (found.id.value || !found.damaged);
  if (known && id.value == name->project.value) return FOLDER_THERE;
  return found.damaged ? FOLDER_UNKNOWN : FOLDER_GONE;
}

// ---- Looking through the lists ----

typedef struct candidate {
  prj_draft_named named;
  list_name name;
  int64_t modified_ns;
  char *root;
  prj_hashes contains;
  bool own;   // It has the name of this project's list.
  bool items; // It holds changes, not only notes.
  bool moved; // It was made in another folder.
} candidate;

typedef struct search {
  spfx_project *project;
  const char *own; // The name of this project's list.
  list_name mine;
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

static void say_away(const spfx_project *project, const char *path, const char *root) {
  bas_report(
      project->diag,
      (spfx_diag){.severity = SPFX_WARNING,
                  .code = "project.kept-changes-elsewhere",
                  .hint = "If it lies on another disk, connect that and open the project there."},
      "There are unsaved changes that were made in \"%s\". That folder can't be found right now, so they "
      "were left in \"%s/%s\".",
      root, project->user_dir, path);
}

// Whether a document of the list is one of this project's.
static bool shares_document(const spfx_project *project, const prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++)
    if (prj_file_of(project, draft->items.items[i].doc)) return true;
  return false;
}

static void add(search *s, const tls_os_entry *entry, const list_name *name, const tls_sha256 *hash,
                prj_draft *draft, bool moved) {
  candidate found = {.name = *name,
                     .modified_ns = entry->info.modified_ns,
                     .root = draft->root,
                     .contains = draft->contains,
                     .own = !strcmp(entry->path, s->own),
                     .items = draft->items.count > 0,
                     .moved = moved};
  SDL_strlcpy(found.named.path, entry->path, sizeof(found.named.path));
  found.named.hash = *hash;
  draft->root = NULL;
  draft->contains = (prj_hashes){0};
  BAS_PUSH(s->project->allocator, &s->found, found);
}

static bool same_folder(const list_name *a, const list_name *b) {
  return a->project.value == b->project.value && a->number == b->number;
}

// Judges a list with the ID or the folder number of this project.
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
  tls_sha256 hash = status == TLS_OS_OK ? tls_sha256_of(data.bytes, data.size) : (tls_sha256){0};
  tls_os_data_free(a, &data);
  whereabouts place = FOLDER_UNKNOWN;
  if (!strcmp(entry->path, s->own))
    place = FOLDER_HERE; // Also if it can't be read, which whoever puts it back has to say.
  else if (good)
    place = look_for(project, draft.root, name);
  bool same_id = name->project.value == project->id.value, same = same_folder(name, &s->mine);
  // A new project may have got the number of an old folder. That one's list has none of its documents.
  bool related = same_id || shares_document(project, &draft);
  // Every project without an ID of its own has this one, so it says nothing about who made the list.
  bool nameless = same_id && name->project.value == spfx_id_derive_name((spfx_id){0}, PRJ_FILE).value;
  if (related && (place == FOLDER_HERE || (place == FOLDER_GONE && (same || !nameless))))
    add(s, entry, name, &hash, &draft, place != FOLDER_HERE || !same);
  else if (place == FOLDER_AWAY && related)
    say_away(project, entry->path, draft.root);
  else if (place != FOLDER_THERE && (related || place == FOLDER_HERE))
    say_unknown(project, entry->path, draft.root);
  prj_draft_free(a, &draft);
}

// In the order to put them back: what lies beside a list was written because that one was in the way, so it
// is newer whatever the clock said.
static int by_age(const void *a, const void *b) {
  const candidate *x = a, *y = b;
  if (x->own != y->own) return (int)y->own - (int)x->own;
  if (x->modified_ns != y->modified_ns) return x->modified_ns < y->modified_ns ? -1 : 1;
  return strcmp(x->named.path, y->named.path);
}

static void find_contained(search *s) {
  for (int i = 0; i < s->found.count; i++)
    for (int k = 0; k < s->found.count; k++)
      if (prj_hash_in(&s->found.items[k].contains, &s->found.items[i].named.hash))
        s->found.items[i].named.contained = true;
}

// The one that was written last, but rather one that holds something: an empty one only says of others that
// they are over.
static const candidate *find_newest(const search *s) {
  const candidate *newest = NULL;
  for (int i = 0; i < s->found.count; i++) {
    const candidate *c = &s->found.items[i];
    if (c->named.contained) continue;
    if (!newest || c->items > newest->items ||
        (c->items == newest->items && c->modified_ns > newest->modified_ns))
      newest = c;
  }
  return newest;
}

// Takes the lists of the folder that was worked on last, which is this one if it has any, and says where the
// rest are.
static void choose(const search *s, prj_draft_names *out) {
  const spfx_project *project = s->project;
  const candidate *newest = find_newest(s);
  bool said = false;
  for (int i = 0; i < s->found.count && newest; i++) {
    const candidate *c = &s->found.items[i];
    if (!same_folder(&c->name, &newest->name)) {
      if (c->named.contained || !c->items) continue;
      bas_report(project->diag,
                 (spfx_diag){.severity = SPFX_WARNING,
                             .code = "project.kept-changes-elsewhere",
                             .hint =
                                 "They come back when the project is opened with nothing else unsaved. If "
                                 "you don't need them, delete that file."},
                 "There are older unsaved changes to this project, made in \"%s\". They are in \"%s/%s\".",
                 c->root, project->user_dir, c->named.path);
      continue;
    }
    BAS_PUSH(project->allocator, out, c->named);
    if (said || !c->items || !c->moved || c->named.contained) continue;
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

void prj_draft_find(spfx_project *project, const char *own, prj_draft_names *out) {
  spfx_allocator a = project->allocator;
  search s = {.project = project, .own = own, .mine = {project->id, project->number}};
  list_name name;
  *out = (prj_draft_names){0};
  tls_os_list list;
  tls_os_status status = project->os.list(project->os.user, project->user_dir, FOLDER,
                                          &(tls_os_list_desc){.enter = no_folder}, a, &list);
  if (status != TLS_OS_OK) { // Reading the one with our name says why, if there is anything to say.
    prj_draft_named named = {0};
    SDL_strlcpy(named.path, own, sizeof(named.path));
    BAS_PUSH(a, out, named);
    return;
  }
  for (int i = 0; i < list.count; i++)
    if (read_name(list.items[i].path, &name) && same_folder(&name, &s.mine)) judge(&s, &list.items[i], &name);
  bool looked = s.found.count > 0;
  for (int i = 0; i < list.count && !looked; i++)
    if (read_name(list.items[i].path, &name) && !same_folder(&name, &s.mine) &&
        (name.project.value == s.mine.project.value || name.number == s.mine.number))
      judge(&s, &list.items[i], &name);
  if (s.found.count) {
    find_contained(&s);
    qsort(s.found.items, (size_t)s.found.count, sizeof(candidate), by_age);
    choose(&s, out);
  }
  for (int i = 0; i < s.found.count; i++) {
    candidate *c = &s.found.items[i];
    if (c->root) bas_free(a, c->root, strlen(c->root) + 1);
    BAS_ARRAY_FREE(a, &c->contains);
  }
  BAS_ARRAY_FREE(a, &s.found);
  tls_os_list_free(&list);
}
