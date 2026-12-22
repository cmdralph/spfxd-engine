// Mending what other programs do to files: a copy gets an ID of its own, and a file that was renamed or moved
// without its sidecar keeps its ID and settings. All of it happens in memory and is written by the next save.
#include "project/project.h"

// ---- Questions ----

static bool present(const prj_file *file) {
  return !prj_file_missing(file) && (file->problem == PRJ_FINE || file->problem == PRJ_REPEATED_ID);
}

// The store knows documents by their ID only, and that may be another file's.
static bool is_open(const spfx_project *project, const prj_file *file) {
  return file->known && spfx_store_state(project->store, file->id) != SPFX_DOC_NONE;
}

// Whether others may already rely on its ID. Any other ID follows from the path and can be exchanged.
static bool firm(const spfx_project *project, const prj_file *file) {
  return file->id_written || file->id_wanted || is_open(project, file);
}

bool prj_is_copy(const prj_file *file) {
  return file->copy_of.value && !file->id_written;
}

const char *prj_left_sidecar(const prj_file *file) {
  return file->sidecar.there ? NULL : file->settings_at;
}

// ---- Content ----

static prj_content content_of(const void *bytes, size_t size) {
  prj_content content = {.known = true, .size = size};
  tls_sha256 hash = tls_sha256_of(bytes, size);
  memcpy(content.hash, hash.bytes, sizeof(content.hash));
  return content;
}

bool prj_content_read(spfx_project *project, prj_file *file) {
  if (file->content.known && file->content.size == file->main.size) return true;
  tls_os_data data;
  tls_os_status status = project->os.read_file(project->os.user, project->root, file->path, PRJ_MAX_SOURCE,
                                               project->allocator, &data);
  if (status == TLS_OS_BUSY) tls_path_set_add(&project->hints, file->path);
  if (status != TLS_OS_OK) return false;
  file->content = content_of(data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  return true;
}

static bool holds(spfx_project *project, prj_file *file, const prj_content *wanted) {
  return wanted->known && wanted->size == file->main.size && prj_content_read(project, file) &&
         file->content.size == wanted->size && !memcmp(file->content.hash, wanted->hash, PRJ_CONTENT_HASH);
}

// ---- Moves ----

static const char *name_of(const char *path) {
  const char *slash = strrchr(path, '/');
  return slash ? slash + 1 : path;
}

// Whether `file` is what `gone` was, under another name.
static bool is_same(spfx_project *project, const prj_file *gone, prj_file *file) {
  if (!present(file) || file->home != gone->home || file->sidecar.there || firm(project, file)) return false;
  if (gone->sidecar.there) return holds(project, file, &gone->content) || holds(project, file, &gone->noted);
  // Its ID stands nowhere, so only while the project is open can anything unsaved refer to it.
  return gone->news == PRJ_WENT && !gone->id_written && file->news == PRJ_FRESH && gone->left.file &&
         prj_stamp_equal(&gone->left, &file->main);
}

static bool id_is_used(const spfx_project *project, spfx_id id) {
  for (int i = 0; i < project->files.count; i++)
    if (present(project->files.items[i]) && project->files.items[i]->id.value == id.value) return true;
  return false;
}

static void follow(spfx_project *project, const prj_file *gone, prj_file *file) {
  file->id = gone->id;
  file->news = PRJ_FRESH;
  if (!gone->sidecar.there) return;
  char path[TLS_PATH_BUFFER];
  file->settings_at = bas_arena_strdup(&project->names, bas_str(prj_text_path(gone, path)));
  file->id_wanted = true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_NOTE,
                         .code = "project.moved",
                         .hint = project->read_only ? NULL : "Saving moves its settings file too.",
                         .path = file->path,
                         .asset = file->id},
             "This file was \"%s\" before. Its settings and everything that uses it follow.", gone->path);
}

void prj_follow_moves(spfx_project *project) {
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *gone = project->files.items[i];
    if (!prj_file_missing(gone) || !gone->id.value || !strcmp(gone->path, PRJ_FILE) ||
        (gone->problem != PRJ_FINE && gone->problem != PRJ_REPEATED_ID) ||
        (gone->sidecar.there && gone->suspect) || id_is_used(project, gone->id))
      continue;
    prj_file *found = NULL;
    for (int k = 0; k < project->files.count; k++) {
      prj_file *file = project->files.items[k];
      if (!is_same(project, gone, file)) continue;
      // Of several, the one with the old name: then only its folder changed.
      if (!found || (strcmp(name_of(found->path), name_of(gone->path)) != 0 &&
                     !strcmp(name_of(file->path), name_of(gone->path))))
        found = file;
    }
    if (found) follow(project, gone, found);
  }
}

// ---- Who holds an ID ----

