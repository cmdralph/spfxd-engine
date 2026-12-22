// Finding the files of a project, at first and after every change, and giving each its ID.
//
// A sync compares what lies below some paths with what is known, then settles who owns which ID: a file that
// went while another came with the same ID has moved, and of two files with one ID only the first counts.
#include "import/cook.h"
#include "project/project.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

// ---- Looking up ----

prj_file *prj_file_of(const spfx_project *project, spfx_id id) {
  uint64_t file;
  return bas_map_get(&project->by_id, id.value, &file) ? (prj_file *)(uintptr_t)file : NULL;
}

bool prj_file_missing(const prj_file *file) {
  return !file->main.there;
}

// Index of the first file whose path is not before this one.
static int first_at(const spfx_project *project, const char *path) {
  int low = 0, high = project->files.count;
  while (low < high) {
    int middle = low + (high - low) / 2;
    if (strcmp(project->files.items[middle]->path, path) < 0)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}

prj_file *prj_file_at(const spfx_project *project, const char *path) {
  prj_file *remembered = NULL;
  for (int i = first_at(project, path); i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    if (strcmp(file->path, path) != 0) break;
    if (!prj_file_missing(file)) return file;
    if (!remembered) remembered = file;
  }
  return remembered;
}

const char *prj_text_path(const prj_file *file, char out[TLS_PATH_BUFFER]) {
  // Room for a path that is too long is refused by the file calls, never cut to another name.
  size_t len = strlen(file->path);
  const char *suffix = file->home == PRJ_HOME_SIDECAR ? PRJ_SIDECAR_SUFFIX : "";
  size_t suffix_len = strlen(suffix);
  if (len + suffix_len >= TLS_PATH_BUFFER) {
    out[0] = 0;
    return out;
  }
  memcpy(out, file->path, len);
  memcpy(out + len, suffix, suffix_len + 1);
  return out;
}

prj_stamp *prj_text_stamp(prj_file *file) {
  return file->home == PRJ_HOME_SIDECAR ? &file->sidecar : &file->main;
}

void prj_stamp_of(prj_stamp *stamp, tls_os_status status, const tls_os_info *info) {
  *stamp = (prj_stamp){0};
  if (status == TLS_OS_OK) *stamp = (prj_stamp){true, info->size, info->file, info->modified_ns};
}

static bool stamp_equal(const prj_stamp *a, const prj_stamp *b) {
  return a->there == b->there && a->size == b->size && a->file == b->file && a->modified_ns == b->modified_ns;
}

// ---- The list of files ----

static int by_path(const void *a, const void *b) {
  const prj_file *x = *(prj_file *const *)a, *y = *(prj_file *const *)b;
  int order = strcmp(x->path, y->path);
  return order ? order : (x->id.value > y->id.value) - (x->id.value < y->id.value);
}

static void sort_files(spfx_project *project) {
  if (project->files.count)
    qsort(project->files.items, (size_t)project->files.count, sizeof(prj_file *), by_path);
}

static prj_file *new_file(spfx_project *project, const char *path) {
  prj_file *file = BAS_NEW(project->allocator, prj_file);
  size_t size = strlen(path) + 1;
  file->path = memcpy(bas_alloc(project->allocator, size), path, size);
  BAS_PUSH(project->allocator, &project->files, file);
  return file;
}

void prj_file_free(spfx_project *project, prj_file *file) {
  bas_free(project->allocator, file->path, strlen(file->path) + 1);
  BAS_DELETE(project->allocator, file);
}

prj_file *prj_file_add(spfx_project *project, const char *path, const char *type, prj_home home, spfx_id id) {
  prj_file *file = new_file(project, path);
  file->type = prj_keep_type(project, type);
  file->home = home;
  file->id = id;
  bas_map_set(&project->by_id, id.value, (uintptr_t)file);
  sort_files(project);
  project->revision++;
  project->files_changed = true;
  return file;
}

// ---- What is on disk ----

typedef struct found_file {
  const char *path; // Of the asset, also for a sidecar.
  bool sidecar;
  bool named; // By the system: an equal stamp then doesn't mean equal content.
  prj_problem problem;
  prj_stamp stamp;
} found_file;

typedef struct sync {
  spfx_project *project;
  bas_arena names;
  BAS_ARRAY(found_file) found;
  uint32_t covered, seen; // Marks for prj_file.sweep.
  bool changed;
} sync;

static void add_found(sync *s, const char *path, const tls_os_info *info, prj_problem problem, bool named) {
  if (prj_ignored(path) || info->kind == TLS_KIND_OTHER) return;
  if (problem == PRJ_FINE && info->kind == TLS_KIND_LINK) problem = PRJ_LINK;
  if (problem == PRJ_FINE && info->kind != TLS_KIND_FILE) return;
  found_file found = {.problem = problem, .named = named};
  prj_stamp_of(&found.stamp, TLS_OS_OK, info);
  spfx_str name = bas_str(path);
  if (problem == PRJ_FINE && prj_is_sidecar(path)) {
    spfx_str base = {path, name.len - (sizeof(PRJ_SIDECAR_SUFFIX) - 1)};
    const char *copy = bas_arena_strdup(&s->names, base);
    // Documents and scripts say their own ID; a sidecar beside one means nothing.
    if (prj_home_of(copy) != PRJ_HOME_SIDECAR) return;
    found.path = copy;
    found.sidecar = true;
  } else {
    found.path = bas_arena_strdup(&s->names, name);
  }
  BAS_PUSH(s->project->allocator, &s->found, found);
}

// Temporary files of a save belong to it or to its manifest. After a day neither will come back for them.
static void note_stray(spfx_project *project, const tls_os_entry *entry, SDL_Time now) {
  size_t len = strlen(entry->path), suffix = sizeof(TLS_TEMP_SUFFIX) - 1;
  if (!entry->usable || entry->info.kind != TLS_KIND_FILE || len <= suffix ||
      strcmp(entry->path + len - suffix, TLS_TEMP_SUFFIX) != 0 ||
      entry->info.modified_ns > now - (int64_t)86400 * 1000000000)
    return;
  const char *path = bas_arena_strdup(&project->stray_names, (spfx_str){entry->path, len});
  BAS_PUSH(project->allocator, &project->strays, path);
}

static bool enter_folder(void *user, const char *path) {
  (void)user;
  return !prj_ignored(path);
}

static void cover(sync *s, const char *path, bool below) {
  spfx_project *project = s->project;
  size_t len = strlen(path);
  for (int i = first_at(project, path); i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    if (strncmp(file->path, path, len) != 0) break;
    if (!file->path[len] || (below && (!len || file->path[len] == '/'))) file->sweep = s->covered;
  }
}

static void list_folder(sync *s, const char *path) {
  spfx_project *project = s->project;
  tls_os_list list;
  tls_os_list_desc desc = {.enter = enter_folder};
  tls_os_status status =
      project->os.list(project->os.user, project->root, path, &desc, project->allocator, &list);
  if (status != TLS_OS_OK) {
    // What is known below it stays known: that it can't be seen doesn't mean that it is gone.
    if (status != TLS_OS_NOT_FOUND)
      bas_report(project->diag,
                 (spfx_diag){.severity = SPFX_ERROR,
                             .code = "project.unreadable-folder",
                             .hint = "Check that you may open it.",
                             .path = list.failed},
                 "The folder \"%s\" can't be read: %s.", list.failed[0] ? list.failed : project->root,
                 tls_os_explain(status));
    return;
  }
  cover(s, path, true);
  SDL_Time time = 0;
  bool timed = SDL_GetCurrentTime(&time);
  for (int i = 0; i < list.count; i++) {
    if (timed) note_stray(project, &list.items[i], time);
    add_found(s, list.items[i].path, &list.items[i].info, list.items[i].usable ? PRJ_FINE : PRJ_BAD_NAME,
              false);
  }
  tls_os_list_free(&list);
}

static void look_at(sync *s, const char *path) {
  spfx_project *project = s->project;
  if (!path[0]) {
    list_folder(s, path);
    return;
  }
  if (prj_ignored(path)) return;
  tls_os_info info;
  tls_os_status status = project->os.info(project->os.user, project->root, path, &info);
  if (status == TLS_OS_OK && info.kind == TLS_KIND_FOLDER) list_folder(s, path);
  if (status == TLS_OS_OK || status == TLS_OS_NOT_FOUND || status == TLS_OS_LINK)
    cover(s, path, status != TLS_OS_OK || info.kind != TLS_KIND_FOLDER);
  // A file and its sidecar are one asset, so they are always looked at together.
  char base[TLS_PATH_BUFFER + sizeof(PRJ_SIDECAR_SUFFIX)];
  size_t len = strlen(path);
  if (len >= TLS_PATH_BUFFER) return;
  memcpy(base, path, len + 1);
  if (prj_is_sidecar(path)) base[len -= sizeof(PRJ_SIDECAR_SUFFIX) - 1] = 0;
  cover(s, base, false);
  for (int sidecar = 0; sidecar < 2; sidecar++) {
    if (sidecar) memcpy(base + len, PRJ_SIDECAR_SUFFIX, sizeof(PRJ_SIDECAR_SUFFIX));
    if (project->os.info(project->os.user, project->root, base, &info) == TLS_OS_OK)
      add_found(s, base, &info, PRJ_FINE, true);
  }
}

static int by_found(const void *a, const void *b) {
  const found_file *x = a, *y = b;
  int order = strcmp(x->path, y->path);
  return order ? order : (int)x->sidecar - (int)y->sidecar;
}

// ---- Comparing ----

// What one path holds now.
typedef struct sight {
  const char *path;
  prj_problem problem;
  bool named;
  prj_stamp main, sidecar;
} sight;

// Reads the ID and type of a file whose stamps are current. False if it can't be read now.
static bool identify(sync *s, prj_file *file, prj_identity *out) {
  spfx_project *project = s->project;
  *out = (prj_identity){.type = file->type};
  if (!prj_text_stamp(file)->there) return true;
  char path[TLS_PATH_BUFFER];
  tls_os_data text;
  tls_os_status status = project->os.read_file(project->os.user, project->root, prj_text_path(file, path),
                                               PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_NOT_FOUND) return true; // Gone again; another event follows.
  if (status == TLS_OS_BUSY) tls_path_set_add(&project->hints, file->path);
  if (status != TLS_OS_OK) return false;
  *out = prj_identify(project, path, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  return true;
}

static void add_fresh(sync *s, const sight *now, bool quiet) {
  spfx_project *project = s->project;
  prj_file *file = new_file(project, now->path);
  file->news = PRJ_FRESH;
  file->sweep = s->seen;
  file->home = prj_home_of(now->path);
  file->type = prj_type_of(now->path);
  file->main = now->main;
  file->sidecar = now->sidecar;
  file->problem = now->problem;
  s->changed = true;
  if (file->problem == PRJ_FINE) {
    prj_identity found;
    if (!identify(s, file, &found)) {
      file->problem = PRJ_UNREADABLE;
    } else {
      file->suspect = found.damaged;
      if (file->home == PRJ_HOME_DOCUMENT && found.type) file->type = found.type;
      file->id = found.id.value ? found.id : prj_derived_id(project, file->path);
      if (!found.id.value && !strcmp(file->path, PRJ_FILE)) file->id = project->id;
      file->id_written = found.id.value != 0;
    }
  }
  if (file->problem != PRJ_FINE && !quiet) prj_report_problem(project, file);
}

static void forget(prj_file *file) {
  file->news = prj_file_missing(file) ? PRJ_NO_NEWS : PRJ_WENT;
  file->main = file->sidecar = (prj_stamp){0};
}

static bool has_identity(prj_problem problem) {
  return problem == PRJ_FINE || problem == PRJ_REPEATED_ID || problem == PRJ_CASE_TWIN;
}

// Compares a known file with what is there now.
static void compare(sync *s, prj_file *file, const sight *now) {
  file->sweep = s->seen;
  if (!has_identity(file->problem) || now->problem != PRJ_FINE) {
    if (file->problem == now->problem) return;
    bool quiet = file->problem == PRJ_UNREADABLE;
    forget(file);
    s->changed = true;
    add_fresh(s, now, quiet);
    return;
  }
  bool main = !stamp_equal(&file->main, &now->main), sidecar = !stamp_equal(&file->sidecar, &now->sidecar);
  if (!main && !sidecar && !now->named) return;
  prj_file old = *file;
  file->main = now->main;
  file->sidecar = now->sidecar;
  prj_identity found;
  if (!identify(s, file, &found)) {
    // Someone is writing it. The last good version stays.
    file->main = old.main, file->sidecar = old.sidecar;
    return;
  }
  if (found.id.value && found.id.value != file->id.value) {
    // Another asset has taken this place.
    file->main = old.main, file->sidecar = old.sidecar;
    forget(file);
    add_fresh(s, now, false);
    return;
  }
  bool document = file->home == PRJ_HOME_DOCUMENT, typed = strcmp(file->type, "file") != 0;
  // What was a document stays one, even if nothing in it says so any more.
  file->suspect = found.damaged || (document && typed && !found.type);
  if (found.id.value) {
    file->id_written = true;
    file->id_wanted = false;
  } else if (file->id_written && !file->suspect) {
    file->id_written = false;
    file->id_wanted = true;
  }
  if (document && found.type && !(typed && file->suspect)) file->type = found.type;
  if (old.main.there != file->main.there) s->changed = true;
  if (old.main.there && !file->main.there)
    file->news = PRJ_WENT;
  else
    file->news = main || sidecar ? PRJ_TOUCHED : PRJ_NAMED;
}

static void compare_all(sync *s) {
  if (s->found.count) qsort(s->found.items, (size_t)s->found.count, sizeof(found_file), by_found);
  int known = s->project->files.count; // Fresh ones are added behind these and don't disturb the search.
  for (int i = 0; i < s->found.count;) {
    sight now = {.path = s->found.items[i].path};
    for (; i < s->found.count && !strcmp(s->found.items[i].path, now.path); i++) {
      const found_file *found = &s->found.items[i];
      *(found->sidecar ? &now.sidecar : &now.main) = found->stamp;
      if (found->problem != PRJ_FINE) now.problem = found->problem;
      now.named |= found->named;
    }
    int added = s->project->files.count;
    s->project->files.count = known;
    prj_file *file = prj_file_at(s->project, now.path);
    s->project->files.count = added;
    if (file)
      compare(s, file, &now);
    else
      add_fresh(s, &now, false);
  }
  for (int i = 0; i < known; i++) {
    prj_file *file = s->project->files.items[i];
    if (file->sweep != s->covered) continue;
    if (!prj_file_missing(file) || file->sidecar.there) s->changed = true;
    forget(file);
  }
}

// ---- Settling ----

static int by_folded(const void *a, const void *b) {
  const prj_file *x = *(prj_file *const *)a, *y = *(prj_file *const *)b;
  int order = tls_path_compare_folded(x->path, y->path);
  if (order) return order;
  // The one that was fine before stays fine.
  bool x_new = x->news == PRJ_FRESH || x->problem != PRJ_FINE;
  bool y_new = y->news == PRJ_FRESH || y->problem != PRJ_FINE;
  return x_new != y_new ? (int)x_new - (int)y_new : strcmp(x->path, y->path);
}

static void find_twins(spfx_project *project) {
  spfx_allocator a = project->allocator;
  BAS_ARRAY(prj_file *) sorted = {0};
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    if (has_identity(file->problem) && !prj_file_missing(file)) BAS_PUSH(a, &sorted, file);
  }
  if (sorted.count) qsort(sorted.items, (size_t)sorted.count, sizeof(prj_file *), by_folded);
  const prj_file *first = NULL;
  for (int i = 0; i < sorted.count; i++) {
    prj_file *file = sorted.items[i];
    if (!first || tls_path_compare_folded(first->path, file->path) != 0) {
      first = file;
      if (file->problem == PRJ_CASE_TWIN) { // Its twin is gone.
        file->problem = PRJ_FINE;
        file->news = PRJ_FRESH;
      }
    } else if (file->problem != PRJ_CASE_TWIN) {
      file->problem = PRJ_CASE_TWIN;
      prj_report_problem(project, file);
    }
  }
  BAS_ARRAY_FREE(a, &sorted);
}

// The place of `gone` was taken over by `file`, which has the same ID: it moved.
static void move_file(spfx_project *project, prj_file *gone, prj_file *file) {
  file->known = gone->known;
  file->hash = gone->hash;
  file->refused = gone->refused;
  file->faulty = gone->faulty;
  file->conflicted = gone->conflicted;
  file->news = PRJ_TOUCHED;
  char path[TLS_PATH_BUFFER];
  if (spfx_store_state(project->store, file->id) != SPFX_DOC_NONE)
    spfx_store_moved(project->store, file->id, prj_text_path(file, path));
  prj_event(project, SPFX_PROJECT_MOVED, file->id);
}

// Decides who holds each ID. Files that were fine keep theirs, then come others in the order of their paths,
// then those that are gone.
static void settle(spfx_project *project) {
  find_twins(project);
  bas_map_clear(&project->by_id);
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    if (file->problem == PRJ_FINE && file->news != PRJ_FRESH && !prj_file_missing(file))
      bas_map_set(&project->by_id, file->id.value, (uintptr_t)file);
  }
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    bool waiting = file->problem == PRJ_REPEATED_ID || (file->problem == PRJ_FINE && file->news == PRJ_FRESH);
    if (!waiting || prj_file_missing(file)) continue;
    if (!prj_file_of(project, file->id)) {
      if (file->problem != PRJ_FINE) file->news = PRJ_FRESH;
      file->problem = PRJ_FINE;
      bas_map_set(&project->by_id, file->id.value, (uintptr_t)file);
    } else if (file->problem != PRJ_REPEATED_ID) {
      file->problem = PRJ_REPEATED_ID;
      prj_report_problem(project, file);
    }
  }
  int kept = 0;
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    prj_file *holder = NULL;
    bool keep = true;
    if (prj_file_missing(file) && has_identity(file->problem)) {
      holder = prj_file_of(project, file->id);
      bool held = file->problem == PRJ_FINE && file->news != PRJ_FRESH;
      if (!held && !file->sidecar.there) {
        keep = false; // It never counted.
      } else if (!holder) {
        file->problem = PRJ_FINE;
        bas_map_set(&project->by_id, file->id.value, (uintptr_t)file);
      } else if (held && !prj_file_missing(holder)) {
        move_file(project, file, holder);
        keep = false;
      } else if (file->sidecar.there) {
        file->problem = PRJ_REPEATED_ID;
      } else {
        keep = false;
      }
    } else if (prj_file_missing(file)) {
      keep = false; // A link or a bad name that is gone.
    }
    if (keep)
      project->files.items[kept++] = file;
    else
      prj_file_free(project, file);
  }
  project->files.count = kept;
}

