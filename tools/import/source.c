// The live asset source: blobs of a project that is being worked on.
//
// Files cook again as soon as they change. Documents only say that they changed and cook when asked for: the
// editor changes them many times a second, and a scene nobody plays needs no cooking. What a running game has
// stays until something better is ready, so a failed cook never takes anything away.
#include "import/cook.h"

#include <SDL3/SDL.h>

enum { BUDGET_MS = 4 }; // For delivering files, and again for cooking documents, in one update.

struct cok_asset {
  spfx_id id;
  cok_result *good;           // The last one that worked, or NULL.
  cok_result *failed;         // The last one, if it didn't work.
  bool stale;                 // What it was made from has changed, or it was never cooked.
  bool busy;                  // A worker has it.
  bool queued;                // A document waiting for the next update.
  bool awaited;               // Someone was told PENDING.
  bool told;                  // That no importer takes the file, since it last changed.
  bool ownerless;             // The ID is no file's, and nobody has said yet whose part it is.
  BAS_ARRAY(spfx_id) asked;   // IDs of it and its parts that someone wants.
  BAS_ARRAY(spfx_id) touched; // Files that changed while it was busy.
};

// ---- Announcing ----

static void announce(cok_state *cook, spfx_id id) {
  if (bas_map_get(&cook->in_changed, id.value, NULL)) return;
  bas_map_set(&cook->in_changed, id.value, 1);
  BAS_PUSH(cook->project->allocator, &cook->changed, id);
}

static void announce_all(cok_state *cook, const cok_asset *asset) {
  for (int i = 0; i < asset->asked.count; i++) announce(cook, asset->asked.items[i]);
}

static const cok_output *output_of(const cok_result *result, spfx_id id) {
  for (int i = 0; result && i < result->outputs.count; i++)
    if (result->outputs.items[i].id.value == id.value) return &result->outputs.items[i];
  return NULL;
}

static void announce_changes(cok_state *cook, const cok_asset *asset, const cok_result *before) {
  for (int i = 0; i < asset->asked.count; i++) {
    const cok_output *old = output_of(before, asset->asked.items[i]);
    const cok_output *now = output_of(asset->good, asset->asked.items[i]);
    if (!old && !now) continue;
    if (!old || !now || old->size != now->size || memcmp(old->blob, now->blob, now->size) != 0)
      announce(cook, asset->asked.items[i]);
  }
}

// ---- What depends on what ----

static const cok_result *latest(const cok_asset *asset) {
  return asset->failed ? asset->failed : asset->good;
}

// Whether the last cook used this file.
static bool made_from(const spfx_project *project, const cok_asset *asset, spfx_id id) {
  if (asset->id.value == id.value) return true;
  const cok_result *result = latest(asset);
  const prj_file *file = prj_file_of(project, id);
  if (!file || !result) return false;
  char text_path[TLS_PATH_BUFFER];
  const char *text = prj_text_path(file, text_path);
  for (int i = 0; i < result->dependencies.count; i++) {
    const cok_dependency *dependency = &result->dependencies.items[i];
    if (dependency->kind == COK_ASK_READ &&
        (!strcmp(dependency->text, file->path) || !strcmp(dependency->text, text)))
      return true;
  }
  return false;
}

// Whether every path the last cook looked for still leads to the same asset.
static bool still_found(const spfx_project *project, const cok_asset *asset) {
  const cok_result *result = latest(asset);
  for (int i = 0; result && i < result->dependencies.count; i++) {
    const cok_dependency *dependency = &result->dependencies.items[i];
    if (dependency->kind == COK_ASK_FIND && cok_find(project, dependency->text).value != dependency->id.value)
      return false;
  }
  return true;
}

// ---- Cooking ----

static void outdated(cok_state *cook, cok_asset *asset);

static void take(cok_state *cook, cok_asset *asset, cok_result *result) {
  bool awaited = asset->awaited;
  asset->awaited = false;
  if (awaited) announce_all(cook, asset);
  if (!result->ok) {
    bool known = asset->failed && !memcmp(&asset->failed->key, &result->key, sizeof(result->key));
    cok_result_free(asset->failed);
    asset->failed = result;
    if (known && !awaited) return;
    cok_report_notes(cook->project, result);
    prj_event(cook->project, SPFX_PROJECT_COOK_FAILED, asset->id);
    return;
  }
  cok_result_free(asset->failed);
  asset->failed = NULL;
  if (asset->good && !memcmp(&asset->good->key, &result->key, sizeof(result->key))) {
    // The bytes that were handed out stay where they are.
    cok_result_free(result);
    return;
  }
  cok_result *before = asset->good;
  asset->good = result;
  announce_changes(cook, asset, before);
  cok_result_free(before);
  cok_report_notes(cook->project, result);
  prj_event(cook->project, SPFX_PROJECT_COOKED, asset->id);
}

