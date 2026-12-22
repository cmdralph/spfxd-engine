// One cook: gathering what it may see, asking the cache, running the importer and delivering the result.
#include "import/cook.h"
#include "document/model.h"

#include <SDL3/SDL.h>
#include <spfx/asset_format.h>
#include <spfx/script_blob.h>
#include <spfx/shader_format.h>
#include <stdlib.h>

#define KEY_VERSION 1 // Raise it when what a key covers or how a result is stored changes.
#define ASK_ENDING  ".ask"
#define OUT_ENDING  ".out"

// Workers must not use the project's allocator, which may belong to one thread.
static spfx_allocator heap_of(void) {
  return bas_allocator_or_default((spfx_allocator){0});
}

static char *copy_text(const char *text) {
  size_t size = strlen(text) + 1;
  return memcpy(bas_alloc(heap_of(), size), text, size);
}

static tls_os_data copy_bytes(const void *bytes, size_t size) {
  uint8_t *copy = bas_alloc(heap_of(), size + 1);
  if (size) memcpy(copy, bytes, size);
  copy[size] = 0;
  return (tls_os_data){copy, size};
}

// ---- What workers may know ----

static int by_view_path(const void *a, const void *b) {
  return strcmp(((const cok_view_file *)a)->path, ((const cok_view_file *)b)->path);
}

// doc: whose unsaved text stands for the file, or none.
static void add_to_view(cok_view *view, spfx_project *project, const char *path, spfx_id id, spfx_id doc) {
  cok_view_file entry = {.path = bas_arena_strdup(&view->arena, bas_str(path)), .id = id};
  size_t size = 0;
  char *text = spfx_store_dirty(project->store, doc) ? spfx_store_write(project->store, doc, &size) : NULL;
  if (text) {
    char *copy = bas_arena_alloc(&view->arena, size + 1);
    memcpy(copy, text, size);
    copy[size] = 0;
    entry.text = copy;
    entry.size = size;
    spfx_store_free(project->store, text);
  }
  BAS_PUSH(heap_of(), &view->files, entry);
}

static void view_release(cok_view *view) {
  if (!view || --view->users) return;
  BAS_ARRAY_FREE(heap_of(), &view->files);
  bas_map_free(&view->ids);
  bas_arena_free(&view->arena);
  BAS_DELETE(heap_of(), view);
}

static cok_view *view_acquire(spfx_project *project) {
  cok_state *cook = project->cook;
  if (cook->view && cook->view_revision == project->revision) {
    cook->view->users++;
    return cook->view;
  }
  view_release(cook->view);
  cok_view *view = BAS_NEW(heap_of(), cok_view);
  bas_arena_init(&view->arena, heap_of(), 0);
  bas_map_init(&view->ids, heap_of());
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (!cok_exists(project, file)) continue;
    bool sidecar = file->home == PRJ_HOME_SIDECAR;
    add_to_view(view, project, file->path, file->id, sidecar ? (spfx_id){0} : file->id);
    bas_map_set(&view->ids, file->id.value, 1);
    char path[TLS_PATH_BUFFER];
    if (sidecar && spfx_store_dirty(project->store, file->id))
      add_to_view(view, project, prj_text_path(file, path), (spfx_id){0}, file->id);
  }
  if (view->files.count)
    qsort(view->files.items, (size_t)view->files.count, sizeof(cok_view_file), by_view_path);
  view->users = 2; // The state's and the caller's.
  cook->view = view;
  cook->view_revision = project->revision;
  return view;
}

void cok_view_drop(cok_state *cook) {
  view_release(cook->view);
  cook->view = NULL;
}

static const cok_view_file *view_find(const cok_view *view, const char *path) {
  cok_view_file key = {.path = path};
  if (!view->files.count) return NULL;
  return bsearch(&key, view->files.items, (size_t)view->files.count, sizeof(key), by_view_path);
}

// ---- Finding ----

// "@id" and "@id:part". False if text is a path.
static bool parse_asset_ref(const char *text, spfx_ref *ref) {
  if (text[0] != '@') return false;
  if (!spfx_ref_parse(text, ref) || ref->depth) *ref = (spfx_ref){0};
  return true;
}

