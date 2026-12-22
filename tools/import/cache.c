// The cache of cooked results, in the user folder and shared by all projects and programs.
//
// A file is written under a name of its own and then renamed, so a reader sees a whole file or none. What is
// read is checked against its hash all the same: disks fail, and people clean up folders.
#include "import/cook.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#define FILE_MAGIC  "SPFXCCH1"
#define FILE_HEAD   (8 + 32 + 32) // Magic, key, hash of the rest.
#define TEMP_FOLDER COK_CACHE_FOLDER "/tmp"
#define DAY_NS      ((int64_t)86400 * 1000000000)
#define MAX_COUNT   100000 // Questions, outputs or notes in one file.
#define MAX_TEXT    (1u << 20)

static spfx_allocator heap_of(void) {
  return bas_allocator_or_default((spfx_allocator){0});
}

// ---- Bytes ----

typedef struct writer {
  uint8_t *bytes;
  size_t size, capacity;
} writer;

static void put(writer *w, const void *data, size_t size) {
  if (w->capacity - w->size < size) {
    size_t grown = BAS_MAX(w->capacity * 2, w->size + size + 256);
    w->bytes = bas_realloc(heap_of(), w->bytes, w->capacity, grown);
    w->capacity = grown;
  }
  if (size) memcpy(w->bytes + w->size, data, size);
  w->size += size;
}

static void put_number(writer *w, uint64_t value, int bytes) {
  uint8_t data[8];
  for (int i = 0; i < bytes; i++) data[i] = (uint8_t)(value >> (8 * i));
  put(w, data, (size_t)bytes);
}

// NULL and "" are different.
static void put_text(writer *w, const char *text) {
  size_t len = text ? strlen(text) : 0;
  put_number(w, text ? len + 1 : 0, 4);
  put(w, text, len);
}

static void finish(writer *w, tls_os_data *out) {
  put_number(w, 0, 1);
  w->bytes = bas_realloc(heap_of(), w->bytes, w->capacity, w->size);
  *out = (tls_os_data){w->bytes, w->size - 1};
}

typedef struct reader {
  const uint8_t *at, *end;
  bool ok;
} reader;

static uint64_t get_number(reader *r, int bytes) {
  if (!r->ok || r->end - r->at < bytes) {
    r->ok = false;
    return 0;
  }
  uint64_t value = 0;
  for (int i = 0; i < bytes; i++) value |= (uint64_t)*r->at++ << (8 * i);
  return value;
}

static void free_text(char *text) {
  if (text) bas_free(heap_of(), text, strlen(text) + 1);
}

static char *get_text(reader *r) {
  uint64_t len = get_number(r, 4);
  if (!r->ok || !len) return NULL;
  len--;
  if (len > MAX_TEXT || len > (uint64_t)(r->end - r->at) || (len && memchr(r->at, 0, (size_t)len))) {
    r->ok = false;
    return NULL;
  }
  char *text = bas_alloc(heap_of(), (size_t)len + 1);
  memcpy(text, r->at, (size_t)len);
  text[len] = 0;
  r->at += len;
  return text;
}

// ---- Questions ----

void cok_questions_encode(const cok_questions *questions, tls_os_data *out) {
  writer w = {0};
  put_number(&w, (uint64_t)questions->count, 4);
  for (int i = 0; i < questions->count; i++) {
    put_number(&w, (uint64_t)questions->items[i].kind, 1);
    put_text(&w, questions->items[i].text);
  }
  finish(&w, out);
}

bool cok_questions_decode(const void *data, size_t size, cok_questions *out) {
  *out = (cok_questions){0};
  reader r = {data, (const uint8_t *)data + size, true};
  uint64_t count = get_number(&r, 4);
  if (count > MAX_COUNT) r.ok = false;
  for (uint64_t i = 0; r.ok && i < count; i++) {
    cok_question question = {.kind = (cok_ask_kind)get_number(&r, 1)};
    question.text = get_text(&r);
    bool texted = question.kind == COK_ASK_READ || question.kind == COK_ASK_FIND;
    if (question.kind < COK_ASK_READ || question.kind > COK_ASK_ASSET || texted != (question.text != NULL))
      r.ok = false;
    BAS_PUSH(heap_of(), out, question);
  }
  if (r.ok && r.at == r.end) return true;
  cok_questions_free(out);
  return false;
}

void cok_questions_free(cok_questions *questions) {
  for (int i = 0; i < questions->count; i++) free_text(questions->items[i].text);
  BAS_ARRAY_FREE(heap_of(), questions);
}

// ---- Results ----

