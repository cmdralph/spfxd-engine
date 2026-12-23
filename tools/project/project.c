// Opening, closing and asking about a project. The work is in the files beside this one.
#include "project/project.h"
#include "document/model.h"
#include "import/cook.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static const spfx_allocator heap = {0}; // For what worker threads also use.

// ---- IDs ----

static int by_value(const void *a, const void *b) {
  uint64_t x = ((const spfx_id *)a)->value, y = ((const spfx_id *)b)->value;
  return (x > y) - (x < y);
}

prj_ids prj_sorted_ids(spfx_allocator a, const bas_map *map) {
  prj_ids ids = {0};
  for (uint32_t i = 0; i < map->capacity; i++)
    if (map->keys[i]) BAS_PUSH(a, &ids, (spfx_id){map->keys[i]});
  if (ids.count) qsort(ids.items, (size_t)ids.count, sizeof(spfx_id), by_value);
  return ids;
}

// ---- Diagnostics and events ----

static void count_and_pass(void *user, const spfx_diag *diag) {
  spfx_project *project = user;
  if (!prj_reading_passes(&project->reading, diag->severity)) return;
  project->errors += diag->severity == SPFX_ERROR;
  bas_report(project->outer_diag, *diag, "%s", diag->message);
}

void prj_event(spfx_project *project, spfx_project_event_type type, spfx_id asset) {
  if (project->events.count - project->events_first >= PRJ_MAX_EVENTS) project->events_first++;
  if (project->events_first >= PRJ_MAX_EVENTS) {
    project->events.count -= project->events_first;
    memmove(project->events.items, project->events.items + project->events_first,
            sizeof(spfx_project_event) * (size_t)project->events.count);
    project->events_first = 0;
  }
  spfx_project_event event = {type, asset};
  BAS_PUSH(project->allocator, &project->events, event);
}

static uint64_t milliseconds(void *user) {
  (void)user;
  return SDL_GetTicks();
}

bool spfx_project_next_event(spfx_project *project, spfx_project_event *out) {
  if (project->events_first == project->events.count) {
    project->events_first = project->events.count = 0;
    *out = (spfx_project_event){0};
    return false;
  }
  *out = project->events.items[project->events_first++];
  return true;
}

// ---- Creating ----

static const char ignore_text[] = ".spfx/\nexport/\n";
static const char attributes_text[] = "*.toml              text eol=lf\n"
                                      "*.luau              text eol=lf\n"
                                      "*.slang             text eol=lf\n"
                                      "*.png               binary\n"
                                      "*.jpg               binary\n"
                                      "*.jpeg              binary\n"
                                      "*.glb               binary\n"
                                      "*.wav               binary\n"
                                      "*.ogg               binary\n"
                                      "*.mp3               binary\n"
                                      "*.flac              binary\n"
                                      "*.ttf               binary\n"
                                      "*.otf               binary\n";

static bool create_failed(spfx_diag_sink diag, const char *root, const char *path, tls_os_status status) {
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.create",
                         .hint = "Choose a folder you may write to that holds no project yet.",
                         .path = path},
             "The project can't be created in \"%s\": %s.", root, tls_os_explain(status));
  return false;
}

static bool usable_name(const char *name) {
  if (!name || !name[0] || strlen(name) > 200 || !bas_utf8_valid(bas_str(name))) return false;
  for (const char *c = name; *c; c++)
    if ((unsigned char)*c < 0x20 || *c == 0x7f) return false;
  return true;
}