void prj_report_problem(spfx_project *project, const prj_file *file) {
  spfx_diag diag = {.severity = SPFX_ERROR, .path = file->path, .asset = file->id};
  const prj_file *other = NULL;
  char id[SPFX_ID_TEXT_SIZE];
  switch (file->problem) {
  case PRJ_FINE: return;
  case PRJ_REPEATED_ID:
    other = prj_file_of(project, file->id);
    spfx_id_format(file->id, id);
    diag.code = "project.repeated-id";
    diag.hint = "If it is a copy, delete the line with its ID (for an image, its .meta.toml file) and it "
                "gets a new one.";
    bas_report(project->diag, diag, "This file has the same ID, %s, as \"%s\", so it isn't used.", id,
               other ? other->path : "another file");
    return;
  case PRJ_CASE_TWIN:
    for (int i = 0; i < project->files.count && !other; i++) {
      const prj_file *twin = project->files.items[i];
      if (twin != file && !prj_file_missing(twin) && !tls_path_compare_folded(twin->path, file->path))
        other = twin;
    }
    diag.code = "project.same-name";
    diag.hint = "Rename one of them: on macOS and Windows they would be one file.";
    bas_report(project->diag, diag,
               "This file's name differs from \"%s\" only in letter case, so it isn't used.",
               other ? other->path : "another file");
    return;
  case PRJ_LINK:
    diag.severity = SPFX_WARNING;
    diag.code = "project.link";
    diag.hint = "Put the file itself into the project.";
    bas_report(project->diag, diag, "This is a link to somewhere else, and links are not followed.");
    return;
  case PRJ_BAD_NAME:
    diag.severity = SPFX_WARNING;
    diag.code = "project.bad-name";
    diag.hint = "Rename it, using none of \\ : * ? \" < > | and no dot or space at the end.";
    bas_report(project->diag, diag, "This name can't be used on every system, so the file is left out.");
    return;
  case PRJ_UNREADABLE:
    diag.code = "project.unreadable";
    diag.hint = "Check that you may open it and that it isn't larger than 64 MiB.";
    bas_report(project->diag, diag, "This file can't be read.");
    return;
  }
}

