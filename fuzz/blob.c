// One cooked asset of any type, straight from a hostile pack, through the cache to what the renderer reads.
#include "assets/assets.h"

#include <spfx/world.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

typedef struct served {
  const uint8_t *data;
  size_t size;
  spfx_id id;
  bool announce;
} served;

static spfx_load_state get(void *user, spfx_id asset, const void **blob, size_t *size) {
  const served *s = user;
  if (asset.value != s->id.value) return SPFX_LOAD_UNKNOWN;
  *blob = s->data;
  *size = s->size;
  return SPFX_LOAD_READY;
}

static spfx_id find(void *user, const char *path) {
  (void)path;
  return ((const served *)user)->id;
}

static bool changed(void *user, spfx_id *asset) {
  served *s = user;
  bool announce = s->announce;
  s->announce = false;
  *asset = s->id;
  return announce;
}

static void count_report(void *user, const spfx_diag *diag) {
  if (!diag->code || !diag->message || !diag->message[0]) __builtin_trap();
  ++*(int *)user;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  served s = {.data = data, .size = size, .id = {1}};
  // Asked for by the blob's own id, so that a damaged one still gets past that check.
  if (size >= sizeof(spfx_blob_header)) memcpy(&s.id, data + offsetof(spfx_blob_header, asset), sizeof(s.id));
  if (!s.id.value) s.id.value = 1;
  int reports = 0;
  spfx_diag_sink sink = {count_report, &reports};
  spfx_asset_source source = {&s, get, find, changed};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, sink);
  spfx_assets *assets = ast_create(&(ast_desc){.source = &source, .registry = registry, .diag = sink});

  const ast_mesh *mesh = ast_get_mesh(assets, s.id);
  const ast_image *image = ast_get_image(assets, s.id);
  for (int round = 0; round < 2; round++) { // The second time it replaces itself.
    ast_update(assets, true);
    if (!ast_preload(assets, &s.id, 1)) __builtin_trap(); // Everything has arrived or failed.
    if (!image->width || !image->height) __builtin_trap();
    for (uint32_t i = 0; i < mesh->part_count; i++)
      if (!mesh->parts[i].index_count) __builtin_trap();
    ast_state state;
    spfx_bytes payload = ast_get_payload(assets, s.id, SPFX_BLOB_SCRIPT, &state);
    volatile uint8_t seen = 0;
    for (size_t i = 0; i < payload.len; i++) seen ^= ((const uint8_t *)payload.ptr)[i];
    // A scene is only read when asked for.
    if (ast_get_scene(assets, s.id, &state) ? state != AST_READY : state != AST_FAILED) __builtin_trap();
    s.announce = true;
  }
  ast_get_mesh(assets, s.id);
  ast_get_image(assets, s.id);
  if (image->state != AST_READY && mesh->state != AST_READY && !reports) __builtin_trap();
  ast_destroy(assets);
  spfx_registry_destroy(registry);
  return 0;
}