static spfx_id id_of_ref(const spfx_ref *ref) {
  return ref->part[0] ? spfx_id_derive_name(ref->asset, ref->part) : ref->asset;
}

bool cok_exists(const spfx_project *project, const prj_file *file) {
  if (file->problem != PRJ_FINE) return false;
  return !prj_file_missing(file) || spfx_store_state(project->store, file->id) != SPFX_DOC_NONE;
}

spfx_id cok_find(const spfx_project *project, const char *text) {
  spfx_ref ref;
  char normal[TLS_PATH_MAX + 1];
  bool by_id = parse_asset_ref(text, &ref);
  if (!by_id && tls_path_normalise(bas_str(text), normal)) return (spfx_id){0};
  const prj_file *file = by_id ? prj_file_of(project, ref.asset) : prj_file_at(project, normal);
  if (!file || !cok_exists(project, file)) return (spfx_id){0};
  return by_id ? id_of_ref(&ref) : file->id;
}

static spfx_id find_in_view(const cok_view *view, const char *text) {
  spfx_ref ref;
  if (parse_asset_ref(text, &ref))
    return bas_map_get(&view->ids, ref.asset.value, NULL) ? id_of_ref(&ref) : (spfx_id){0};
  char normal[TLS_PATH_MAX + 1];
  if (tls_path_normalise(bas_str(text), normal)) return (spfx_id){0};
  const cok_view_file *file = view_find(view, normal);
  return file ? file->id : (spfx_id){0};
}

// ---- Asking ----

static void read_answer(spfx_import *io, cok_ask *ask) {
  const cok_view_file *file = view_find(io->view, ask->text);
  if (file && file->text)
    ask->data = copy_bytes(file->text, file->size);
  else if (io->os.read_file(io->os.user, io->root, ask->text, PRJ_MAX_SOURCE, heap_of(), &ask->data) !=
           TLS_OS_OK)
    return; // The same as no file; the zero hash says so.
  ask->answer = tls_sha256_of(ask->data.bytes, ask->data.size);
}

static void id_answer(cok_ask *ask, spfx_id id) {
  for (int i = 0; i < 8; i++) ask->answer.bytes[i] = (uint8_t)(id.value >> (8 * i));
}

spfx_id cok_answer_id(const cok_ask *ask) {
  spfx_id id = {0};
  for (int i = 0; i < 8; i++) id.value |= (uint64_t)ask->answer.bytes[i] << (8 * i);
  return id;
}

const cok_ask *cok_ask_for(spfx_import *io, cok_ask_kind kind, const char *text, bool by_importer) {
  for (int i = 0; i < io->asks.count; i++) {
    cok_ask *earlier = &io->asks.items[i];
    if (earlier->kind != kind || strcmp(earlier->text, text) != 0) continue;
    if (by_importer && !earlier->order) earlier->order = ++io->asked;
    return earlier;
  }
  cok_ask fresh = {.kind = kind, .order = by_importer ? ++io->asked : 0};
  fresh.text = bas_arena_strdup(&io->arena, bas_str(text));
  switch (kind) {
  case COK_ASK_READ: read_answer(io, &fresh); break;
  case COK_ASK_FIND: id_answer(&fresh, find_in_view(io->view, text)); break;
  case COK_ASK_PATH: fresh.answer = tls_sha256_of(io->path, strlen(io->path)); break;
  case COK_ASK_ASSET: id_answer(&fresh, io->asset); break;
  case COK_ASK_NONE: break;
  }
  BAS_PUSH(heap_of(), &io->asks, fresh);
  return &io->asks.items[io->asks.count - 1];
}

// ---- Keys ----

static void add_number(doc_text *text, uint64_t value) {
  char data[8];
  for (int i = 0; i < 8; i++) data[i] = (char)(uint8_t)(value >> (8 * i));
  doc_text_add(text, (spfx_str){data, 8});
}

static void add_bytes(doc_text *text, const void *data, size_t size) {
  add_number(text, size);
  doc_text_add(text, (spfx_str){data, size});
}

static uint32_t this_platform(void) {
#if defined(_WIN32)
  return 2;
#elif defined(__APPLE__)
  return 1;
#else
  return 3;
#endif
}

