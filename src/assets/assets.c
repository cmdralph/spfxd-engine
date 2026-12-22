#include "assets/internal.h"

#include <stdio.h>

// How much one update takes in, and how much of it goes to one asset before the next has its turn.
#define UPDATE_BYTES ((uint64_t)4 << 20)
#define PIECE_BYTES  ((uint64_t)1 << 20)
// What an asset costs at least, so that thousands of tiny ones are spread over updates too.
#define LEAST_COST 8192u

#define CHECKER_SIDE   32u
#define CHECKER_SQUARE 8u

typedef struct ast_entry {
  struct ast_entry *next; // All of them, for the end.
  spfx_id id;
  ast_state state;
  spfx_blob_type type; // What it holds. NONE until a first version is ready.
  bool waiting;        // In the list of the same name.
  bool changed;        // In the list of the same name.
  uint32_t complained; // One bit per wrong type it was used as.
  uint64_t asked;      // The update that last found it pending.
  uint64_t visited;    // The walk that last came by.

  // What callers point at. Made when first needed, and never moved.
  ast_image *image;
  ast_mesh *mesh;
  ast_material *material;

  void *
      payload; // Of everything callers don't get in another form. Of a scene, the last version that was good.
  size_t payload_size;
  spfx_prefab *scene; // Read from the payload when first asked for.
  bool unreadable;    // Reading it failed and was reported.
  bool renewed;       // A newer version of the scene waits to be read:
  void *fresh;
  size_t fresh_size;

  spfx_id *needs;
  uint32_t need_count;
  ast_job job; // The version on its way.
} ast_entry;

struct spfx_assets {
  gfx_device *gfx;
  const spfx_asset_source *source;
  const spfx_registry *registry;
  spfx_allocator allocator;
  spfx_diag_sink diag;

  bas_arena arena; // Entries and what callers point at.
  bas_map by_id;
  ast_entry *first;
  BAS_ARRAY(ast_entry *) waiting; // Asked for and not complete, the next in turn first.
  BAS_ARRAY(ast_entry *) changed; // Arrived again, from changed_first on.
  BAS_ARRAY(ast_entry *) stack;   // Of a walk.
  int changed_first;
  uint64_t update, walk;

  ast_image white, clear, missing;
  ast_mesh no_mesh;
  ast_material plain;
};

// ---- Placeholders ----

static bool make_images(spfx_assets *a) {
  a->white = (ast_image){.width = 1, .height = 1, .state = AST_READY};
  a->clear = (ast_image){.width = 1, .height = 1, .state = AST_LOADING};
  a->missing = (ast_image){
      .width = CHECKER_SIDE, .height = CHECKER_SIDE, .flags = SPFX_TEXTURE_SHARP, .state = AST_FAILED};
  if (!a->gfx) return true;

  const uint8_t magenta[4] = {255, 0, 255, 255}, black[4] = {0, 0, 0, 255};
  uint32_t checker[CHECKER_SIDE * CHECKER_SIDE];
  for (uint32_t i = 0; i < CHECKER_SIDE * CHECKER_SIDE; i++) {
    bool odd = (i % CHECKER_SIDE / CHECKER_SQUARE + i / CHECKER_SIDE / CHECKER_SQUARE) & 1;
    memcpy(&checker[i], odd ? black : magenta, 4);
  }
  // White under the zero alpha: a mesh that ignores alpha looks plain rather than black.
  const uint8_t white[4] = {255, 255, 255, 255}, clear[4] = {255, 255, 255, 0};
  uint32_t white_pixel, clear_pixel;
  memcpy(&white_pixel, white, 4);
  memcpy(&clear_pixel, clear, 4);
  a->white.texture = ast_image_make(a->gfx, "no picture", 1, &white_pixel);
  a->clear.texture = ast_image_make(a->gfx, "picture on its way", 1, &clear_pixel);
  a->missing.texture = ast_image_make(a->gfx, "missing picture", CHECKER_SIDE, checker);
  return a->white.texture.id && a->clear.texture.id && a->missing.texture.id;
}