static void search_on(cok_state *cook);

static void receive(spfx_project *project, cok_result *result, void *user) {
  cok_state *cook = project->cook;
  cok_asset *asset = user;
  asset->busy = false;
  if (atomic_load(&cook->stop)) {
    cok_result_free(result);
    return;
  }
  take(cook, asset, result);
  // Only now is it known what the result was made from, and so whether it is too old already.
  bool again = !still_found(project, asset);
  for (int i = 0; i < asset->touched.count && !again; i++)
    again = made_from(project, asset, asset->touched.items[i]);
  asset->touched.count = 0;
  if (again) outdated(cook, asset);
  search_on(cook);
}

static void start(cok_state *cook, cok_asset *asset) {
  const prj_file *file = prj_file_of(cook->project, asset->id);
  asset->stale = asset->told = false;
  asset->busy = true;
  if (file && cok_exists(cook->project, file) &&
      cok_start(cook->project, file, &(spfx_cook_target){0}, receive, asset))
    return;
  // The file is gone or nobody takes it any more. Asking says so.
  asset->busy = asset->awaited = false;
  announce_all(cook, asset);
}

static bool is_document(const cok_state *cook, const cok_asset *asset) {
  const prj_file *file = prj_file_of(cook->project, asset->id);
  return file && file->home == PRJ_HOME_DOCUMENT;
}

// Files go to a worker at once. A document waits for the update, because asking must not block.
static void request(cok_state *cook, cok_asset *asset) {
  if (asset->busy || asset->queued) return;
  if (!is_document(cook, asset)) {
    start(cook, asset);
    return;
  }
  asset->queued = true;
  BAS_PUSH(cook->project->allocator, &cook->queue, asset);
}

static void outdated(cok_state *cook, cok_asset *asset) {
  if (asset->queued || asset->stale) return;
  asset->stale = true;
  if (is_document(cook, asset))
    announce_all(cook, asset);
  else
    request(cook, asset);
}

void cok_touch(cok_state *cook, spfx_id id) {
  for (int i = 0; i < cook->assets.count; i++) {
    cok_asset *asset = cook->assets.items[i];
    if (!asset->busy) {
      if (made_from(cook->project, asset, id)) outdated(cook, asset);
      continue;
    }
    bool known = false;
    for (int k = 0; k < asset->touched.count && !known; k++)
      known = asset->touched.items[k].value == id.value;
    if (!known) BAS_PUSH(cook->project->allocator, &asset->touched, id);
  }
}

void cok_files_changed(cok_state *cook) {
  for (int i = 0; i < cook->assets.count; i++) {
    cok_asset *asset = cook->assets.items[i];
    if (!asset->busy && !still_found(cook->project, asset)) outdated(cook, asset);
  }
  search_on(cook); // A new file may be the one.
}

// ---- The source ----

static cok_asset *asset_for(cok_state *cook, spfx_id id) {
  uint64_t known;
  if (bas_map_get(&cook->by_id, id.value, &known)) return (cok_asset *)(uintptr_t)known;
  cok_asset *asset = BAS_NEW(cook->project->allocator, cok_asset);
  asset->id = id;
  asset->stale = true;
  BAS_PUSH(cook->project->allocator, &cook->assets, asset);
  bas_map_set(&cook->by_id, id.value, (uintptr_t)asset);
  return asset;
}

static void remember_asked(cok_state *cook, cok_asset *asset, spfx_id id) {
  for (int i = 0; i < asset->asked.count; i++)
    if (asset->asked.items[i].value == id.value) return;
  BAS_PUSH(cook->project->allocator, &asset->asked, id);
}

// ---- Whose part is it? ----

// Pictures, sounds and fonts are one thing each. Any other file may be made of parts.
static bool may_have_parts(const spfx_project *project, const prj_file *file) {
  return file->home == PRJ_HOME_SIDECAR && strcmp(file->type, "image") && strcmp(file->type, "sound") &&
         strcmp(file->type, "font") && cok_exists(project, file) && cok_importer_for(project, file);
}

// Has every file cooked that may have parts, since only its cook says which. True if one isn't done.
static bool cook_all_with_parts(cok_state *cook) {
  spfx_project *project = cook->project;
  bool waiting = false;
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (!may_have_parts(project, file)) continue;
    cok_asset *asset = asset_for(cook, file->id);
    if (asset->stale) request(cook, asset);
    waiting |= asset->busy;
  }
  return waiting;
}

