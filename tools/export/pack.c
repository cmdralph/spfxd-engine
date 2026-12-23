// Writes the pack an exported game carries: every asset that its settings and start scene lead to.
#include "import/cook.h"

#include <SDL3/SDL_iostream.h>
#include <stdlib.h>

#define PACK_ALIGN ((size_t)16)

typedef struct cooked { // One source and everything it became.
  cok_result *result;
  bool reported;
} cooked;

typedef struct wanted {
  spfx_id id;
  const prj_file *from; // What asked for it.
  const cok_output *output;
} wanted;

typedef struct packer {
  spfx_project *project;
  spfx_cook_target target;
  int running;
  bool failed;
  bas_map seen;     // IDs in items.
  bas_map by_owner; // Asset ID to an index in cooks.
  BAS_ARRAY(cooked) cooks;
  BAS_ARRAY(wanted) items;
} packer;

static void want(packer *p, spfx_id id, const prj_file *from) {
  if (bas_map_get(&p->seen, id.value, NULL)) return;
  bas_map_set(&p->seen, id.value, 1);
  wanted item = {.id = id, .from = from};
  BAS_PUSH(p->project->allocator, &p->items, item);
}

static void refuse(packer *p, const prj_file *file, const char *code, const char *message, const char *hint) {
  p->failed = true;
  bas_report(p->project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = code,
                         .hint = hint,
                         .path = file ? file->path : NULL,
                         .asset = file ? file->id : (spfx_id){0}},
             "%s", message);
}

// ---- What belongs in it ----

static void want_reference(void *user, const spfx_ref *ref, const char *hint) {
  packer *p = user;
  (void)hint;
  if (ref->asset.value) want(p, ref->asset, prj_file_of(p->project, p->project->id));
}

// Zero, with a diagnostic, if the project names no scene to start with.
static spfx_id want_first(packer *p) {
  spfx_project *project = p->project;
  const prj_file *settings = prj_file_of(project, project->id), *scene = NULL;
  spfx_at root = {.doc = project->id};
  spfx_ref ref;
  if (!prj_load(project, project->id)) {
    p->failed = true;
    return (spfx_id){0};
  }
  want(p, project->id, settings);
  if (spfx_doc_get_ref(project->store, root, "start_scene", &ref)) scene = prj_file_of(project, ref.asset);
  if (!scene || strcmp(scene->type, "scene") != 0) {
    refuse(p, settings, "pack.no-start-scene", "The project doesn't say which scene the game starts with.",
           "Choose a start scene in the project settings.");
    return (spfx_id){0};
  }
  want(p, scene->id, settings);
  const char *always = spfx_doc_get(project->store, root, "export.always");
  if (always) prj_each_reference(always, strlen(always), want_reference, p);
  return scene->id;
}

// ---- Cooking ----

typedef struct delivery {
  packer *packer;
  int index;
} delivery;

static void receive(spfx_project *project, cok_result *result, void *user) {
  delivery *d = user;
  d->packer->cooks.items[d->index].result = result;
  d->packer->running--;
  BAS_DELETE(project->allocator, d);
}

static void cook_for(packer *p, const wanted *item) {
  spfx_project *project = p->project;
  spfx_id owner = cok_owner_of(project, item->id);
  prj_file *file = owner.value ? prj_file_of(project, owner) : NULL;
  if (!file || !cok_exists(project, file)) {
    refuse(p, item->from, "pack.missing-asset", "This uses an asset that isn't in the project.",
           "Choose another asset, or put the file back.");
    return;
  }
  if (bas_map_get(&p->by_owner, owner.value, NULL)) return;
  bas_map_set(&p->by_owner, owner.value, (uint64_t)p->cooks.count);
  delivery *d = BAS_NEW(project->allocator, delivery);
  *d = (delivery){p, p->cooks.count};
  BAS_PUSH(project->allocator, &p->cooks, (cooked){0});
  p->running++;
  if (cok_start(project, file, &p->target, receive, d)) return;
  p->running--;
  BAS_DELETE(project->allocator, d);
  if (prj_stranger(file)) {
    prj_report_stranger(project, file);
    p->failed = true;
    return;
  }
  refuse(p, file, "cook.no-importer", "The engine can't use this kind of file.",
         "Convert it to a kind of file the engine reads, such as PNG or glTF.");
}