// Whatever a caller already points at shows the placeholder, except the kind the entry really holds.
static void show_placeholders(spfx_assets *a, ast_entry *e) {
  ast_state state = e->state == AST_LOADING ? AST_LOADING : AST_FAILED;
  if (e->image && e->type != SPFX_BLOB_TEXTURE) {
    uint32_t version = e->image->version + 1;
    *e->image = state == AST_LOADING ? a->clear : a->missing;
    e->image->version = version;
  }
  if (e->mesh && e->type != SPFX_BLOB_MESH) {
    uint32_t version = e->mesh->version + 1;
    *e->mesh = a->no_mesh;
    e->mesh->version = version;
    e->mesh->state = state;
  }
  if (e->material && e->type != SPFX_BLOB_MATERIAL) {
    uint32_t version = e->material->version + 1;
    *e->material = a->plain;
    e->material->version = version;
    e->material->state = state;
  }
}

// ---- Entries ----

static void wait_for(spfx_assets *a, ast_entry *e) {
  if (e->waiting) return;
  e->waiting = true;
  BAS_PUSH(a->allocator, &a->waiting, e);
}

static ast_entry *find_entry(const spfx_assets *a, spfx_id id) {
  uint64_t found;
  return bas_map_get(&a->by_id, id.value, &found) ? (ast_entry *)(uintptr_t)found : NULL;
}

// The entry of an asset, which is asked for if this is the first time.
static ast_entry *need(spfx_assets *a, spfx_id id) {
  ast_entry *e = find_entry(a, id);
  if (e) return e;
  e = bas_arena_alloc_zero(&a->arena, sizeof(*e));
  e->id = id;
  e->next = a->first;
  a->first = e;
  bas_map_set(&a->by_id, id.value, (uint64_t)(uintptr_t)e);
  wait_for(a, e);
  return e;
}

// Frees what the entry holds. What callers point at is stale until it's filled in again.
static void release(spfx_assets *a, ast_entry *e) {
  if (e->type == SPFX_BLOB_TEXTURE && a->gfx && e->image->texture.id)
    gfx_texture_destroy(a->gfx, e->image->texture);
  if (e->type == SPFX_BLOB_MESH) {
    if (a->gfx && e->mesh->vertices.buffer.id) gfx_buffer_destroy(a->gfx, e->mesh->vertices.buffer);
    if (a->gfx && e->mesh->indices.buffer.id) gfx_buffer_destroy(a->gfx, e->mesh->indices.buffer);
    BAS_FREE_ARRAY(a->allocator, (ast_mesh_part *)(uintptr_t)e->mesh->parts, e->mesh->part_count);
  }
  spfx_prefab_destroy(e->scene);
  bas_free(a->allocator, e->payload, e->payload_size);
  bas_free(a->allocator, e->fresh, e->fresh_size);
  e->scene = NULL;
  e->payload = e->fresh = NULL;
  e->payload_size = e->fresh_size = 0;
  e->unreadable = e->renewed = false;
  e->type = SPFX_BLOB_NONE;
}

spfx_assets *ast_create(const ast_desc *desc) {
  spfx_allocator allocator = bas_allocator_or_default(desc->allocator);
  spfx_assets *a = BAS_NEW(allocator, spfx_assets);
  a->gfx = desc->gfx;
  a->source = desc->source;
  a->registry = desc->registry;
  a->allocator = allocator;
  a->diag = desc->diag;
  a->no_mesh = (ast_mesh){.state = AST_READY};
  a->plain =
      (ast_material){.color = {1, 1, 1, 1}, .emissive = {0, 0, 0, 1}, .roughness = 0.8f, .state = AST_READY};
  bas_arena_init(&a->arena, allocator, 0);
  bas_map_init(&a->by_id, allocator);
  if (make_images(a)) return a;
  bas_report(a->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "asset.no-placeholders",
                         .hint = "Close other programs that use the graphics card, and start again."},
             "The graphics card didn't take the first pictures.");
  ast_destroy(a);
  return NULL;
}

