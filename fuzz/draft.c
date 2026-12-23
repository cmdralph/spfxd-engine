// The list of unsaved edits kept across a close. Whatever is accepted names only usable paths and is exactly
// what writing it would give.
#include "project/project.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void left_out(void *user, const prj_draft_item *item, const char *why) {
  (void)user;
  (void)item;
  (void)why;
  __builtin_trap(); // What was read can be written.
}

static void decode(const uint8_t *data, size_t size) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  prj_draft draft;
  if (!prj_draft_decode(heap, data, size, &draft)) return;
  for (int i = 0; i < draft.items.count; i++) {
    char normal[TLS_PATH_MAX + 1];
    const char *path = draft.items.items[i].path;
    if (tls_path_normalise(bas_str(path), normal) || strcmp(path, normal) != 0) __builtin_trap();
  }
  tls_os_data again;
  prj_draft_encode(heap, &draft, &again, left_out, NULL);
  if (again.size != size || memcmp(again.bytes, data, size) != 0) __builtin_trap();
  tls_os_data_free(heap, &again);
  prj_draft_free(heap, &draft);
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
  decode(copy, body + sizeof(tls_sha256));
  bas_free(heap, copy, body + sizeof(tls_sha256));
  return 0;
}
