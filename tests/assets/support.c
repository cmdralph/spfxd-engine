#include "support.h"

#include <spfx/script_blob.h>

static void *heap_fn(void *user, void *ptr, size_t old_size, size_t new_size) {
  heap *h = user;
  h->bytes += (long long)new_size - (long long)old_size;
  h->calls++;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  return realloc(ptr, new_size);
}

spfx_allocator heap_allocator(heap *h) {
  return (spfx_allocator){heap_fn, h};
}

static void take_report(void *user, const spfx_diag *diag) {
  reports *r = user;
  if (!strcmp(diag->code, "gfx.software-driver")) return; // Tells about the computer, not about the test.
  r->count++;
  snprintf(r->code, sizeof(r->code), "%s", diag->code);
  snprintf(r->message, sizeof(r->message), "%s", diag->message);
  snprintf(r->hint, sizeof(r->hint), "%s", diag->hint ? diag->hint : "");
  r->asset = diag->asset;
}

spfx_diag_sink report_sink(reports *r) {
  return (spfx_diag_sink){take_report, r};
}

static uint64_t layout_for(spfx_blob_type type) {
  switch (type) {
  case SPFX_BLOB_SCENE: return SPFX_SCENE_LAYOUT;
  case SPFX_BLOB_TEXTURE: return SPFX_TEXTURE_LAYOUT;
  case SPFX_BLOB_MESH: return SPFX_MESH_LAYOUT;
  case SPFX_BLOB_MATERIAL: return SPFX_MATERIAL_LAYOUT;
  case SPFX_BLOB_SCRIPT: return SPFX_SCRIPT_LAYOUT;
  case SPFX_BLOB_SETTINGS: return SPFX_SETTINGS_LAYOUT;
  case SPFX_BLOB_SHADER:
  case SPFX_BLOB_NONE: break;
  }
  return 0;
}

blob make_blob(spfx_blob_type type, uint64_t id, const uint64_t *needs, uint32_t need_count,
               const void *payload, size_t size) {
  spfx_blob_header head = {.magic = SPFX_BLOB_MAGIC,
                           .version = SPFX_BLOB_VERSION,
                           .type = (uint16_t)type,
                           .asset = {id},
                           .layout = layout_for(type),
                           .payload_size = (uint32_t)size,
                           .dep_count = need_count};
  size_t start = (sizeof(head) + need_count * sizeof(uint64_t) + 15) / 16 * 16;
  blob b = {calloc(1, start + size), start + size};
  memcpy(b.bytes, &head, sizeof(head));
  if (need_count) memcpy(b.bytes + sizeof(head), needs, need_count * sizeof(uint64_t));
  if (size) memcpy(b.bytes + start, payload, size);
  return b;
}

blob image_payload(uint32_t width, uint32_t height, uint32_t flags, uint32_t seed) {
  spfx_texture_payload head = {.width = width, .height = height, .flags = flags};
  size_t pixels = (size_t)width * height * 4;
  blob b = {malloc(sizeof(head) + pixels), sizeof(head) + pixels};
  memcpy(b.bytes, &head, sizeof(head));
  for (size_t i = 0; i < pixels; i++) b.bytes[sizeof(head) + i] = (uint8_t)(i * 7 + i / 256 * 13 + seed);
  return b;
}