static uint64_t vote_key(spfx_id asset, const char *path) {
  return spfx_id_derive_name(asset, path).value;
}

static void count_vote(void *user, const spfx_ref *ref, const char *hint) {
  bas_map *votes = user;
  if (!ref->asset.value || !hint[0]) return;
  uint64_t count = 0;
  bas_map_get(votes, vote_key(ref->asset, hint), &count);
  bas_map_set(votes, vote_key(ref->asset, hint), count + 1);
}

// Counts how often the project's references name each path together with an ID.
static void count_votes(spfx_project *project, prj_claims *claims) {
  claims->counted = true;
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    char path[TLS_PATH_BUFFER];
    tls_os_data text;
    if (!present(file) || file->home == PRJ_HOME_SCRIPT ||
        (file->home == PRJ_HOME_SIDECAR && !file->sidecar.there) ||
        project->os.read_file(project->os.user, project->root, prj_text_path(file, path), PRJ_MAX_TEXT,
                              project->allocator, &text) != TLS_OS_OK)
      continue;
    prj_each_reference((const char *)text.bytes, text.size, count_vote, &claims->votes);
    tls_os_data_free(project->allocator, &text);
  }
}

static int more(bool a, bool b) {
  return (int)a - (int)b;
}

static int fewer(size_t a, size_t b) {
  return (a < b) - (a > b);
}

static bool in_index(const spfx_project *project, const prj_file *file) {
  const prj_index_entry *entry = prj_index_at(&project->index, file->path);
  return entry && entry->id.value == file->id.value;
}

void prj_claims_init(prj_claims *claims, spfx_allocator a) {
  *claims = (prj_claims){0};
  bas_map_init(&claims->votes, a);
}

void prj_claims_free(prj_claims *claims) {
  bas_map_free(&claims->votes);
}

bool prj_claims_more(spfx_project *project, prj_claims *claims, const prj_file *a, const prj_file *b) {
  int order = more(!strcmp(a->path, PRJ_FILE), !strcmp(b->path, PRJ_FILE));
  if (!order) order = more(firm(project, a), firm(project, b));
  if (!order)
    order =
        more(a->problem == PRJ_FINE && a->news != PRJ_FRESH, b->problem == PRJ_FINE && b->news != PRJ_FRESH);
  if (!order) order = more(in_index(project, a), in_index(project, b));
  if (order) return order > 0;
  if (!claims->counted) count_votes(project, claims);
  uint64_t for_a = 0, for_b = 0;
  bas_map_get(&claims->votes, vote_key(a->id, a->path), &for_a);
  bas_map_get(&claims->votes, vote_key(b->id, b->path), &for_b);
  if (for_a != for_b) return for_a > for_b;
  // Programs that copy a file add something to its name.
  order = fewer(strlen(name_of(a->path)), strlen(name_of(b->path)));
  if (!order) order = fewer(strlen(a->path), strlen(b->path));
  return order ? order > 0 : strcmp(a->path, b->path) < 0;
}

// ---- Copies ----

// An ID for a file whose own is taken. The same path gives the same one again, also on another machine.
static spfx_id unused_id(const spfx_project *project, const prj_file *file) {
  spfx_id id = prj_derived_id(project, file->path);
  for (;;) {
    bool used = false;
    for (int i = 0; i < project->files.count && !used; i++)
      used =
          project->files.items[i]->id.value == id.value || project->files.items[i]->copy_of.value == id.value;
    if (!used) return id;
    id = spfx_id_derive_name(id, file->path);
  }
}

void prj_report_copy(spfx_project *project, prj_file *file, spfx_severity severity) {
  file->copy_said = true;
  const prj_file *other = prj_file_of(project, file->copy_of);
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(file->copy_of, id);
  bas_report(
      project->diag,
      (spfx_diag){.severity = severity,
                  .code = "project.repeated-id",
                  .hint = "Save the project to settle it.",
                  .path = file->path,
                  .asset = file->id},
      "This file has the same ID, %s, as \"%s\", so it is taken for a copy. The next save writes an ID "
      "of its own into it.",
      id, other ? other->path : "another file");
}

void prj_lose_claim(spfx_project *project, prj_file *file) {
  if (!firm(project, file)) {
    file->id = unused_id(project, file);
    file->news = PRJ_FRESH;
    bas_map_set(&project->by_id, file->id.value, (uintptr_t)file);
    return;
  }
  // The ID of a damaged file can't be exchanged.
  if (project->read_only || file->suspect) {
    if (file->problem == PRJ_REPEATED_ID) return;
    file->problem = PRJ_REPEATED_ID;
    prj_report_problem(project, file);
    return;
  }
  spfx_id old = file->id;
  file->id = unused_id(project, file);
  file->copy_of = old;
  file->id_written = false;
  file->id_wanted = true;
  file->problem = PRJ_FINE;
  file->news = PRJ_FRESH;
  bas_map_set(&project->by_id, file->id.value, (uintptr_t)file);
  prj_report_copy(project, file, SPFX_WARNING);
}