void ast_destroy(spfx_assets *a) {
  if (!a) return;
  for (ast_entry *e = a->first; e; e = e->next) {
    ast_job_cancel(a->gfx, &e->job);
    release(a, e);
    BAS_FREE_ARRAY(a->allocator, e->needs, e->need_count);
  }
  const ast_image *images[] = {&a->white, &a->clear, &a->missing};
  for (int i = 0; i < BAS_COUNT(images); i++)
    if (a->gfx && images[i]->texture.id) gfx_texture_destroy(a->gfx, images[i]->texture);
  BAS_ARRAY_FREE(a->allocator, &a->waiting);
  BAS_ARRAY_FREE(a->allocator, &a->changed);
  BAS_ARRAY_FREE(a->allocator, &a->stack);
  bas_map_free(&a->by_id);
  bas_arena_free(&a->arena);
  BAS_DELETE(a->allocator, a);
}

// ---- Taking in one asset ----

static void publish_image(spfx_assets *a, ast_entry *e) {
  if (!e->image) e->image = bas_arena_alloc_zero(&a->arena, sizeof(*e->image));
  *e->image = (ast_image){.texture = e->job.texture,
                          .width = e->job.image.width,
                          .height = e->job.image.height,
                          .flags = e->job.image.flags,
                          .version = e->image->version + 1,
                          .state = AST_READY};
}

static void publish_mesh(spfx_assets *a, ast_entry *e, spfx_bytes payload) {
  if (!e->mesh) e->mesh = bas_arena_alloc_zero(&a->arena, sizeof(*e->mesh));
  const spfx_mesh_payload *m = &e->job.mesh;
  *e->mesh = (ast_mesh){.vertices = {e->job.vertices, 0},
                        .indices = {e->job.indices, 0},
                        .wide = ast_mesh_wide(m),
                        .parts = ast_mesh_parts(payload, a->allocator),
                        .part_count = m->part_count,
                        .min = {m->min[0], m->min[1], m->min[2]},
                        .max = {m->max[0], m->max[1], m->max[2]},
                        .version = e->mesh->version + 1,
                        .state = AST_READY};
}

static void publish_material(spfx_assets *a, ast_entry *e, const ast_material *value) {
  if (!e->material) e->material = bas_arena_alloc_zero(&a->arena, sizeof(*e->material));
  uint32_t version = e->material->version + 1;
  *e->material = *value;
  e->material->version = version;
  e->material->state = AST_READY;
}

static void *copy_bytes(spfx_assets *a, spfx_bytes bytes) {
  if (!bytes.len) return NULL;
  return memcpy(bas_alloc(a->allocator, bytes.len), bytes.ptr, bytes.len);
}

static void take_needs(spfx_assets *a, ast_entry *e, const ast_blob *blob) {
  BAS_FREE_ARRAY(a->allocator, e->needs, e->need_count);
  e->needs = BAS_NEW_ARRAY(a->allocator, spfx_id, blob->need_count);
  e->need_count = blob->need_count;
  for (uint32_t i = 0; i < blob->need_count; i++) {
    e->needs[i] = ast_blob_need(blob, i);
    need(a, e->needs[i]);
  }
}

static void report_refused(spfx_assets *a, spfx_id asset, spfx_blob_type type) {
  bas_report(a->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "asset.upload",
                         .hint = "Close other programs that use the graphics card, or use smaller assets.",
                         .asset = asset},
             "The graphics card didn't take %s.", ast_type_name(type));
}