static tls_sha256 key_of_source(const spfx_import *io) {
  static const uint64_t layouts[] = {KEY_VERSION,       SPFX_BLOB_VERSION,    SPFX_TEXTURE_LAYOUT,
                                     SPFX_MESH_LAYOUT,  SPFX_MATERIAL_LAYOUT, SPFX_SETTINGS_LAYOUT,
                                     SPFX_SCENE_LAYOUT, SPFX_SCRIPT_LAYOUT,   SPFX_SHADER_VERSION};
  doc_text text = {.allocator = heap_of()};
  for (int i = 0; i < BAS_COUNT(layouts); i++) add_number(&text, layouts[i]);
  add_bytes(&text, io->importer->name, strlen(io->importer->name));
  add_number(&text, io->importer->version);
  add_number(&text, io->target.platform ? io->target.platform : this_platform());
  add_number(&text, io->target.release);
  add_bytes(&text, io->source_hash.bytes, sizeof(io->source_hash.bytes));
  add_number(&text, (uint64_t)io->settings.count);
  for (int i = 0; i < io->settings.count; i++) {
    add_bytes(&text, io->settings.items[i].key, strlen(io->settings.items[i].key));
    add_bytes(&text, io->settings.items[i].value, strlen(io->settings.items[i].value));
  }
  tls_sha256 key = tls_sha256_of(text.ptr, text.len);
  doc_text_free(&text);
  return key;
}

static tls_sha256 key_of_answers(const spfx_import *io) {
  doc_text text = {.allocator = heap_of()};
  add_bytes(&text, io->source_key.bytes, sizeof(io->source_key.bytes));
  for (int i = 0; i < io->asks.count; i++) {
    const cok_ask *asked = &io->asks.items[i];
    add_number(&text, (uint64_t)asked->kind);
    add_bytes(&text, asked->text, strlen(asked->text));
    add_bytes(&text, asked->answer.bytes, sizeof(asked->answer.bytes));
  }
  tls_sha256 key = tls_sha256_of(text.ptr, text.len);
  doc_text_free(&text);
  return key;
}

static int by_order(const void *a, const void *b) {
  return ((const cok_ask *)a)->order - ((const cok_ask *)b)->order;
}

// Leaves only what the importer asked itself, in the order it did.
static void keep_asked(spfx_import *io) {
  int kept = 0;
  for (int i = 0; i < io->asks.count; i++) {
    if (io->asks.items[i].order)
      io->asks.items[kept++] = io->asks.items[i];
    else
      tls_os_data_free(heap_of(), &io->asks.items[i].data);
  }
  io->asks.count = kept;
  if (kept) qsort(io->asks.items, (size_t)kept, sizeof(cok_ask), by_order);
}

// ---- Running ----

static bool has_text(cok_ask_kind kind) {
  return kind == COK_ASK_READ || kind == COK_ASK_FIND;
}

static bool load_from_cache(spfx_import *io) {
  tls_os_data data;
  if (!io->user_dir || !cok_cache_load(&io->os, io->user_dir, &io->source_key, ASK_ENDING, &data))
    return false;
  cok_questions questions;
  bool ok = cok_questions_decode(data.bytes, data.size, &questions);
  tls_os_data_free(heap_of(), &data);
  if (!ok) return false;
  for (int i = 0; i < questions.count; i++) {
    const char *text = questions.items[i].text;
    cok_ask_for(io, questions.items[i].kind, text ? text : "", false);
  }
  cok_questions_free(&questions);
  tls_sha256 key = key_of_answers(io);
  if (!cok_cache_load(&io->os, io->user_dir, &key, OUT_ENDING, &data)) return false;
  cok_result *cached = BAS_NEW(heap_of(), cok_result);
  ok = cok_result_decode(data.bytes, data.size, io->asset, cached);
  tls_os_data_free(heap_of(), &data);
  if (!ok) {
    cok_result_free(cached);
    return false;
  }
  cached->asset = io->asset;
  cached->ok = cached->from_cache = true;
  cached->key = key;
  cok_result_free(io->result);
  io->result = cached;
  return true;
}