typedef struct search {
  spfx_id wanted;
  bool found;
} search;

static void look_for(void *user, const spfx_ref *ref, const char *hint) {
  (void)hint;
  search *s = user;
  s->found |= ref->asset.value == s->wanted.value;
}

// Whether something unsaved refers to an ID that no file on disk holds yet.
static bool is_referred_to(spfx_project *project, spfx_id id) {
  search s = {.wanted = id};
  for (int i = 0; i < project->files.count && !s.found; i++) {
    const prj_file *file = project->files.items[i];
    tls_os_data text;
    if (!spfx_store_dirty(project->store, file->id) || prj_read_text(project, file, &text) != TLS_OS_OK)
      continue;
    prj_each_reference((const char *)text.bytes, text.size, look_for, &s);
    tls_os_data_free(project->allocator, &text);
  }
  return s.found;
}

void prj_return_ids(spfx_project *project) {
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    if (!present(file) || !prj_is_copy(file) || prj_file_of(project, file->copy_of)) continue;
    spfx_id own = file->id;
    if (is_referred_to(project, own) || (is_open(project, file) && !prj_drop_document(project, file)))
      continue;
    bas_map_remove(&project->by_id, own.value);
    prj_event(project, SPFX_PROJECT_REMOVED, own);
    file->id = file->copy_of;
    file->copy_of = (spfx_id){0};
    file->id_written = true;
    file->id_wanted = false;
    file->news = PRJ_FRESH;
    bas_map_set(&project->by_id, file->id.value, (uintptr_t)file);
  }
}

// ---- Until the next save ----

// Exchanges the ID in a copy's text. False if the text is damaged.
bool prj_own_text(spfx_project *project, const prj_file *file, tls_os_data *text) {
  tls_os_data own;
  if (!prj_is_copy(file)) return true;
  if (!prj_write_identity(project, file, text->bytes, text->size, NULL, &own)) return false;
  tls_os_data_free(project->allocator, text);
  *text = own;
  return true;
}

tls_os_status prj_read_repaired(spfx_project *project, const prj_file *file, tls_os_data *out,
                                tls_sha256 *hash) {
  char path[TLS_PATH_BUFFER];
  const char *left = prj_left_sidecar(file);
  tls_os_status status =
      project->os.read_file(project->os.user, project->root, left ? left : prj_text_path(file, path),
                            PRJ_MAX_TEXT, project->allocator, out);
  if (status != TLS_OS_OK) return status;
  // No file is there yet that the document could be compared with.
  *hash = left ? (tls_sha256){0} : tls_sha256_of(out->bytes, out->size);
  if (prj_own_text(project, file, out)) return TLS_OS_OK;
  tls_os_data_free(project->allocator, out);
  return TLS_OS_FAILED;
}

bool prj_owned_sidecar(const spfx_project *project, const char *sidecar) {
  size_t len = strlen(sidecar) - (sizeof(PRJ_SIDECAR_SUFFIX) - 1);
  char base[TLS_PATH_BUFFER];
  if (len >= sizeof(base)) return false;
  memcpy(base, sidecar, len);
  base[len] = 0;
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (file->home == PRJ_HOME_SIDECAR && !prj_file_missing(file) &&
        !tls_path_compare_folded(file->path, base))
      return true;
  }
  return false;
}

void prj_hold_repairs(spfx_project *project) {
  size_t suffix = sizeof(PRJ_SIDECAR_SUFFIX) - 1;
  int kept = 0;
  for (int i = 0; i < project->strays.count; i++) {
    const char *path = project->strays.items[i];
    size_t len = strlen(path);
    if (len < suffix || strcmp(path + len - suffix, PRJ_SIDECAR_SUFFIX) != 0)
      project->strays.items[kept++] = path;
  }
  project->strays.count = kept;
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    const char *left = prj_left_sidecar(file);
    if (file->problem != PRJ_FINE || prj_file_missing(file) || (!left && !prj_is_copy(file))) continue;
    // A save writes what is open. Only the open document has the right ID and the settings.
    if (!prj_load(project, file->id) || !left) continue;
    char path[TLS_PATH_BUFFER];
    // Where names that differ in letter case are one file, removing the old one would remove the new. And a
    // new file under the old name has taken the settings file over.
    if (tls_path_compare_folded(left, prj_text_path(file, path)) != 0 && !prj_owned_sidecar(project, left))
      BAS_PUSH(project->allocator, &project->strays, left);
  }
}
