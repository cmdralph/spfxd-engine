// The list of unsaved edits kept across a close, in its two older forms and in the one written now. Whatever
// is accepted names only usable paths, says nothing but plain text, and is exactly what writing it would
// give.
#include "project/project.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void left_out(void *user, const prj_draft_item *item, const char *why) {
  (void)user;
  (void)item;
  (void)why;
  __builtin_trap(); // What was read can be written.
}

static void check_text(const char *text) {
  for (const char *c = text; *c; c++)
    if ((unsigned char)*c < 0x20 || *c == 0x7f) __builtin_trap();
  if (!bas_utf8_valid(bas_str(text))) __builtin_trap();
}

static void check_path(const char *path) {
  char normal[TLS_PATH_MAX + 1];
  if (tls_path_normalise(bas_str(path), normal) || strcmp(path, normal) != 0) __builtin_trap();
}

static void check(const prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++) check_path(draft->items.items[i].path);
  for (int i = 0; i < draft->notes.count; i++) {
    const prj_draft_note *note = &draft->notes.items[i];
    if (*note->path) check_path(note->path);
    if (!*note->what) __builtin_trap();
    check_text(note->what);
    check_text(note->hint);
  }
  if (draft->root) check_text(draft->root);
  if (draft->contains.count > 128) __builtin_trap();
}

static void decode(const uint8_t *data, size_t size) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  prj_draft draft, second;
  if (!prj_draft_decode(heap, data, size, &draft)) return;
  check(&draft);
  tls_os_data once, twice;
  prj_draft_encode(heap, &draft, &once, left_out, NULL);
  bool old = memcmp(data, "SPFXDRF3", 8) != 0; // Written in the form of now.
  if (!old && (once.size != size || memcmp(once.bytes, data, size) != 0)) __builtin_trap();
  if (!prj_draft_decode(heap, once.bytes, once.size, &second)) __builtin_trap();
  if (second.items.count != draft.items.count || second.notes.count != draft.notes.count ||
      second.contains.count != draft.contains.count)
    __builtin_trap();
  prj_draft_encode(heap, &second, &twice, left_out, NULL);
  if (once.size != twice.size || memcmp(once.bytes, twice.bytes, once.size) != 0) __builtin_trap();
  tls_os_data_free(heap, &once);
  tls_os_data_free(heap, &twice);
  prj_draft_free(heap, &draft);
  prj_draft_free(heap, &second);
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