// Works on the version the source has now. The old one is only let go once the new one is complete.
static ast_step take_blob(spfx_assets *a, ast_entry *e, spfx_bytes bytes, uint64_t limit, uint64_t *spent) {
  // On a lost device nothing can be drawn, but the game goes on, so assets must still arrive.
  gfx_device *gfx = a->gfx && !gfx_lost(a->gfx) ? a->gfx : NULL;
  ast_blob blob;
  if (!ast_blob_read(e->id, bytes, a->diag, &blob)) return AST_BROKEN;
  if (e->job.type != blob.type) ast_job_cancel(a->gfx, &e->job);

  ast_material material = {0};
  *spent = blob.payload.len;
  if (blob.type == SPFX_BLOB_TEXTURE || blob.type == SPFX_BLOB_MESH) {
    uint64_t before = e->job.done;
    ast_step step = (blob.type == SPFX_BLOB_MESH ? ast_mesh_step : ast_image_step)(
        gfx, a->diag, e->id, blob.payload, limit, &e->job);
    *spent = e->job.done > before ? e->job.done - before : e->job.done;
    if (step == AST_REFUSED && gfx_lost(gfx)) return AST_WAIT;
    if (step == AST_REFUSED) report_refused(a, e->id, blob.type);
    if (step != AST_DONE) return step;
  } else if (blob.type == SPFX_BLOB_MATERIAL) {
    if (!ast_material_read(a->diag, e->id, blob.payload, &material)) return AST_BROKEN;
  }

  if (blob.type == SPFX_BLOB_SCENE && e->type == SPFX_BLOB_SCENE) {
    // Whether it's any good shows when it's read, so the one before it stays until then.
    bas_free(a->allocator, e->fresh, e->fresh_size);
    e->fresh = copy_bytes(a, blob.payload);
    e->fresh_size = blob.payload.len;
    e->renewed = true;
  } else {
    release(a, e);
    e->type = blob.type;
    if (blob.type == SPFX_BLOB_TEXTURE) {
      publish_image(a, e);
    } else if (blob.type == SPFX_BLOB_MESH) {
      publish_mesh(a, e, blob.payload);
    } else if (blob.type == SPFX_BLOB_MATERIAL) {
      publish_material(a, e, &material);
    } else {
      e->payload = copy_bytes(a, blob.payload);
      e->payload_size = blob.payload.len;
    }
  }
  e->state = AST_READY;
  e->complained = 0;
  e->job = (ast_job){0}; // What it made now belongs to the entry.
  show_placeholders(a, e);
  take_needs(a, e, &blob);
  return AST_DONE;
}

static ast_step ask_source(spfx_assets *a, ast_entry *e, uint64_t limit, uint64_t *spent) {
  const void *bytes = NULL;
  size_t size = 0;
  switch (a->source ? a->source->get(a->source->user, e->id, &bytes, &size) : SPFX_LOAD_UNKNOWN) {
  case SPFX_LOAD_READY: return take_blob(a, e, (spfx_bytes){bytes, size}, limit, spent);
  case SPFX_LOAD_PENDING: return AST_WAIT;
  case SPFX_LOAD_UNKNOWN:
    bas_report(a->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "asset.missing",
                           .hint = "Bring its file back, or choose another asset where it's used.",
                           .asset = e->id},
               "An asset is missing.");
    return AST_BROKEN;
  case SPFX_LOAD_FAILED: break;
  }
  bas_report(a->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "asset.failed",
                         .hint = "Fix the problem reported before this one.",
                         .asset = e->id},
             "An asset could not be loaded.");
  return AST_BROKEN;
}

// True if the entry came any further. Unless it's finished it goes to the back of the waiting list.
static bool take_in(spfx_assets *a, ast_entry *e, uint64_t limit, uint64_t *budget) {
  bool again = e->state != AST_LOADING;
  uint64_t spent = 0;
  ast_step step = e->asked == a->update ? AST_WAIT : ask_source(a, e, limit, &spent);
  if (step == AST_WAIT || step == AST_MORE) {
    BAS_PUSH(a->allocator, &a->waiting, e);
  } else {
    e->waiting = false;
    ast_job_cancel(a->gfx, &e->job);
  }
  if (step == AST_WAIT) {
    e->asked = a->update;
    return false;
  }
  spent = BAS_MAX(spent, LEAST_COST);
  *budget -= BAS_MIN(spent, *budget);
  if (step == AST_DONE && again && !e->changed) {
    e->changed = true;
    BAS_PUSH(a->allocator, &a->changed, e);
  }
  if ((step == AST_BROKEN || step == AST_REFUSED) && e->type == SPFX_BLOB_NONE) {
    e->state = AST_FAILED;
    show_placeholders(a, e);
  }
  return true;
}