static void resolve(packer *p, int index) {
  wanted *item = &p->items.items[index];
  uint64_t at;
  spfx_id owner = cok_owner_of(p->project, item->id);
  if (!owner.value || !bas_map_get(&p->by_owner, owner.value, &at)) return; // Reported.
  cooked *cook = &p->cooks.items[at];
  if (!cook->result) return; // The same.
  if (!cook->reported) cok_report_notes(p->project, cook->result);
  cook->reported = true;
  if (!cook->result->ok) {
    p->failed = true;
    return;
  }
  for (int i = 0; i < cook->result->outputs.count; i++)
    if (cook->result->outputs.items[i].id.value == item->id.value)
      item->output = &cook->result->outputs.items[i];
  if (!item->output) {
    refuse(p, item->from, "pack.missing-part", "This uses a part of a file that the file doesn't have.",
           "Choose another part, or bring the old one back.");
    return;
  }
  spfx_blob_header head;
  const uint8_t *blob = item->output->blob;
  const prj_file *file = prj_file_of(p->project, owner);
  memcpy(&head, blob, sizeof(head));
  for (uint32_t i = 0; i < head.dep_count; i++) {
    spfx_id id;
    memcpy(&id, blob + sizeof(head) + (size_t)i * sizeof(id), sizeof(id));
    want(p, id, file); // May move the items.
  }
}

// Round by round, so that messages come in the same order on every run.
static void cook_everything(packer *p) {
  for (int first = 0; first < p->items.count;) {
    int end = p->items.count;
    for (int i = first; i < end; i++) cook_for(p, &p->items.items[i]);
    cok_wait(p->project, &p->running);
    for (int i = first; i < end; i++) resolve(p, i);
    first = end;
  }
}

// ---- Writing ----

static int by_id(const void *a, const void *b) {
  uint64_t x = ((const wanted *)a)->id.value, y = ((const wanted *)b)->id.value;
  return (x > y) - (x < y);
}

static int by_path(const void *a, const void *b) {
  return strcmp((*(const prj_file *const *)a)->path, (*(const prj_file *const *)b)->path);
}

static size_t aligned(size_t size) {
  return (size + PACK_ALIGN - 1) & ~(PACK_ALIGN - 1);
}

static tls_os_data build(packer *p, spfx_id start_scene) {
  spfx_allocator a = p->project->allocator;
  qsort(p->items.items, (size_t)p->items.count, sizeof(wanted), by_id);
  BAS_ARRAY(const prj_file *) named = {0};
  size_t names = 0;
  for (int i = 0; i < p->items.count; i++) {
    const prj_file *file = prj_file_of(p->project, p->items.items[i].id);
    if (!file) continue; // A part has no path.
    BAS_PUSH(a, &named, file);
    names += strlen(file->path);
  }
  qsort(named.items, (size_t)named.count, sizeof(named.items[0]), by_path);
  spfx_pack_header head = {.magic = SPFX_PACK_MAGIC,
                           .version = SPFX_PACK_VERSION,
                           .entry_count = (uint32_t)p->items.count,
                           .path_count = (uint32_t)named.count,
                           .start_scene = start_scene};
  size_t entries = sizeof(head), paths = entries + (size_t)p->items.count * sizeof(spfx_pack_entry);
  size_t text = paths + (size_t)named.count * sizeof(spfx_pack_path);
  size_t at = text + names, size = at;
  for (int i = 0; i < p->items.count; i++) size = aligned(size) + p->items.items[i].output->size;
  tls_os_data out = {bas_alloc_zero(a, size + 1), size};
  memcpy(out.bytes, &head, sizeof(head));
  for (int i = 0; i < p->items.count; i++) {
    const cok_output *output = p->items.items[i].output;
    at = aligned(at);
    spfx_pack_entry entry = {output->id, at, output->size};
    memcpy(out.bytes + entries + (size_t)i * sizeof(entry), &entry, sizeof(entry));
    memcpy(out.bytes + at, output->blob, output->size);
    at += output->size;
  }
  for (int i = 0; i < named.count; i++) {
    size_t length = strlen(named.items[i]->path);
    spfx_pack_path path = {named.items[i]->id, (uint32_t)text, (uint32_t)length};
    memcpy(out.bytes + paths + (size_t)i * sizeof(path), &path, sizeof(path));
    memcpy(out.bytes + text, named.items[i]->path, length);
    text += length;
  }
  BAS_ARRAY_FREE(a, &named);
  return out;
}