// ---- Telling everyone ----

// Looks at the text of a file that isn't open, and says what is wrong with it.
static void look_through(spfx_project *project, prj_file *file) {
  char path[TLS_PATH_BUFFER];
  tls_os_data text;
  tls_os_status status = project->os.read_file(project->os.user, project->root, prj_text_path(file, path),
                                               PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_OK)
    prj_examine(project, file, text.bytes, text.size);
  else if (status == TLS_OS_NOT_FOUND)
    file->faulty = (tls_sha256){0};
  else if (status == TLS_OS_BUSY)
    tls_path_set_add(&project->hints, file->path);
  tls_os_data_free(project->allocator, &text);
}

static void tell_open(spfx_project *project, prj_file *file, prj_news news) {
  char path[TLS_PATH_BUFFER];
  tls_os_data text;
  tls_os_status status = project->os.read_file(project->os.user, project->root, prj_text_path(file, path),
                                               PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_OK) {
    prj_take taken = prj_take_in(project, file, text.bytes, text.size);
    if (taken == PRJ_TAKE_LATER) tls_path_set_add(&project->hints, file->path);
    if (taken == PRJ_TAKE_SAME && news == PRJ_TOUCHED && file->home == PRJ_HOME_SIDECAR)
      prj_event(project, SPFX_PROJECT_RELOADED, file->id);
  } else if (status == TLS_OS_NOT_FOUND) {
    file->faulty = (tls_sha256){0};
    if (memcmp(&file->hash, &(tls_sha256){0}, sizeof(file->hash)) != 0) prj_take_removal(project, file);
  } else {
    tls_path_set_add(&project->hints, file->path);
  }
  tls_os_data_free(project->allocator, &text);
}