static void run_importer(spfx_import *io) {
  bool ok = io->importer->cook(io, io->importer->user);
  cok_place_last_needs(io);
  if (!io->failed && (!ok || !io->result->outputs.count))
    spfx_import_fail(io, "This file can't be used, and its importer didn't say why.",
                     "Try another file. If this one works elsewhere, please report it.");
  keep_asked(io);
  io->result->key = key_of_answers(io);
  io->result->ok = !io->failed;
  if (io->failed || !io->user_dir) return;
  cok_questions questions = {0};
  for (int i = 0; i < io->asks.count; i++) {
    const cok_ask *asked = &io->asks.items[i];
    cok_question question = {asked->kind, has_text(asked->kind) ? copy_text(asked->text) : NULL};
    BAS_PUSH(heap_of(), &questions, question);
  }
  cok_questions_encode(&questions, &io->new_questions);
  cok_questions_free(&questions);
  cok_result_encode(io->result, &io->new_result);
}

static void keep_dependencies(spfx_import *io) {
  for (int i = 0; i < io->asks.count; i++) {
    const cok_ask *asked = &io->asks.items[i];
    if (!has_text(asked->kind)) continue;
    cok_dependency dependency = {.kind = asked->kind, .text = copy_text(asked->text)};
    if (asked->kind == COK_ASK_FIND) dependency.id = cok_answer_id(asked);
    BAS_PUSH(heap_of(), &io->result->dependencies, dependency);
  }
}

static void work(void *user) {
  spfx_import *io = user;
  if (atomic_load(io->stop) || io->failed) return;
  if (!io->have_source) {
    tls_os_status status =
        io->os.read_file(io->os.user, io->root, io->path, PRJ_MAX_SOURCE, heap_of(), &io->source);
    if (status != TLS_OS_OK) {
      char message[256];
      SDL_snprintf(message, sizeof(message), "This file can't be read: %s.", tls_os_explain(status));
      spfx_import_fail(io, message, "Check that it is there and holds less than 1 GiB.");
      return;
    }
  }
  io->source_hash = tls_sha256_of(io->source.bytes, io->source.size);
  io->source_key = key_of_source(io);
  if (!load_from_cache(io)) run_importer(io);
  keep_dependencies(io);
}

// ---- Delivering ----

typedef struct cache_job {
  tls_os os;
  char *user_dir;
  tls_sha256 source_key, key;
  tls_os_data questions, result;
  bool trim;
} cache_job;

static void cache_work(void *user) {
  cache_job *job = user;
  // The outputs first, so a list never leads to nothing.
  cok_cache_store(&job->os, job->user_dir, &job->key, OUT_ENDING, &job->result);
  cok_cache_store(&job->os, job->user_dir, &job->source_key, ASK_ENDING, &job->questions);
  if (job->trim) cok_cache_trim(&job->os, job->user_dir, COK_CACHE_LIMIT);
}

static void cache_done(void *user) {
  cache_job *job = user;
  tls_os_data_free(heap_of(), &job->questions);
  tls_os_data_free(heap_of(), &job->result);
  bas_free(heap_of(), job->user_dir, strlen(job->user_dir) + 1);
  BAS_DELETE(heap_of(), job);
}

// Writing waits for the disk, so it must not hold up whoever wants the result.
static void write_cache(spfx_import *io) {
  if (!io->new_result.bytes) return;
  cok_state *cook = io->project->cook;
  cache_job *job = BAS_NEW(heap_of(), cache_job);
  *job = (cache_job){.os = io->os,
                     .user_dir = copy_text(io->user_dir),
                     .source_key = io->source_key,
                     .key = io->result->key,
                     .questions = io->new_questions,
                     .result = io->new_result,
                     .trim = !cook->trimmed};
  cook->trimmed = true;
  io->new_questions = io->new_result = (tls_os_data){0};
  plt_jobs_background(io->project->jobs, cache_work, cache_done, job);
}

// The file was read whole, so its content is known should it get another name.
static void note_content(const spfx_import *io) {
  prj_file *file = prj_file_of(io->project, io->asset);
  if (!file || io->have_source || !io->source.bytes || file->home != PRJ_HOME_SIDECAR ||
      file->main.size != io->source.size)
    return;
  file->content = (prj_content){.known = true, .size = io->source.size};
  memcpy(file->content.hash, io->source_hash.bytes, sizeof(file->content.hash));
}