blob mesh_payload(uint32_t vertex_count, uint32_t part_count) {
  uint32_t triangles = vertex_count - 2;
  bool wide = vertex_count > 65536;
  spfx_mesh_payload head = {.vertex_count = vertex_count,
                            .index_count = triangles * 3,
                            .part_count = part_count,
                            .parts_offset = sizeof(head),
                            .min = {0, 0, 0},
                            .max = {(float)vertex_count, 1, 0}};
  head.vertices_offset = head.parts_offset + part_count * (uint32_t)sizeof(spfx_mesh_part);
  head.indices_offset = head.vertices_offset + vertex_count * (uint32_t)sizeof(spfx_mesh_vertex);
  size_t size = head.indices_offset + (size_t)head.index_count * (wide ? 4 : 2);
  blob b = {calloc(1, size), size};
  memcpy(b.bytes, &head, sizeof(head));
  for (uint32_t i = 0; i < part_count; i++) {
    uint32_t from = triangles * i / part_count, to = triangles * (i + 1) / part_count;
    spfx_mesh_part part = {from * 3, (to - from) * 3, {i + 900}};
    memcpy(b.bytes + head.parts_offset + i * sizeof(part), &part, sizeof(part));
  }
  for (uint32_t i = 0; i < vertex_count; i++) {
    spfx_mesh_vertex v = {.position = {(float)i, (float)(i & 1), 0}, .normal = {0, 0, 127, 0}};
    memcpy(b.bytes + head.vertices_offset + i * sizeof(v), &v, sizeof(v));
  }
  for (uint32_t i = 0; i < head.index_count; i++) {
    uint32_t index = i / 3 + i % 3;
    uint16_t narrow = (uint16_t)index;
    if (wide)
      memcpy(b.bytes + head.indices_offset + i * 4, &index, 4);
    else
      memcpy(b.bytes + head.indices_offset + i * 2, &narrow, 2);
  }
  return b;
}

spfx_material_payload plain_material(uint64_t image) {
  return (spfx_material_payload){.image = {image},
                                 .color = {0.5f, 0.25f, 1, 1},
                                 .emissive = {4, 0, 0, 1},
                                 .roughness = 0.5f,
                                 .metallic = 1};
}

static blob wrap(spfx_blob_type type, uint64_t id, blob payload) {
  blob b = make_blob(type, id, NULL, 0, payload.bytes, payload.size);
  free(payload.bytes);
  return b;
}

blob image_blob(uint64_t id, uint32_t width, uint32_t height, uint32_t seed) {
  return wrap(SPFX_BLOB_TEXTURE, id, image_payload(width, height, 0, seed));
}

blob mesh_blob(uint64_t id, uint32_t vertex_count) {
  return wrap(SPFX_BLOB_MESH, id, mesh_payload(vertex_count, 1));
}

blob material_blob(uint64_t id, uint64_t image) {
  spfx_material_payload payload = plain_material(image);
  return make_blob(SPFX_BLOB_MATERIAL, id, &image, image != 0, &payload, sizeof(payload));
}

// ---- The source ----

static void forget(fake *f) {
  free(f->lent);
  f->lent = NULL;
}

static spfx_load_state fake_get(void *user, spfx_id asset, const void **bytes, size_t *size) {
  fake *f = user;
  forget(f);
  f->gets++;
  for (int i = 0; i < f->count; i++) {
    const fake_item *item = &f->items[i];
    if (item->id != asset.value) continue;
    if (item->state == SPFX_LOAD_READY) {
      f->lent = malloc(item->data.size ? item->data.size : 1);
      if (item->data.size) memcpy(f->lent, item->data.bytes, item->data.size);
      *bytes = f->lent;
      *size = item->data.size;
    }
    return item->state;
  }
  return SPFX_LOAD_UNKNOWN;
}

static spfx_id fake_find(void *user, const char *path) {
  const fake *f = user;
  for (int i = 0; i < f->count; i++)
    if (f->items[i].path && !strcmp(f->items[i].path, path)) return ID(f->items[i].id);
  return ID(0);
}

static bool fake_changed(void *user, spfx_id *asset) {
  fake *f = user;
  forget(f);
  if (f->change_next == f->change_count) {
    f->change_next = f->change_count = 0;
    return false;
  }
  *asset = ID(f->changes[f->change_next++]);
  return true;
}

fake *fake_create(void) {
  fake *f = calloc(1, sizeof(*f));
  f->source = (spfx_asset_source){f, fake_get, fake_find, fake_changed};
  return f;
}

void fake_destroy(fake *f) {
  forget(f);
  for (int i = 0; i < f->count; i++) free(f->items[i].data.bytes);
  free(f);
}

void fake_put(fake *f, uint64_t id, spfx_load_state state, blob data) {
  int i = 0;
  while (i < f->count && f->items[i].id != id) i++;
  if (i == f->count) f->count++;
  free(f->items[i].data.bytes);
  f->items[i] = (fake_item){id, state, data, f->items[i].path};
}

void fake_announce(fake *f, uint64_t id) {
  f->changes[f->change_count++] = id;
}
