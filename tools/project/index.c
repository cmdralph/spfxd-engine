// What the project's files were called and held when it was last open: a list in the user folder. It tells a
// copy from its original and finds a picture that was renamed without its sidecar while nobody was looking.
// Without it only the better guess is lost, so nothing here ever fails with a message.
#include "project/project.h"

#define MAGIC       "SPFXIDX1"
#define MAGIC_SIZE  8
#define INDEX_HEAD  (MAGIC_SIZE + 8 + 4)
#define ENTRY_HEAD  (2 + 8 + 8 + PRJ_CONTENT_HASH) // Then the path.
#define INDEX_LIMIT ((size_t)256 << 20)

// ---- Bytes ----

static void put(uint8_t **at, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) *(*at)++ = (uint8_t)(value >> (8 * i));
}

static uint64_t get(const uint8_t **at, int bytes) {
  uint64_t value = 0;
  for (int i = 0; i < bytes; i++) value |= (uint64_t)*(*at)++ << (8 * i);
  return value;
}

void prj_index_encode(spfx_allocator a, const prj_index *index, tls_os_data *out) {
  size_t size = INDEX_HEAD + sizeof(tls_sha256);
  for (int i = 0; i < index->items.count; i++) size += ENTRY_HEAD + strlen(index->items.items[i].path);
  uint8_t *at = bas_alloc(a, size + 1);
  *out = (tls_os_data){at, size};
  memcpy(at, MAGIC, MAGIC_SIZE);
  at += MAGIC_SIZE;
  put(&at, index->project.value, 8);
  put(&at, (uint64_t)index->items.count, 4);
  static const prj_content unknown = {0};
  for (int i = 0; i < index->items.count; i++) {
    const prj_index_entry *entry = &index->items.items[i];
    const prj_content *content = entry->content.known ? &entry->content : &unknown;
    size_t len = strlen(entry->path);
    put(&at, len, 2);
    put(&at, entry->id.value, 8);
    put(&at, content->size, 8);
    memcpy(at, content->hash, PRJ_CONTENT_HASH);
    memcpy(at + PRJ_CONTENT_HASH, entry->path, len);
    at += PRJ_CONTENT_HASH + len;
  }
  tls_sha256 sum = tls_sha256_of(out->bytes, size - sizeof(sum));
  memcpy(at, sum.bytes, sizeof(sum.bytes));
  out->bytes[size] = 0;
}

static bool read_entries(spfx_allocator a, const uint8_t *at, const uint8_t *end, uint64_t count,
                         prj_index *out) {
  static const uint8_t none[PRJ_CONTENT_HASH] = {0};
  if (count > (size_t)(end - at) / ENTRY_HEAD) return false;
  for (uint64_t i = 0; i < count; i++) {
    if ((size_t)(end - at) < ENTRY_HEAD) return false;
    size_t len = (size_t)get(&at, 2);
    prj_index_entry entry = {.id = {get(&at, 8)}};
    entry.content.size = get(&at, 8);
    memcpy(entry.content.hash, at, PRJ_CONTENT_HASH);
    at += PRJ_CONTENT_HASH;
    entry.content.known = memcmp(entry.content.hash, none, sizeof(none)) != 0;
    if (!entry.id.value || (!entry.content.known && entry.content.size)) return false;
    char normal[TLS_PATH_MAX + 1];
    if (len > (size_t)(end - at)) return false;
    if (tls_path_normalise((spfx_str){(const char *)at, len}, normal) || strlen(normal) != len ||
        memcmp(normal, at, len) != 0 || prj_ignored(normal))
      return false;
    // They are written in this order, so each path is there once.
    if (i && strcmp(out->items.items[i - 1].path, normal) >= 0) return false;
    at += len;
    entry.path = memcpy(bas_alloc(a, len + 1), normal, len + 1);
    BAS_PUSH(a, &out->items, entry);
  }
  return at == end;
}

bool prj_index_decode(spfx_allocator a, const void *data, size_t size, prj_index *out) {
  *out = (prj_index){0};
  if (size < INDEX_HEAD + sizeof(tls_sha256) || memcmp(data, MAGIC, MAGIC_SIZE) != 0) return false;
  const uint8_t *at = (const uint8_t *)data + MAGIC_SIZE;
  const uint8_t *end = (const uint8_t *)data + size - sizeof(tls_sha256);
  tls_sha256 sum = tls_sha256_of(data, size - sizeof(sum));
  if (memcmp(sum.bytes, end, sizeof(sum.bytes)) != 0) return false;
  out->project.value = get(&at, 8);
  uint64_t count = get(&at, 4);
  if (read_entries(a, at, end, count, out)) return true;
  prj_index_free(a, out);
  return false;
}

void prj_index_free(spfx_allocator a, prj_index *index) {
  for (int i = 0; i < index->items.count; i++)
    bas_free(a, index->items.items[i].path, strlen(index->items.items[i].path) + 1);
  BAS_ARRAY_FREE(a, &index->items);
  *index = (prj_index){0};
}

// ---- The file ----

void prj_index_load(spfx_project *project) {
  char name[PRJ_USER_NAME];
  tls_os_data data;
  if (!prj_user_file(project, "index", ".index", name) ||
      project->os.read_file(project->os.user, project->user_dir, name, INDEX_LIMIT, project->allocator,
                            &data) != TLS_OS_OK)
    return;
  if (prj_index_decode(project->allocator, data.bytes, data.size, &project->index)) {
    if (project->index.project.value == project->id.value)
      project->index_hash = tls_sha256_of(data.bytes, data.size);
    else
      prj_index_free(project->allocator, &project->index);
  }
  tls_os_data_free(project->allocator, &data);
}

// Only written IDs: any other follows from the path. A copy still carries its original's.
static bool belongs(const spfx_project *project, const prj_file *file) {
  return file->problem == PRJ_FINE && (file->id_written || file->id_wanted) && !prj_is_copy(file) &&
         (!prj_file_missing(file) || file->sidecar.there) && prj_file_at(project, file->path) == file;
}

void prj_index_write(spfx_project *project) {
  char name[PRJ_USER_NAME];
  if (project->read_only || !prj_user_file(project, "index", ".index", name)) return;
  prj_index index = {.project = project->id};
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (!belongs(project, file)) continue;
    BAS_PUSH(project->allocator, &index.items,
             (prj_index_entry){.path = file->path, .id = file->id, .content = file->content});
  }
  tls_os_data data;
  prj_index_encode(project->allocator, &index, &data);
  BAS_ARRAY_FREE(project->allocator, &index.items); // The paths belong to the files.
  tls_sha256 hash = tls_sha256_of(data.bytes, data.size);
  const tls_os *os = &project->os;
  if (memcmp(&hash, &project->index_hash, sizeof(hash)) != 0 &&
      os->make_folders(os->user, project->user_dir, "index") == TLS_OS_OK &&
      tls_os_replace(os, project->user_dir, name, data.bytes, data.size) == TLS_OS_OK)
    project->index_hash = hash;
  tls_os_data_free(project->allocator, &data);
}

// ---- Asking ----

const prj_index_entry *prj_index_at(const prj_index *index, const char *path) {
  int low = 0, high = index->items.count;
  while (low < high) {
    int middle = low + (high - low) / 2, order = strcmp(index->items.items[middle].path, path);
    if (!order) return &index->items.items[middle];
    if (order < 0)
      low = middle + 1;
    else
      high = middle;
  }
  return NULL;
}