void cok_result_free(cok_result *result) {
  if (!result) return;
  spfx_allocator a = heap_of();
  for (int i = 0; i < result->outputs.count; i++)
    bas_free(a, result->outputs.items[i].blob, result->outputs.items[i].size);
  for (int i = 0; i < result->notes.count; i++) {
    free_text(result->notes.items[i].code);
    free_text(result->notes.items[i].message);
    free_text(result->notes.items[i].hint);
  }
  for (int i = 0; i < result->dependencies.count; i++) free_text(result->dependencies.items[i].text);
  BAS_ARRAY_FREE(a, &result->outputs);
  BAS_ARRAY_FREE(a, &result->notes);
  BAS_ARRAY_FREE(a, &result->dependencies);
  BAS_DELETE(a, result);
}

void cok_result_encode(const cok_result *result, tls_os_data *out) {
  writer w = {0};
  put_number(&w, (uint64_t)result->outputs.count, 4);
  put_number(&w, (uint64_t)result->notes.count, 4);
  for (int i = 0; i < result->notes.count; i++) {
    const cok_note *note = &result->notes.items[i];
    put_number(&w, (uint64_t)note->severity, 1);
    put_text(&w, note->code);
    put_text(&w, note->message);
    put_text(&w, note->hint);
    put_number(&w, note->object.value, 8);
    put_number(&w, (uint32_t)note->line, 4);
    put_number(&w, (uint32_t)note->column, 4);
  }
  for (int i = 0; i < result->outputs.count; i++) {
    const cok_output *output = &result->outputs.items[i];
    // The same content under another ID is the same result.
    spfx_blob_header head;
    memcpy(&head, output->blob, sizeof(head));
    head.asset = (spfx_id){0};
    put_text(&w, output->part);
    put_number(&w, output->size, 8);
    put(&w, &head, sizeof(head));
    put(&w, output->blob + sizeof(head), output->size - sizeof(head));
  }
  finish(&w, out);
}

static bool valid_blob(const uint8_t *blob, uint64_t size) {
  spfx_blob_header head;
  if (size < sizeof(head)) return false;
  memcpy(&head, blob, sizeof(head));
  if (head.magic != SPFX_BLOB_MAGIC || head.version != SPFX_BLOB_VERSION || !head.type) return false;
  uint64_t start = (sizeof(head) + (uint64_t)head.dep_count * 8 + 15) & ~(uint64_t)15;
  return start + head.payload_size == size;
}

static void get_note(reader *r, cok_result *out) {
  cok_note note = {0};
  uint64_t severity = get_number(r, 1);
  note.code = get_text(r);
  note.message = get_text(r);
  note.hint = get_text(r);
  note.object.value = get_number(r, 8);
  uint64_t line = get_number(r, 4), column = get_number(r, 4);
  // A result with errors is never stored.
  if (!note.message || (severity != SPFX_WARNING && severity != SPFX_NOTE) || line > INT32_MAX ||
      column > INT32_MAX) {
    r->ok = false;
  } else {
    note.severity = (spfx_severity)severity;
    note.line = (int)line;
    note.column = (int)column;
  }
  BAS_PUSH(heap_of(), &out->notes, note);
}

static void get_output(reader *r, spfx_id asset, cok_result *out) {
  char *part = get_text(r);
  uint64_t size = get_number(r, 8);
  bool ok =
      r->ok && part && cok_part_valid(part) && size <= (uint64_t)(r->end - r->at) && valid_blob(r->at, size);
  for (int i = 0; ok && i < out->outputs.count; i++) ok = strcmp(out->outputs.items[i].part, part) != 0;
  if (ok) {
    cok_output output = {.id = part[0] ? spfx_id_derive_name(asset, part) : asset, .size = (size_t)size};
    SDL_strlcpy(output.part, part, sizeof(output.part));
    output.blob = bas_alloc(heap_of(), output.size);
    memcpy(output.blob, r->at, output.size);
    r->at += size;
    spfx_blob_header head;
    memcpy(&head, output.blob, sizeof(head));
    head.asset = output.id;
    memcpy(output.blob, &head, sizeof(head));
    output.type = (spfx_blob_type)head.type;
    BAS_PUSH(heap_of(), &out->outputs, output);
  }
  r->ok = ok;
  free_text(part);
}

bool cok_result_decode(const void *data, size_t size, spfx_id asset, cok_result *out) {
  reader r = {data, (const uint8_t *)data + size, true};
  uint64_t outputs = get_number(&r, 4), notes = get_number(&r, 4);
  if (!outputs || outputs > MAX_COUNT || notes > MAX_COUNT) r.ok = false;
  for (uint64_t i = 0; r.ok && i < notes; i++) get_note(&r, out);
  for (uint64_t i = 0; r.ok && i < outputs; i++) get_output(&r, asset, out);
  return r.ok && r.at == r.end;
}

// ---- Files ----

static void file_path(const tls_sha256 *key, const char *ending, char out[128]) {
  static const char digits[] = "0123456789abcdef";
  char name[65] = "";
  for (int i = 0; i < 32; i++) {
    name[i * 2] = digits[key->bytes[i] >> 4];
    name[i * 2 + 1] = digits[key->bytes[i] & 15];
  }
  // Not all in one folder: some systems are slow with very large ones.
  SDL_snprintf(out, 128, COK_CACHE_FOLDER "/%.2s/%s%s", name, name, ending);
}