static void tell(spfx_project *project, prj_file *file) {
  prj_news news = file->news;
  file->news = PRJ_NO_NEWS;
  if (news == PRJ_NO_NEWS || file->problem != PRJ_FINE) return;
  if (news != PRJ_NAMED) file->stranger_said = false;
  if (news == PRJ_WENT) {
    file->faulty = (tls_sha256){0};
    prj_take_removal(project, file);
    prj_event(project, SPFX_PROJECT_REMOVED, file->id);
  } else if (news != PRJ_FRESH && spfx_store_state(project->store, file->id) != SPFX_DOC_NONE) {
    tell_open(project, file, news);
  } else {
    // Reading every scene to its end would make opening a large project slow.
    if (project->scanned || file->suspect) look_through(project, file);
    if (news != PRJ_NAMED && !prj_file_missing(file) && !prj_damaged(file))
      prj_event(project, SPFX_PROJECT_RELOADED, file->id);
  }
  bas_map_set(&project->touched, file->id.value, 1);
}

void prj_sync(spfx_project *project, const char *const *paths, int count) {
  sync s = {.project = project};
  project->sweep += 2;
  s.covered = project->sweep, s.seen = project->sweep + 1;
  bas_arena_init(&s.names, project->allocator, 0);
  for (int i = 0; i < count; i++) look_at(&s, paths[i]);
  compare_all(&s);
  BAS_ARRAY_FREE(project->allocator, &s.found);
  bas_arena_free(&s.names);
  if (s.changed) {
    settle(project);
    sort_files(project);
    project->revision++;
    project->files_changed = true;
  }
  // Telling may add hints but never files, so the list stays as it is.
  for (int i = 0; i < project->files.count; i++) tell(project, project->files.items[i]);
}
