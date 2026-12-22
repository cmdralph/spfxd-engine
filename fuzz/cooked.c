// Feeds arbitrary bytes to the scene loader. A refusal must be explained. What loads must be placed whole,
// and cooking it, loading that and cooking again must give the same bytes.
#include "world/cooked_fixture.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void count_report(void *user, const spfx_diag *diag) {
  if (diag->code && diag->message && diag->message[0]) ++*(int *)user;
}

// Loads a file, places it in a world of its own and cooks that. Empty if the file was refused.
static spfx_bytes pass(const uint8_t *data, size_t size, int *reports) {
  spfx_diag_sink sink = {count_report, reports};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, sink);
  fixture_declare(registry);
  *reports = 0;
  spfx_bytes cooked = {0};
  spfx_prefab *prefab = spfx_prefab_load(registry, (spfx_bytes){data, size}, sink);
  if (prefab) {
    spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = sink});
    spfx_asset_use first;
    size_t assets = spfx_prefab_assets(prefab, NULL, 0);
    if (assets && (spfx_prefab_assets(prefab, &first, 1) != assets || !first.id.value)) __builtin_trap();
    int before = *reports;
    spfx_entity root = spfx_instantiate(w, prefab, NULL);
    cooked = spfx_cook(w, (spfx_entity){0}, (spfx_id){1}, (spfx_allocator){0});
    // Loading has made every value good, so placing and cooking have nothing to complain about.
    if (!cooked.ptr || *reports != before) __builtin_trap();
    if (root.id && !spfx_instantiate(w, prefab, &(spfx_spawn_desc){.name = "again"}).id) __builtin_trap();
    spfx_prefab_destroy(prefab);
    spfx_world_destroy(w);
  } else if (!*reports) {
    __builtin_trap();
  }
  spfx_registry_destroy(registry);
  return cooked;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int reports;
  spfx_bytes once = pass(data, size, &reports);
  if (!once.ptr) return 0;
  spfx_bytes twice = pass(once.ptr, once.len, &reports);
  if (reports || twice.len != once.len || memcmp(once.ptr, twice.ptr, once.len) != 0) __builtin_trap();
  spfx_cooked_free((spfx_allocator){0}, once);
  spfx_cooked_free((spfx_allocator){0}, twice);
  return 0;
}