bool cok_cache_load(const tls_os *os, const char *user_dir, const tls_sha256 *key, const char *ending,
                    tls_os_data *out) {
  *out = (tls_os_data){0};
  char path[128];
  file_path(key, ending, path);
  tls_os_data data;
  if (os->read_file(os->user, user_dir, path, SIZE_MAX / 8, heap_of(), &data) != TLS_OS_OK) return false;
  bool ok =
      data.size >= FILE_HEAD && !memcmp(data.bytes, FILE_MAGIC, 8) && !memcmp(data.bytes + 8, key->bytes, 32);
  if (ok) {
    tls_sha256 hash = tls_sha256_of(data.bytes + FILE_HEAD, data.size - FILE_HEAD);
    ok = !memcmp(data.bytes + 40, hash.bytes, 32);
  }
  if (!ok) {
    tls_os_data_free(heap_of(), &data);
    return false;
  }
  size_t size = data.size - FILE_HEAD;
  memmove(data.bytes, data.bytes + FILE_HEAD, size + 1);
  *out = (tls_os_data){bas_realloc(heap_of(), data.bytes, data.size + 1, size + 1), size};
  return true;
}

// Failing is no error: the next run cooks again.
void cok_cache_store(const tls_os *os, const char *user_dir, const tls_sha256 *key, const char *ending,
                     const tls_os_data *data) {
  uint64_t random;
  char path[128], temporary[64], folder[128];
  file_path(key, ending, path);
  SDL_strlcpy(folder, path, sizeof(folder));
  *strrchr(folder, '/') = 0;
  if (os->random_u64(os->user, &random) != TLS_OS_OK ||
      os->make_folders(os->user, user_dir, TEMP_FOLDER) != TLS_OS_OK ||
      os->make_folders(os->user, user_dir, folder) != TLS_OS_OK)
    return;
  SDL_snprintf(temporary, sizeof(temporary), TEMP_FOLDER "/%016llx", (unsigned long long)random);
  writer w = {0};
  tls_sha256 hash = tls_sha256_of(data->bytes, data->size);
  put(&w, FILE_MAGIC, 8);
  put(&w, key->bytes, 32);
  put(&w, hash.bytes, 32);
  put(&w, data->bytes, data->size);
  bool written = os->write_file(os->user, user_dir, temporary, w.bytes, w.size) == TLS_OS_OK;
  tls_os_status status = written ? os->rename_file(os->user, user_dir, temporary, path) : TLS_OS_FAILED;
  // What is there can be made again, so nothing in the cache is worth keeping because it is read-only. A
  // damaged one would otherwise be cooked again in every session.
  if (status == TLS_OS_DENIED && os->remove_path(os->user, user_dir, path) == TLS_OS_OK)
    status = os->rename_file(os->user, user_dir, temporary, path);
  if (status != TLS_OS_OK) os->remove_path(os->user, user_dir, temporary);
  bas_free(heap_of(), w.bytes, w.capacity);
}

static int by_age(const void *a, const void *b) {
  int64_t x = (*(const tls_os_entry *const *)a)->info.modified_ns;
  int64_t y = (*(const tls_os_entry *const *)b)->info.modified_ns;
  return (x > y) - (x < y);
}

void cok_cache_trim(const tls_os *os, const char *user_dir, uint64_t limit) {
  spfx_allocator a = heap_of();
  tls_os_list list;
  tls_os_list_desc desc = {.max_count = 4000000};
  if (os->list(os->user, user_dir, COK_CACHE_FOLDER, &desc, a, &list) != TLS_OS_OK) return;
  BAS_ARRAY(const tls_os_entry *) files = {0};
  uint64_t total = 0;
  SDL_Time now = 0;
  SDL_GetCurrentTime(&now);
  for (int i = 0; i < list.count; i++) {
    const tls_os_entry *entry = &list.items[i];
    if (!entry->usable || entry->info.kind != TLS_KIND_FILE) continue;
    if (!strncmp(entry->path, TEMP_FOLDER "/", sizeof(TEMP_FOLDER))) {
      // One that is being written is younger.
      if (entry->info.modified_ns < now - DAY_NS) os->remove_path(os->user, user_dir, entry->path);
      continue;
    }
    total += entry->info.size;
    BAS_PUSH(a, &files, entry);
  }
  if (total > limit) {
    qsort(files.items, (size_t)files.count, sizeof(files.items[0]), by_age);
    for (int i = 0; i < files.count && total > limit / 4 * 3; i++) {
      os->remove_path(os->user, user_dir, files.items[i]->path);
      total -= files.items[i]->info.size;
    }
  }
  BAS_ARRAY_FREE(a, &files);
  tls_os_list_free(&list);
}