// Goes on after a cook has ended or files have changed, as long as someone wants an ID that is nobody's.
static void search_on(cok_state *cook) {
  bool wanted = false;
  for (int i = 0; i < cook->assets.count; i++) {
    cok_asset *asset = cook->assets.items[i];
    if (!asset->ownerless) continue;
    asset->ownerless = !cok_owner_of(cook->project, asset->id).value;
    if (!asset->ownerless) announce_all(cook, asset);
    wanted |= asset->ownerless;
  }
  if (!wanted && !cook->searching) return;
  bool searched = cook->searching;
  cook->searching = wanted && cook_all_with_parts(cook);
  if (!searched || cook->searching) return;
  // It is nobody's. Whoever was told to wait has to ask once more.
  for (int i = 0; i < cook->assets.count; i++) {
    cok_asset *asset = cook->assets.items[i];
    if (!asset->ownerless || !asset->awaited) continue;
    asset->awaited = false;
    announce_all(cook, asset);
  }
}

// For an ID that is no file's and no known part's.
static spfx_load_state search(cok_state *cook, cok_asset *asset) {
  asset->ownerless = true;
  asset->stale = false;
  if (!cook->searching) cook->searching = cook_all_with_parts(cook);
  asset->awaited = cook->searching;
  return cook->searching ? SPFX_LOAD_PENDING : SPFX_LOAD_UNKNOWN;
}

static spfx_load_state no_importer(cok_state *cook, cok_asset *asset, prj_file *file) {
  if (prj_stranger(file))
    prj_report_stranger(cook->project, file);
  else if ((asset->stale || !asset->told) && prj_usable(cook->project, file)) // Damage has been said.
    bas_report(cook->project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "cook.no-importer",
                           .hint = "Convert it to a kind of file the engine reads, such as PNG or glTF.",
                           .path = file->path,
                           .asset = file->id},
               "The engine can't use this kind of file.");
  asset->stale = false;
  asset->told = true;
  return SPFX_LOAD_FAILED;
}

static spfx_load_state source_get(void *user, spfx_id id, const void **blob, size_t *size) {
  cok_state *cook = user;
  spfx_project *project = cook->project;
  if (!id.value) return SPFX_LOAD_UNKNOWN;
  prj_flush_changes(project);
  spfx_id owner = cok_owner_of(project, id);
  prj_file *file = owner.value ? prj_file_of(project, owner) : NULL;
  cok_asset *asset = asset_for(cook, owner.value ? owner : id);
  remember_asked(cook, asset, id);
  if (!owner.value) return search(cook, asset);
  if (!file || !cok_exists(project, file)) {
    // Remembered all the same, so a file that turns up later is cooked and announced.
    if (!asset->busy && !asset->queued) asset->stale = false;
    return SPFX_LOAD_UNKNOWN;
  }
  if (!cok_importer_for(project, file)) return no_importer(cook, asset, file);
  if (asset->stale || asset->busy || asset->queued) {
    asset->awaited = true;
    request(cook, asset);
    return SPFX_LOAD_PENDING;
  }
  const cok_output *output = output_of(asset->good, id);
  if (!output) return asset->failed ? SPFX_LOAD_FAILED : SPFX_LOAD_UNKNOWN;
  *blob = output->blob;
  *size = output->size;
  return SPFX_LOAD_READY;
}

static spfx_id source_find(void *user, const char *path) {
  // A part has no path of its own in a pack either.
  if (!path || (path[0] == '@' && strchr(path, ':'))) return (spfx_id){0};
  return cok_find(((cok_state *)user)->project, path);
}

static bool next_changed(cok_state *cook, spfx_id *asset) {
  if (cook->changed_first == cook->changed.count) {
    cook->changed_first = cook->changed.count = 0;
    return false;
  }
  *asset = cook->changed.items[cook->changed_first++];
  bas_map_remove(&cook->in_changed, asset->value);
  return true;
}

static bool source_changed(void *user, spfx_id *asset) {
  cok_state *cook = user;
  if (next_changed(cook, asset)) return true;
  spfx_project_update(cook->project);
  return next_changed(cook, asset);
}

const spfx_asset_source *spfx_project_source(spfx_project *project) {
  return &project->cook->source;
}

// ---- What is inside a file ----