// Whether the file at a path starts like a pack.
static bool is_pack(const char *path) {
  SDL_IOStream *file = SDL_IOFromFile(path, "rb");
  uint32_t magic = 0;
  bool yes = file && SDL_ReadIO(file, &magic, sizeof(magic)) == sizeof(magic) && magic == SPFX_PACK_MAGIC;
  if (file) SDL_CloseIO(file);
  return yes;
}

static bool write_pack(spfx_project *project, const char *out_path, const tls_os_data *data) {
  const char *slash = strrchr(out_path, '/');
#ifdef _WIN32
  const char *other = strrchr(out_path, '\\');
  if (other && (!slash || other > slash)) slash = other;
#endif
  bas_arena arena;
  bas_arena_init(&arena, project->allocator, 0);
  // The slash stays, because "C:" is not "C:/".
  size_t length = slash ? (size_t)(slash - out_path) + 1 : 0;
  const char *folder = length ? bas_arena_strdup(&arena, (spfx_str){out_path, length}) : ".";
  const tls_os *os = &project->os;
  tls_os_status status = os->make_folders(os->user, folder, "");
  // A pack may take the place of an earlier one and of nothing else: a slip in typing a name must cost no one
  // a file.
  bool in_the_way = false;
  if (status == TLS_OS_OK) {
    tls_os_info info;
    status = os->info(os->user, folder, out_path + length, &info);
    in_the_way = status == TLS_OS_OK && !(info.kind == TLS_KIND_FILE && is_pack(out_path));
    if (status == TLS_OS_NOT_FOUND) status = TLS_OS_OK;
  }
  if (status == TLS_OS_OK && !in_the_way)
    status = tls_os_replace(os, folder, out_path + length, data->bytes, data->size);
  bas_arena_free(&arena);
  if (in_the_way) {
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "pack.in-the-way",
                           .hint = "Give another name, or move the file away first.",
                           .path = out_path},
               "%s is there already and isn't a game's pack, so it was not replaced.", out_path);
    return false;
  }
  if (status == TLS_OS_OK) return true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "pack.unwritable",
                         .hint = "Choose another folder, or make room and check that you may write there.",
                         .path = out_path},
             "The game's data can't be written: %s.", tls_os_explain(status));
  return false;
}

bool spfx_project_pack(spfx_project *project, const spfx_cook_target *target, const char *out_path) {
  if (spfx_project_check(project)) {
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "pack.errors",
                           .hint = "Fix the errors reported before this one."},
               "The game can't be packed while the project has errors.");
    return false;
  }
  spfx_allocator a = project->allocator;
  packer p = {.project = project};
  if (target) p.target = *target;
  bas_map_init(&p.seen, a);
  bas_map_init(&p.by_owner, a);
  spfx_id start_scene = want_first(&p);
  if (!p.failed) cook_everything(&p);
  bool ok = !p.failed;
  if (ok) {
    tls_os_data data = build(&p, start_scene);
    ok = write_pack(project, out_path, &data);
    tls_os_data_free(a, &data);
  }
  for (int i = 0; i < p.cooks.count; i++) cok_result_free(p.cooks.items[i].result);
  BAS_ARRAY_FREE(a, &p.cooks);
  BAS_ARRAY_FREE(a, &p.items);
  bas_map_free(&p.seen);
  bas_map_free(&p.by_owner);
  return ok;
}