bool prj_create_on(const char *root, const char *name, spfx_diag_sink diag, const tls_os *os) {
  if (!usable_name(name)) {
    bas_report(diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.name",
                           .hint = "Use up to 200 characters on one line."},
               "The project needs a name.");
    return false;
  }
  tls_os_info info;
  tls_os_status status = os->make_folders(os->user, root, "");
  if (status == TLS_OS_OK) status = os->info(os->user, root, PRJ_FILE, &info);
  if (status == TLS_OS_OK) status = TLS_OS_EXISTS;
  if (status != TLS_OS_NOT_FOUND) return create_failed(diag, root, PRJ_FILE, status);

  static const char *const folders[] = {"scenes", "prefabs", "sheets", "materials",
                                        "art",    "models",  "scripts"};
  for (int i = 0; i < BAS_COUNT(folders); i++) {
    status = os->make_folders(os->user, root, folders[i]);
    if (status != TLS_OS_OK) return create_failed(diag, root, folders[i], status);
  }
  const struct {
    const char *path, *text;
  } extras[] = {{".gitignore", ignore_text}, {".gitattributes", attributes_text}};
  for (int i = 0; i < BAS_COUNT(extras); i++) {
    status = os->info(os->user, root, extras[i].path, &info);
    if (status == TLS_OS_NOT_FOUND) // Someone's own file stays.
      status = tls_os_replace(os, root, extras[i].path, extras[i].text, strlen(extras[i].text));
    if (status != TLS_OS_OK) return create_failed(diag, root, extras[i].path, status);
  }
  uint64_t random;
  status = os->random_u64(os->user, &random);
  if (status != TLS_OS_OK) return create_failed(diag, root, PRJ_FILE, status);
  char id[SPFX_ID_TEXT_SIZE], line[64];
  spfx_id_format(doc_id_fold(random), id);
  doc_text text = {.allocator = bas_allocator_or_default(heap)};
  snprintf(line, sizeof(line), "spfx = \"project 1\"\nid = \"%s\"\nname = ", id);
  doc_text_add(&text, bas_str(line));
  doc_value_add_string(&text, bas_str(name));
  snprintf(line, sizeof(line), "\nengine = \"%d.%d\"\n", SPFX_VERSION_MAJOR, SPFX_VERSION_MINOR);
  doc_text_add(&text, bas_str(line));
  // Last, so a folder where anything failed never looks like a project.
  status = tls_os_replace(os, root, PRJ_FILE, text.ptr, text.len);
  doc_text_free(&text);
  return status == TLS_OS_OK || create_failed(diag, root, PRJ_FILE, status);
}

bool spfx_project_create(const char *root, const char *name, spfx_diag_sink diag) {
  tls_os os = tls_os_system();
  return prj_create_on(root, name, diag, &os);
}

// ---- Opening and closing ----

static char *copy_text(spfx_allocator a, const char *text) {
  size_t size = strlen(text) + 1;
  return memcpy(bas_alloc(a, size), text, size);
}

static char *find_user_dir(spfx_project *project, const char *given) {
  if (given) return copy_text(project->allocator, given);
  char folder[4096];
  tls_os_status status = project->os.user_folder(project->os.user, folder, sizeof(folder));
  if (status == TLS_OS_OK) return copy_text(project->allocator, folder);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.user-folder",
                         .hint = "Set SPFX_USER_DIR to a folder you may write to."},
             "The folder for the engine's own data can't be found (%s), so every asset is cooked anew each "
             "time and nothing can be saved.",
             tls_os_explain(status));
  return NULL;
}

bool prj_project_id(const prj_identity *found, spfx_id *out) {
  if (!found->type || strcmp(found->type, "project") != 0) return false;
  *out = found->id.value ? found->id : spfx_id_derive_name((spfx_id){0}, PRJ_FILE);
  return true;
}

// Notes which folder this is and reads the ID in project.toml. False, with a diagnostic, if the folder is no
// project.
static bool read_project_id(spfx_project *project) {
  tls_os_data text;
  tls_os_info info;
  tls_os_status status = project->os.info(project->os.user, project->root, "", &info);
  project->device = info.device, project->number = info.file;
  if (status == TLS_OS_OK)
    status = project->os.read_file(project->os.user, project->root, PRJ_FILE, PRJ_MAX_TEXT,
                                   project->allocator, &text);
  if (status != TLS_OS_OK) {
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.not-found",
                           .hint = "Open the folder that holds project.toml, or create a project there.",
                           .path = PRJ_FILE},
               "\"%s\" can't be opened as a project: %s.", project->root, tls_os_explain(status));
    return false;
  }
  prj_identity found = prj_identify(project, PRJ_FILE, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  if (!prj_project_id(&found, &project->id)) {
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.not-a-project",
                           .hint = "It should start with the line: spfx = \"project 1\"",
                           .path = PRJ_FILE,
                           .line = 1},
               "project.toml in \"%s\" doesn't describe a project.", project->root);
    return false;
  }
  return true;
}

static void recover(spfx_project *project) {
  prj_save_lock lock;
  if (!prj_save_pending(project)) return;
  if (!prj_save_lock_take(project, &lock)) return;
  prj_recover(project, &lock);
  prj_save_lock_drop(project, &lock);
}