static void deliver(void *user) {
  spfx_import *io = user;
  spfx_allocator a = heap_of();
  note_content(io);
  write_cache(io);
  cok_learn_parts(io->project, io->result);
  io->done(io->project, io->result, io->user);
  view_release(io->view);
  for (int i = 0; i < io->asks.count; i++) tls_os_data_free(a, &io->asks.items[i].data);
  BAS_ARRAY_FREE(a, &io->asks);
  BAS_ARRAY_FREE(a, &io->needs);
  BAS_ARRAY_FREE(a, &io->settings);
  tls_os_data_free(a, &io->source);
  bas_arena_free(&io->arena);
  BAS_DELETE(a, io);
}

// ---- Starting ----

bool cok_ending_in(const char *path, const char *endings) {
  const char *slash = strrchr(path, '/'), *dot = strrchr(path, '.');
  if (!dot || (slash && dot < slash)) return false;
  size_t len = strlen(dot + 1);
  for (const char *at = endings; *at;) {
    size_t span = strcspn(at, ",");
    if (span == len && span && !SDL_strncasecmp(at, dot + 1, len)) return true;
    at += span + (at[span] == ',');
  }
  return false;
}

const spfx_importer *cok_importer_for(const spfx_project *project, const prj_file *file) {
  const cok_state *cook = project->cook;
  for (int i = 0; i < cook->importers.count; i++) {
    const spfx_importer *importer = cook->importers.items[i];
    if (importer->document_type) {
      if (file->home == PRJ_HOME_DOCUMENT && !strcmp(importer->document_type, file->type)) return importer;
    } else if (file->home != PRJ_HOME_DOCUMENT && cok_ending_in(file->path, importer->extensions)) {
      return importer;
    }
  }
  return NULL;
}

static int by_key(const void *a, const void *b) {
  return strcmp(((const cok_setting *)a)->key, ((const cok_setting *)b)->key);
}