void ast_update(spfx_assets *a, bool all) {
  a->update++;
  spfx_id id;
  while (a->source && a->source->changed(a->source->user, &id)) {
    ast_entry *e = find_entry(a, id);
    if (!e) continue;
    // Anything uploaded so far may belong to the old version.
    ast_job_cancel(a->gfx, &e->job);
    wait_for(a, e);
  }

  // Everyone has a turn before anyone has a second one, so a huge picture can't hold up the small ones.
  uint64_t budget = all ? UINT64_MAX : UPDATE_BYTES;
  bool further = true;
  while (further && budget) {
    further = false;
    int turn = 0, count = a->waiting.count;
    for (; turn < count && budget; turn++) {
      uint64_t limit = all ? UINT64_MAX : BAS_MIN(PIECE_BYTES, budget);
      if (take_in(a, a->waiting.items[turn], limit, &budget)) further = true;
    }
    a->waiting.count -= turn;
    if (turn)
      memmove(a->waiting.items, a->waiting.items + turn, sizeof(ast_entry *) * (size_t)a->waiting.count);
  }
}

// ---- Asking ----

// False, with one report per wrong use, if the asset turned out to be something else.
static bool holds(spfx_assets *a, ast_entry *e, spfx_blob_type type) {
  if (e->type == type) return true;
  if (e->type != SPFX_BLOB_NONE && !(e->complained & 1u << type)) {
    e->complained |= 1u << type;
    bas_report(a->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "asset.wrong-type",
                           .hint = "Choose an asset of the right kind.",
                           .asset = e->id},
               "An asset is used as %s, but it's %s.", ast_type_name(type), ast_type_name(e->type));
  }
  return false;
}

static void set_state(const ast_entry *e, bool held, ast_state *state) {
  if (state) *state = held ? AST_READY : e && e->state == AST_LOADING ? AST_LOADING : AST_FAILED;
}

const ast_image *ast_get_image(spfx_assets *a, spfx_id image) {
  if (!image.value) return &a->white;
  ast_entry *e = need(a, image);
  if (!e->image) {
    e->image = bas_arena_alloc_zero(&a->arena, sizeof(*e->image));
    show_placeholders(a, e);
  }
  holds(a, e, SPFX_BLOB_TEXTURE);
  return e->image;
}

const ast_mesh *ast_get_mesh(spfx_assets *a, spfx_id mesh) {
  if (!mesh.value) return &a->no_mesh;
  ast_entry *e = need(a, mesh);
  if (!e->mesh) {
    e->mesh = bas_arena_alloc_zero(&a->arena, sizeof(*e->mesh));
    show_placeholders(a, e);
  }
  holds(a, e, SPFX_BLOB_MESH);
  return e->mesh;
}

const ast_material *ast_get_material(spfx_assets *a, spfx_id material) {
  if (!material.value) return &a->plain;
  ast_entry *e = need(a, material);
  if (!e->material) {
    e->material = bas_arena_alloc_zero(&a->arena, sizeof(*e->material));
    show_placeholders(a, e);
  }
  holds(a, e, SPFX_BLOB_MATERIAL);
  return e->material;
}

static spfx_prefab *read_scene(spfx_assets *a, const ast_entry *e, const void *bytes, size_t size) {
  if (a->registry) return spfx_prefab_load(a->registry, (spfx_bytes){bytes, size}, a->diag);
  bas_report(a->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "asset.no-registry",
                         .hint = "Give ast_create the registry of the world.",
                         .asset = e->id},
             "A scene can't be read without the component types.");
  return NULL;
}

spfx_prefab *ast_get_scene(spfx_assets *a, spfx_id scene, ast_state *state) {
  ast_entry *e = scene.value ? need(a, scene) : NULL;
  bool held = e && holds(a, e, SPFX_BLOB_SCENE);
  if (held && e->renewed) {
    spfx_prefab *read = read_scene(a, e, e->fresh, e->fresh_size);
    if (read) {
      spfx_prefab_destroy(e->scene);
      bas_free(a->allocator, e->payload, e->payload_size);
      e->scene = read;
      e->payload = e->fresh;
      e->payload_size = e->fresh_size;
      e->unreadable = false;
    } else {
      bas_free(a->allocator, e->fresh, e->fresh_size);
    }
    e->fresh = NULL;
    e->fresh_size = 0;
    e->renewed = false;
  }
  if (held && !e->scene && !e->unreadable) {
    e->scene = read_scene(a, e, e->payload, e->payload_size);
    e->unreadable = !e->scene;
  }
  set_state(e, held && e->scene, state);
  return held ? e->scene : NULL;
}

