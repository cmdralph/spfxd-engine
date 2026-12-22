#include "support.h"

#include <spfx/blob.h>

static void put(bytes *out, const void *data, size_t size) {
  out->ptr = realloc(out->ptr, out->size + size + 1);
  if (size) memcpy(out->ptr + out->size, data, size);
  out->size += size;
}

static void put_u32_big(bytes *out, uint32_t value) {
  uint8_t b[4] = {(uint8_t)(value >> 24), (uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value};
  put(out, b, 4);
}

static void put_u32(bytes *out, uint32_t value) {
  uint8_t b[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};
  put(out, b, 4);
}

// ---- PNG ----

static uint32_t crc32_of(const uint8_t *data, size_t size) {
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < size; i++) {
    crc ^= data[i];
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

static void chunk(bytes *out, const char *type, const bytes *data) {
  put_u32_big(out, (uint32_t)data->size);
  size_t from = out->size;
  put(out, type, 4);
  put(out, data->ptr, data->size);
  put_u32_big(out, crc32_of(out->ptr + from, out->size - from));
}

bytes png_make(uint32_t width, uint32_t height, const uint8_t *rgba) {
  bytes raw = {0}, header = {0}, zlib = {0}, end = {0}, out = {0};
  for (uint32_t y = 0; y < height; y++) {
    put(&raw, "", 1); // No filter.
    put(&raw, rgba + (size_t)y * width * 4, (size_t)width * 4);
  }
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < raw.size; i++) {
    a = (a + raw.ptr[i]) % 65521;
    b = (b + a) % 65521;
  }
  put(&zlib, "\x78\x01", 2);
  size_t at = 0;
  do {
    size_t n = raw.size - at > 65535 ? 65535 : raw.size - at;
    uint8_t block[5] = {at + n == raw.size, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)~n, (uint8_t)(~n >> 8)};
    put(&zlib, block, 5);
    put(&zlib, raw.ptr + at, n);
    at += n;
  } while (at < raw.size);
  put_u32_big(&zlib, b << 16 | a);
  put_u32_big(&header, width);
  put_u32_big(&header, height);
  put(&header, "\x08\x06\x00\x00\x00", 5);
  put(&out, "\x89PNG\r\n\x1a\n", 8);
  chunk(&out, "IHDR", &header);
  chunk(&out, "IDAT", &zlib);
  chunk(&out, "IEND", &end);
  free(raw.ptr);
  free(header.ptr);
  free(zlib.ptr);
  return out;
}

// ---- GLB ----

bytes glb_make(const char *json, const void *bin, size_t size) {
  size_t text = strlen(json), text_pad = (4 - text % 4) % 4, bin_pad = (4 - size % 4) % 4;
  bytes out = {0};
  put_u32(&out, 0x46546C67);
  put_u32(&out, 2);
  put_u32(&out, (uint32_t)(12 + 8 + text + text_pad + (size ? 8 + size + bin_pad : 0)));
  put_u32(&out, (uint32_t)(text + text_pad));
  put_u32(&out, 0x4E4F534A);
  put(&out, json, text);
  put(&out, "   ", text_pad);
  if (!size) return out;
  put_u32(&out, (uint32_t)(size + bin_pad));
  put_u32(&out, 0x004E4942);
  put(&out, bin, size);
  put(&out, "\0\0\0", bin_pad);
  return out;
}

// ---- Reports ----

static void collect(void *user, const spfx_diag *diag) {
  reports *r = user;
  r->count++;
  r->errors += diag->severity == SPFX_ERROR;
  size_t used = strlen(r->codes);
  snprintf(r->codes + used, sizeof(r->codes) - used, "%s ", diag->code);
  snprintf(r->message, sizeof(r->message), "%s", diag->message);
}

spfx_diag_sink report_sink(reports *r) {
  return (spfx_diag_sink){collect, r};
}

bool reported(const reports *r, const char *code) {
  return strstr(r->codes, code) != NULL;
}

// ---- The record ----

static const void *record_read(void *user, const char *path, size_t *size) {
  record *r = user;
  size_t used = strlen(r->asked);
  snprintf(r->asked + used, sizeof(r->asked) - used, "%s ", path);
  for (int i = 0; i < r->file_count; i++) {
    if (strcmp(r->files[i].path, path)) continue;
    *size = r->files[i].size;
    return r->files[i].data;
  }
  return NULL;
}

