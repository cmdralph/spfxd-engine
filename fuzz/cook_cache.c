// What the cache of cooked results holds, behind its hash. The first byte says which of the two kinds of file
// the rest is. Whatever is accepted must be written and read again unchanged, as whole blobs under the right
// IDs.
#include "import/cook.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void questions(const uint8_t *data, size_t size) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  cok_questions list;
  if (!cok_questions_decode(data, size, &list)) return;
  tls_os_data again;
  cok_questions_encode(&list, &again);
  if (again.size != size || memcmp(again.bytes, data, size) != 0) __builtin_trap();
  tls_os_data_free(heap, &again);
  cok_questions_free(&list);
}

static cok_result *read_result(const uint8_t *data, size_t size, bool *ok) {
  cok_result *result = BAS_NEW(bas_allocator_or_default((spfx_allocator){0}), cok_result);
  *ok = cok_result_decode(data, size, (spfx_id){42}, result);
  return result;
}

static void results(const uint8_t *data, size_t size) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  bool ok;
  cok_result *result = read_result(data, size, &ok);
  if (ok) {
    for (int i = 0; i < result->outputs.count; i++) {
      const cok_output *output = &result->outputs.items[i];
      spfx_blob_header head;
      memcpy(&head, output->blob, sizeof(head));
      spfx_id id = output->part[0] ? spfx_id_derive_name((spfx_id){42}, output->part) : (spfx_id){42};
      if (head.asset.value != id.value || output->id.value != id.value) __builtin_trap();
      if (sizeof(head) + (uint64_t)head.dep_count * 8 + head.payload_size > output->size) __builtin_trap();
    }
    tls_os_data once, twice;
    cok_result_encode(result, &once);
    cok_result *second = read_result(once.bytes, once.size, &ok);
    if (!ok) __builtin_trap();
    cok_result_encode(second, &twice);
    if (once.size != twice.size || memcmp(once.bytes, twice.bytes, once.size) != 0) __builtin_trap();
    tls_os_data_free(heap, &once);
    tls_os_data_free(heap, &twice);
    cok_result_free(second);
  }
  cok_result_free(result);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (!size) return 0;
  if (data[0] & 1)
    questions(data + 1, size - 1);
  else
    results(data + 1, size - 1);
  return 0;
}
