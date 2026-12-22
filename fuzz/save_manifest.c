// The list of a save that was cut off. Whatever is accepted names only files inside the project and is
// exactly what writing it would give.
#include "project/project.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void decode(const uint8_t *data, size_t size) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  prj_manifest manifest;
  if (!prj_manifest_decode(heap, data, size, &manifest)) return;
  for (int i = 0; i < manifest.items.count; i++) {
    char normal[TLS_PATH_MAX + 1];
    const char *path = manifest.items.items[i].path;
    if (tls_path_normalise(bas_str(path), normal) || strcmp(path, normal) != 0) __builtin_trap();
  }
  tls_os_data again;
  prj_manifest_encode(heap, &manifest, &again);
  if (again.size != size || memcmp(again.bytes, data, size) != 0) __builtin_trap();
  tls_os_data_free(heap, &again);
  prj_manifest_free(heap, &manifest);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  decode(data, size);
  // With the right sum at its end, or nothing damaged would get past that.
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  size_t body = size > sizeof(tls_sha256) ? size - sizeof(tls_sha256) : 0;
  uint8_t *copy = bas_alloc(heap, body + sizeof(tls_sha256));
  if (body) memcpy(copy, data, body);
  tls_sha256 sum = tls_sha256_of(copy, body);
  memcpy(copy + body, sum.bytes, sizeof(sum.bytes));
  decode(copy, body + sizeof(sum));
  bas_free(heap, copy, body + sizeof(tls_sha256));
  return 0;
}