static spfx_id record_find(void *user, const char *path) {
  const record *r = user;
  for (int i = 0; i < r->asset_count; i++)
    if (!strcmp(r->assets[i].path, path)) return (spfx_id){r->assets[i].id};
  return (spfx_id){0};
}

static void record_needs(void *user, spfx_id asset) {
  record *r = user;
  if (r->pending_count < 8) r->pending[r->pending_count++] = asset;
}

static bool record_emit(void *user, const char *part, spfx_blob_type type, uint64_t layout,
                        spfx_bytes payload) {
  record *r = user;
  if (r->count == RECORD_MAX) return false;
  emitted *e = &r->items[r->count++];
  snprintf(e->part, sizeof(e->part), "%s", part ? part : "");
  e->type = type;
  e->layout = layout;
  put(&e->payload, payload.ptr, payload.len);
  memcpy(e->needs, r->pending, sizeof(e->needs));
  e->need_count = r->pending_count;
  r->pending_count = 0;
  return true;
}

record *record_new(void) {
  record *r = calloc(1, sizeof(*r));
  r->io = (imp_model_io){.user = r,
                         .read = record_read,
                         .find = record_find,
                         .needs = record_needs,
                         .emit = record_emit,
                         .diag = report_sink(&r->reports)};
  return r;
}

void record_free(record *r) {
  for (int i = 0; i < r->count; i++) free(r->items[i].payload.ptr);
  free(r);
}

void record_file(record *r, const char *path, const void *data, size_t size) {
  r->files[r->file_count].path = path;
  r->files[r->file_count].data = data;
  r->files[r->file_count++].size = size;
}

bool record_cook(record *r, bytes file, const char *path, float scale) {
  return imp_model_cook((spfx_bytes){file.ptr, file.size}, path, MODEL_ASSET, scale, &r->io);
}

const emitted *record_part(const record *r, const char *part) {
  for (int i = 0; i < r->count; i++)
    if (!strcmp(r->items[i].part, part ? part : "")) return &r->items[i];
  return NULL;
}

// ---- Loading ----

spfx_id part_id(const char *part) {
  return imp_part_id(MODEL_ASSET, part);
}

static spfx_load_state loaded_get(void *user, spfx_id asset, const void **out, size_t *size) {
  loaded *l = user;
  free(l->lent);
  l->lent = NULL;
  for (int i = 0; i < l->record->count; i++) {
    const emitted *e = &l->record->items[i];
    spfx_id id = e->part[0] ? part_id(e->part) : MODEL_ASSET;
    if (id.value != asset.value) continue;
    size_t start = sizeof(spfx_blob_header) + (size_t)e->need_count * sizeof(spfx_id);
    start = (start + 15) / 16 * 16;
    spfx_blob_header head = {.magic = SPFX_BLOB_MAGIC,
                             .version = SPFX_BLOB_VERSION,
                             .type = (uint16_t)e->type,
                             .asset = id,
                             .layout = e->layout,
                             .payload_size = (uint32_t)e->payload.size,
                             .dep_count = (uint32_t)e->need_count};
    l->lent = calloc(1, start + e->payload.size);
    memcpy(l->lent, &head, sizeof(head));
    memcpy(l->lent + sizeof(head), e->needs, (size_t)e->need_count * sizeof(spfx_id));
    memcpy(l->lent + start, e->payload.ptr, e->payload.size);
    *out = l->lent;
    *size = start + e->payload.size;
    return SPFX_LOAD_READY;
  }
  return SPFX_LOAD_UNKNOWN;
}

static spfx_id loaded_find(void *user, const char *path) {
  (void)user;
  (void)path;
  return (spfx_id){0};
}

static bool loaded_changed(void *user, spfx_id *asset) {
  (void)user;
  (void)asset;
  return false;
}

loaded *loaded_new(const record *r) {
  loaded *l = calloc(1, sizeof(*l));
  l->record = r;
  l->source = (spfx_asset_source){l, loaded_get, loaded_find, loaded_changed};
  l->assets = ast_create(&(ast_desc){.source = &l->source, .diag = report_sink(&l->reports)});
  return l;
}

void loaded_free(loaded *l) {
  ast_destroy(l->assets);
  free(l->lent);
  free(l);
}