spfx_project *prj_open_on(const spfx_project_desc *desc, const tls_os *os) {
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  spfx_project *project = BAS_NEW(a, spfx_project);
  project->allocator = a;
  project->outer_diag = desc->diag;
  project->diag = (spfx_diag_sink){count_and_pass, project};
  project->os = *os;
  project->root = copy_text(a, desc->root ? desc->root : ".");
  project->read_only = desc->read_only;
  bas_arena_init(&project->names, a, 1024);
  bas_map_init(&project->by_id, a);
  bas_map_init(&project->edited, a);
  bas_map_init(&project->touched, a);
  bas_arena_init(&project->stray_names, a, 1024);
  tls_path_set_init(&project->hints, a);
  project->user_dir = find_user_dir(project, desc->user_dir);

  bool ok = read_project_id(project);
  if (ok && project->user_dir && !project->read_only) {
    recover(project);
    ok = read_project_id(project);
  }
  if (ok) {
    project->schema = desc->schema;
    project->store = spfx_store_create(&(spfx_store_desc){
        .allocator = a, .schema = desc->schema, .diag = project->diag, .now = milliseconds});
    ok = project->store != NULL;
  }
  if (ok) {
    project->jobs = plt_jobs_create(heap, desc->workers);
    project->cook = cok_create(project);
    project->listener = spfx_store_listen(project->store, prj_edit_listener, project);
    // Watching starts first, so nothing that happens during the scan is missed.
    if (desc->watch) prj_outside_start(project);
    prj_index_load(project);
    prj_sync(project, (const char *const[]){""}, 1);
    prj_index_free(a, &project->index); // From here on the project itself knows better.
    project->scanned = true;
    project->events_first = project->events.count = 0; // Whoever opens a project expects its files.
    ok = prj_load(project, project->id);
  }
  if (ok && desc->keep_unsaved) {
    project->keeping = true;
    prj_draft_restore(project);
    project->events_first = project->events.count = 0; // Part of opening, and said as diagnostics.
  }
  if (ok) return project;
  spfx_project_close(project);
  return NULL;
}

spfx_project *prj_open(const spfx_project_desc *desc) {
  tls_os os = tls_os_system();
  return prj_open_on(desc, &os);
}

void spfx_project_close(spfx_project *project) {
  if (!project) return;
  spfx_allocator a = project->allocator;
  prj_draft_keep(project, PRJ_KEEP_AT_CLOSE);
  if (project->scanned) prj_index_write(project);
  if (project->cook) cok_stop(project->cook);
  plt_jobs_destroy(project->jobs);
  for (int i = project->attachments.count - 1; i >= 0; i--) {
    prj_attachment attachment = project->attachments.items[i];
    if (attachment.closing) attachment.closing(project, attachment.data);
  }
  if (project->store) spfx_store_unlisten(project->store, project->listener);
  prj_outside_stop(project);
  if (project->cook) cok_destroy(project->cook);
  spfx_store_destroy(project->store);
  if (project->destroy_schema) project->destroy_schema(project->schema);
  for (int i = 0; i < project->files.count; i++) prj_file_free(project, project->files.items[i]);
  BAS_ARRAY_FREE(a, &project->files);
  BAS_ARRAY_FREE(a, &project->types);
  BAS_ARRAY_FREE(a, &project->events);
  BAS_ARRAY_FREE(a, &project->attachments);
  bas_map_free(&project->by_id);
  bas_map_free(&project->edited);
  bas_map_free(&project->touched);
  tls_path_set_free(&project->hints);
  BAS_ARRAY_FREE(a, &project->strays);
  bas_arena_free(&project->stray_names);
  bas_arena_free(&project->names);
  if (project->user_dir) bas_free(a, project->user_dir, strlen(project->user_dir) + 1);
  bas_free(a, project->root, strlen(project->root) + 1);
  BAS_DELETE(a, project);
}

void spfx_project_update(spfx_project *project) {
  prj_outside_update(project);
  size_t documents = spfx_store_documents(project->store, NULL, 0);
  // A finished step may have made a document or taken one back.
  if (documents != project->documents || project->edits_over) prj_adopt_documents(project, false);
  prj_flush_changes(project);
  cok_update(project->cook);
  for (int i = 0; i < project->attachments.count; i++) {
    prj_attachment attachment = project->attachments.items[i];
    if (attachment.updated) attachment.updated(project, attachment.data);
  }
}

void prj_own_schema(spfx_project *project, const spfx_doc_schema *schema,
                    void (*destroy)(const spfx_doc_schema *schema)) {
  project->schema = schema;
  project->destroy_schema = destroy;
}

spfx_diag_sink prj_diag(const spfx_project *project) {
  return project->diag;
}

void prj_attach(spfx_project *project, const prj_attachment *attachment) {
  BAS_PUSH(project->allocator, &project->attachments, *attachment);
}

void *prj_attached(const spfx_project *project, const void *key) {
  for (int i = 0; i < project->attachments.count; i++)
    if (project->attachments.items[i].key == key) return project->attachments.items[i].data;
  return NULL;
}

spfx_store *spfx_project_store(spfx_project *project) {
  return project->store;
}

bool spfx_project_writable(const spfx_project *project) {
  return !project->read_only;
}

// ---- Assets ----

bool spfx_project_asset(const spfx_project *project, spfx_id id, spfx_asset_info *out) {
  const prj_file *file = prj_file_of(project, id);
  *out = (spfx_asset_info){0};
  if (!file) return false;
  *out = (spfx_asset_info){file->id, file->path, file->type, prj_file_missing(file)};
  return true;
}