static void take_settings(spfx_import *io, spfx_project *project, const prj_file *file) {
  tls_os_data text;
  char path[TLS_PATH_BUFFER];
  if (prj_read_text(project, file, &text) != TLS_OS_OK) return; // No sidecar yet: every default.
  doc_context context = {.allocator = project->allocator, .diag = project->diag, .quiet = true};
  doc_tree *tree = doc_parse(&context, prj_text_path(file, path), file->id, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  if (!tree) return;
  static const char *const own[] = {"spfx", "id", "size", "hash"};
  for (int i = 0; i < tree->root.entries.count; i++) {
    const doc_entry *entry = &tree->root.entries.items[i];
    bool skip = !entry->value.ptr;
    for (int k = 0; k < BAS_COUNT(own); k++) skip |= !strcmp(entry->key.ptr, own[k]);
    if (skip) continue;
    cok_setting setting = {bas_arena_strdup(&io->arena, entry->key),
                           bas_arena_strdup(&io->arena, entry->value)};
    BAS_PUSH(heap_of(), &io->settings, setting);
  }
  doc_tree_free(tree);
  if (io->settings.count) qsort(io->settings.items, (size_t)io->settings.count, sizeof(cok_setting), by_key);
}

// Takes the document's text as what the key covers. False if there is none that may be cooked.
static bool take_document(spfx_import *io, spfx_project *project, const prj_file *file) {
  size_t errors = project->errors;
  tls_os_data text;
  if (prj_load(project, file->id) && prj_read_text(project, file, &text) == TLS_OS_OK) {
    io->source = copy_bytes(text.bytes, text.size);
    io->have_source = true;
    tls_os_data_free(project->allocator, &text);
    return true;
  }
  if (prj_usable(project, file) && project->errors == errors)
    spfx_import_fail(io, "This file has errors, so it can't be used.", "Repair it in a text editor.");
  return false;
}

bool cok_start(spfx_project *project, const prj_file *file, const spfx_cook_target *target,
               void (*done)(spfx_project *project, cok_result *result, void *user), void *user) {
  const spfx_importer *importer = cok_importer_for(project, file);
  if (!importer) return false;
  spfx_import *io = BAS_NEW(heap_of(), spfx_import);
  io->project = project;
  io->stop = &project->cook->stop;
  io->os = project->os;
  io->root = project->root;
  io->user_dir = project->user_dir;
  io->importer = importer;
  io->target = *target;
  io->asset = file->id;
  io->document = importer->document_type != NULL;
  io->done = done;
  io->user = user;
  bas_arena_init(&io->arena, heap_of(), 4096);
  io->path = bas_arena_strdup(&io->arena, bas_str(file->path));
  io->result = BAS_NEW(heap_of(), cok_result);
  io->result->asset = file->id;
  // Why a damaged file can't be cooked has been said, so its cook fails without a word.
  io->failed = !prj_usable(project, file);
  bool ready = !io->failed && (!io->document || take_document(io, project, file));
  if (!prj_usable(project, file)) io->result->key = file->faulty;
  io->view = view_acquire(project);
  if (io->document) {
    if (ready) work(io);
    deliver(io);
    return true;
  }
  if (ready && file->home == PRJ_HOME_SIDECAR) take_settings(io, project, file);
  const cok_view_file *unsaved = view_find(io->view, io->path);
  if (unsaved && unsaved->text) {
    io->source = copy_bytes(unsaved->text, unsaved->size);
    io->have_source = true;
  }
  plt_jobs_background(project->jobs, work, deliver, io);
  return true;
}

// ---- After a cook ----

void cok_report_notes(spfx_project *project, const cok_result *result) {
  const prj_file *file = prj_file_of(project, result->asset);
  for (int i = 0; i < result->notes.count; i++) {
    const cok_note *n = &result->notes.items[i];
    bas_report(project->diag,
               (spfx_diag){.severity = n->severity,
                           .code = n->code,
                           .hint = n->hint,
                           .path = file ? file->path : NULL,
                           .asset = result->asset,
                           .object = n->object,
                           .line = n->line,
                           .column = n->column},
               "%s", n->message);
  }
}

void cok_learn_reference(spfx_project *project, const char *text) {
  spfx_ref ref;
  if (parse_asset_ref(text, &ref) && ref.part[0])
    bas_map_set(&project->cook->owners, id_of_ref(&ref).value, ref.asset.value);
}

void cok_learn_parts(spfx_project *project, const cok_result *result) {
  bas_map *owners = &project->cook->owners;
  for (int i = 0; i < result->outputs.count; i++)
    if (result->outputs.items[i].part[0])
      bas_map_set(owners, result->outputs.items[i].id.value, result->asset.value);
  for (int i = 0; i < result->dependencies.count; i++) {
    const cok_dependency *dependency = &result->dependencies.items[i];
    if (dependency->kind == COK_ASK_FIND) cok_learn_reference(project, dependency->text);
  }
}

spfx_id cok_owner_of(const spfx_project *project, spfx_id id) {
  spfx_id owner = {0};
  if (prj_file_of(project, id)) return id;
  bas_map_get(&project->cook->owners, id.value, &owner.value);
  return owner;
}

// ---- Everything at once ----

void cok_wait(spfx_project *project, const int *running) {
  while (*running)
    if (!plt_jobs_pump(project->jobs, 4)) SDL_Delay(1);
}

typedef struct cook_count {
  int running;
  size_t cooked, failed;
} cook_count;

static void count_one(spfx_project *project, cok_result *result, void *user) {
  cook_count *count = user;
  count->running--;
  (*(result->ok ? &count->cooked : &count->failed))++;
  cok_report_notes(project, result);
  cok_result_free(result);
}

bool cok_cook_all(spfx_project *project, const spfx_cook_target *target, size_t *cooked, size_t *failed) {
  prj_flush_changes(project);
  cook_count count = {0};
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (!cok_exists(project, file)) continue;
    if (!cok_importer_for(project, file) && !prj_usable(project, file)) count.failed++;
    count.running++;
    if (!cok_start(project, file, target, count_one, &count)) count.running--;
  }
  cok_wait(project, &count.running);
  if (cooked) *cooked = count.cooked;
  if (failed) *failed = count.failed;
  return !count.failed;
}