size_t spfx_project_parts(spfx_project *project, spfx_id file, spfx_asset_part *out, size_t capacity) {
  cok_state *cook = project->cook;
  prj_flush_changes(project);
  const prj_file *known = file.value ? prj_file_of(project, file) : NULL;
  if (!known) return 0;
  cok_asset *asset = asset_for(cook, file);
  // Nobody waits for a blob, so it isn't noted as asked for, and a file nobody can cook is no fault here.
  if (asset->stale && cok_exists(project, known) && cok_importer_for(project, known)) request(cook, asset);
  size_t count = asset->good ? (size_t)asset->good->outputs.count : 0;
  for (size_t i = 0; i < count && i < capacity; i++) {
    const cok_output *output = &asset->good->outputs.items[i];
    out[i] = (spfx_asset_part){output->id, output->part, output->type};
  }
  return count;
}

spfx_id spfx_project_file_of(const spfx_project *project, spfx_id id) {
  return id.value ? cok_owner_of(project, id) : (spfx_id){0};
}

// ---- Importers ----

static bool shares_ending(const char *endings, const char *others) {
  for (const char *at = endings; *at;) {
    char name[64];
    size_t span = strcspn(at, ",");
    SDL_snprintf(name, sizeof(name), "x.%.*s", (int)BAS_MIN(span, (size_t)60), at);
    if (cok_ending_in(name, others)) return true;
    at += span + (at[span] == ',');
  }
  return false;
}

bool spfx_project_add_importer(spfx_project *project, const spfx_importer *importer) {
  cok_state *cook = project->cook;
  spfx_diag diag = {.severity = SPFX_ERROR, .code = "cook.importer"};
  if (!importer->name || !importer->cook || !importer->document_type == !importer->extensions) {
    bas_report(project->diag, diag,
               "An importer needs a name, a function, and either file endings or a document type.");
    return false;
  }
  for (int i = 0; i < cook->importers.count; i++) {
    const spfx_importer *other = cook->importers.items[i];
    bool taken = !strcmp(other->name, importer->name);
    if (other->document_type && importer->document_type)
      taken |= !strcmp(other->document_type, importer->document_type);
    if (other->extensions && importer->extensions)
      taken |= shares_ending(importer->extensions, other->extensions);
    if (!taken) continue;
    bas_report(project->diag, diag, "The importer \"%s\" can't be added: \"%s\" already does the same.",
               importer->name, other->name);
    return false;
  }
  BAS_PUSH(project->allocator, &cook->importers, importer);
  // Whatever nobody could cook before may work now.
  for (int i = 0; i < cook->assets.count; i++)
    if (!latest(cook->assets.items[i])) cook->assets.items[i]->stale = true;
  return true;
}

// ---- Life ----

cok_state *cok_create(spfx_project *project) {
  cok_state *cook = BAS_NEW(project->allocator, cok_state);
  cook->project = project;
  atomic_init(&cook->stop, false);
  bas_map_init(&cook->owners, project->allocator);
  bas_map_init(&cook->by_id, project->allocator);
  bas_map_init(&cook->in_changed, project->allocator);
  cook->source = (spfx_asset_source){cook, source_get, source_find, source_changed};
  return cook;
}

void cok_stop(cok_state *cook) {
  atomic_store(&cook->stop, true);
}

void cok_destroy(cok_state *cook) {
  spfx_allocator a = cook->project->allocator;
  for (int i = 0; i < cook->assets.count; i++) {
    cok_asset *asset = cook->assets.items[i];
    cok_result_free(asset->good);
    cok_result_free(asset->failed);
    BAS_ARRAY_FREE(a, &asset->asked);
    BAS_ARRAY_FREE(a, &asset->touched);
    BAS_DELETE(a, asset);
  }
  cok_view_drop(cook);
  BAS_ARRAY_FREE(a, &cook->importers);
  BAS_ARRAY_FREE(a, &cook->assets);
  BAS_ARRAY_FREE(a, &cook->queue);
  BAS_ARRAY_FREE(a, &cook->changed);
  bas_map_free(&cook->owners);
  bas_map_free(&cook->by_id);
  bas_map_free(&cook->in_changed);
  BAS_DELETE(a, cook);
}

void cok_update(cok_state *cook) {
  plt_jobs_pump(cook->project->jobs, BUDGET_MS);
  Uint64 begin = SDL_GetTicksNS();
  int done = 0;
  while (done < cook->queue.count && (!done || SDL_GetTicksNS() - begin < BUDGET_MS * SDL_NS_PER_MS)) {
    cok_asset *asset = cook->queue.items[done++];
    asset->queued = false;
    start(cook, asset);
  }
  // Cooking one may have queued others behind the rest.
  cook->queue.count -= done;
  if (done && cook->queue.count)
    memmove(cook->queue.items, cook->queue.items + done, sizeof(cok_asset *) * (size_t)cook->queue.count);
}