// Whether a file belongs in a list: also one that is gone while something of it is still there.
static bool listed(const spfx_project *project, const prj_file *file) {
  if (file->problem != PRJ_FINE) return false;
  return !prj_file_missing(file) || file->sidecar.there ||
         spfx_store_state(project->store, file->id) != SPFX_DOC_NONE;
}

size_t spfx_project_assets(const spfx_project *project, spfx_id *out, size_t capacity) {
  size_t count = 0;
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (!listed(project, file)) continue;
    if (count < capacity) out[count] = file->id;
    count++;
  }
  return count;
}

spfx_id spfx_project_find(spfx_project *project, const char *path) {
  char normal[TLS_PATH_MAX + 1];
  if (!path || tls_path_normalise(bas_str(path), normal)) return (spfx_id){0};
  const prj_file *file = prj_file_at(project, normal);
  if (!file || file->problem != PRJ_FINE || prj_file_missing(file)) return (spfx_id){0};
  // An ordinary TOML file that isn't ours is listed but has no document.
  if (file->home != PRJ_HOME_DOCUMENT || strcmp(file->type, "file") != 0) prj_load(project, file->id);
  return file->id;
}

static bool load_text(spfx_project *project, prj_file *file, const char *path, const tls_os_data *text) {
  prj_identity found = prj_identify(project, path, text->bytes, text->size);
  if ((found.type || found.damaged) && (!found.id.value || found.id.value == file->id.value)) {
    tls_sha256 hash = tls_sha256_of(text->bytes, text->size);
    prj_reading_begin(project, file, &hash, false);
    bool ok = spfx_store_load(project->store, path, file->id, text->bytes, text->size).value != 0;
    prj_reading_end(project, file, &hash);
    return ok;
  }
  if (prj_stranger(file) && !found.type) {
    prj_report_stranger(project, file);
    return false;
  }
  // Changed since it was last looked at: the next update sorts it out.
  tls_path_set_add(&project->hints, path);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.changed",
                         .hint = "Try again.",
                         .path = path,
                         .asset = file->id},
             "This file was just changed by another program.");
  return false;
}

bool prj_load(spfx_project *project, spfx_id asset) {
  prj_file *file = prj_file_of(project, asset);
  if (!file) {
    char id[SPFX_ID_TEXT_SIZE];
    spfx_id_format(asset, id);
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.missing-asset",
                           .hint = "Restore the file, or choose another one where it is used.",
                           .asset = asset},
               "No file in the project has the ID %s.", id);
    return false;
  }
  if (spfx_store_state(project->store, asset) != SPFX_DOC_NONE) return true;
  char path[TLS_PATH_BUFFER];
  prj_text_path(file, path);
  if (file->home == PRJ_HOME_SIDECAR && !file->sidecar.there && !prj_left_sidecar(file)) {
    char id[SPFX_ID_TEXT_SIZE], text[64];
    spfx_id_format(asset, id);
    snprintf(text, sizeof(text), "spfx = \"asset 1\"\nid = \"%s\"\n", id);
    file->known = spfx_store_load(project->store, path, asset, text, strlen(text)).value != 0;
    file->hash = (tls_sha256){0};
    return file->known;
  }
  tls_os_data text;
  tls_sha256 hash;
  tls_os_status status = prj_read_repaired(project, file, &text, &hash);
  if (status != TLS_OS_OK) {
    bas_report(
        project->diag,
        (spfx_diag){.severity = SPFX_ERROR, .code = "project.unreadable", .path = path, .asset = asset},
        "This file can't be read: %s.", tls_os_explain(status));
    return false;
  }
  bool ok = load_text(project, file, path, &text);
  if (ok) {
    file->known = true;
    file->hash = hash;
  }
  tls_os_data_free(project->allocator, &text);
  return ok;
}

tls_os_status prj_read_text(spfx_project *project, const prj_file *file, tls_os_data *out) {
  char path[TLS_PATH_BUFFER];
  *out = (tls_os_data){0};
  if (spfx_store_state(project->store, file->id) == SPFX_DOC_NONE)
    return project->os.read_file(project->os.user, project->root, prj_text_path(file, path), PRJ_MAX_TEXT,
                                 project->allocator, out);
  size_t size;
  char *text = spfx_store_write(project->store, file->id, &size);
  if (!text) return TLS_OS_NOT_FOUND;
  out->bytes = bas_alloc(project->allocator, size + 1);
  memcpy(out->bytes, text, size);
  out->bytes[size] = 0;
  out->size = size;
  spfx_store_free(project->store, text);
  return TLS_OS_OK;
}