void ast_forget_scenes(spfx_assets *a) {
  for (ast_entry *e = a->first; e; e = e->next) {
    spfx_prefab_destroy(e->scene);
    e->scene = NULL;
    e->unreadable = false;
  }
}

spfx_bytes ast_get_payload(spfx_assets *a, spfx_id asset, spfx_blob_type type, ast_state *state) {
  ast_entry *e = asset.value ? need(a, asset) : NULL;
  bool held = e && holds(a, e, type);
  set_state(e, held, state);
  return held ? (spfx_bytes){e->payload, e->payload_size} : (spfx_bytes){0};
}

// A walk over assets and what they need in turn, each once however they point at each other.
static void walk_begin(spfx_assets *a) {
  a->walk++;
  a->stack.count = 0;
}

static void walk_to(spfx_assets *a, spfx_id id) {
  if (!id.value) return;
  ast_entry *e = need(a, id);
  if (e->visited == a->walk) return;
  e->visited = a->walk;
  BAS_PUSH(a->allocator, &a->stack, e);
}

static const ast_entry *walk_next(spfx_assets *a) {
  if (!a->stack.count) return NULL;
  const ast_entry *e = a->stack.items[--a->stack.count];
  for (uint32_t i = 0; i < e->need_count; i++) walk_to(a, e->needs[i]);
  return e;
}

bool ast_preload(spfx_assets *a, const spfx_id *ids, size_t count) {
  walk_begin(a);
  for (size_t i = 0; i < count; i++) walk_to(a, ids[i]);
  bool arrived = true;
  for (const ast_entry *e; (e = walk_next(a));)
    if (e->state == AST_LOADING) arrived = false;
  return arrived;
}

size_t ast_list_needs(spfx_assets *a, spfx_id asset, spfx_blob_type type, spfx_id *out, size_t max) {
  walk_begin(a);
  walk_to(a, asset);
  size_t count = 0;
  for (const ast_entry *e; (e = walk_next(a));) {
    if (e->type != type || type == SPFX_BLOB_NONE) continue;
    if (count < max) out[count] = e->id;
    count++;
  }
  return count;
}

bool ast_next_change(spfx_assets *a, spfx_id *asset, spfx_blob_type *type) {
  if (a->changed_first == a->changed.count) return false;
  ast_entry *e = a->changed.items[a->changed_first++];
  if (a->changed_first == a->changed.count) a->changed_first = a->changed.count = 0;
  e->changed = false;
  *asset = e->id;
  *type = e->type;
  return true;
}

// ---- Finding ----

// The spelling a path in a project has: forward slashes, starting in the project's folder.
static void tidy_path(const char *path, char *out, size_t size) {
  while (*path == '/' || *path == '\\' || (path[0] == '.' && (path[1] == '/' || path[1] == '\\'))) path++;
  size_t n = 0;
  for (; path[n] && n + 1 < size; n++) out[n] = path[n] == '\\' ? '/' : path[n];
  out[n] = 0;
}

static bool known(spfx_assets *a, const char *path) {
  return *path && a->source->find(a->source->user, path).value;
}

spfx_id ast_find(spfx_assets *a, const char *path) {
  const char *asked = path ? path : "";
  spfx_id found = a->source && *asked ? a->source->find(a->source->user, asked) : (spfx_id){0};
  if (found.value) return found;

  char near[512], hint[640] = "Check the spelling, including capital letters.";
  if (a->source && *asked != '@') {
    tidy_path(asked, near, sizeof(near));
    bool named = known(a, near);
    if (!named) {
      for (char *c = near; *c; c++)
        if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
      named = known(a, near);
    }
    if (named) snprintf(hint, sizeof(hint), "Did you mean \"%s\"?", near);
  }
  bas_report(a->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "asset.not-found", .hint = hint},
             "There's no asset called \"%s\".", asked);
  return (spfx_id){0};
}
