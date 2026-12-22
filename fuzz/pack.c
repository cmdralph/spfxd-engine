// The pack beside a game. Whatever opens must serve every asset and every name it lists from inside itself.
#include "assets/pack.h"
#include "base/base.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void count_report(void *user, const spfx_diag *diag) {
  if (!diag->code || !diag->message || !diag->message[0]) __builtin_trap();
  ++*(int *)user;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int reports = 0;
  const spfx_asset_source *pack = ast_pack_open_bytes((spfx_bytes){data, size}, (spfx_allocator){0},
                                                      (spfx_diag_sink){count_report, &reports});
  if ((pack != NULL) != (reports == 0)) __builtin_trap();
  if (!pack) return 0;

  spfx_pack_header head;
  memcpy(&head, data, sizeof(head));
  const uint8_t *entries = data + sizeof(head), *paths = entries + head.entry_count * sizeof(spfx_pack_entry);
  for (uint32_t i = 0; i < head.entry_count; i++) {
    spfx_pack_entry entry;
    memcpy(&entry, entries + i * sizeof(entry), sizeof(entry));
    const void *blob = NULL;
    size_t bytes = 0;
    if (pack->get(pack->user, entry.asset, &blob, &bytes) != SPFX_LOAD_READY) __builtin_trap();
    if ((const uint8_t *)blob < data || bytes > size || (size_t)((const uint8_t *)blob - data) > size - bytes)
      __builtin_trap();
  }
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  for (uint32_t i = 0; i < head.path_count; i++) {
    spfx_pack_path path;
    memcpy(&path, paths + i * sizeof(path), sizeof(path));
    char *name = bas_alloc_zero(heap, (size_t)path.length + 1);
    memcpy(name, data + path.offset, path.length);
    // A name that starts like an id is read as one.
    if (name[0] != '@' && pack->find(pack->user, name).value != path.asset.value) __builtin_trap();
    bas_free(heap, name, (size_t)path.length + 1);
  }
  ast_pack_close(pack);
  return 0;
}
