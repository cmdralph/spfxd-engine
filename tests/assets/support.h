// Hand-built blobs, and a source that delays, fails, changes and forgets on command.
#ifndef TEST_ASSETS_SUPPORT_H
#define TEST_ASSETS_SUPPORT_H

#include "assets/assets.h"
#include "test.h"

#include <stdlib.h>

// ---- Memory and reports ----

typedef struct heap {
  long long bytes; // Outstanding.
  int calls;
} heap;
spfx_allocator heap_allocator(heap *h);

typedef struct reports {
  int count;
  char code[64], message[256], hint[256];
  spfx_id asset;
} reports;
spfx_diag_sink report_sink(reports *r);

// ---- Blobs, freed with free() ----

typedef struct blob {
  uint8_t *bytes;
  size_t size;
} blob;

blob make_blob(spfx_blob_type type, uint64_t id, const uint64_t *needs, uint32_t need_count,
               const void *payload, size_t size);

// The payloads alone. A picture's pixels follow from its seed; a mesh is a strip of triangles.
blob image_payload(uint32_t width, uint32_t height, uint32_t flags, uint32_t seed);
blob mesh_payload(uint32_t vertex_count, uint32_t part_count);
spfx_material_payload plain_material(uint64_t image);

// Whole blobs.
blob image_blob(uint64_t id, uint32_t width, uint32_t height, uint32_t seed);
blob mesh_blob(uint64_t id, uint32_t vertex_count);
blob material_blob(uint64_t id, uint64_t image);

// ---- The source ----

#define FAKE_MAX 2048

typedef struct fake_item {
  uint64_t id;
  spfx_load_state state;
  blob data; // Owned.
  const char *path;
} fake_item;

typedef struct fake {
  spfx_asset_source source;
  fake_item items[FAKE_MAX];
  int count;
  uint64_t changes[FAKE_MAX * 2];
  int change_count, change_next;
  uint8_t *lent; // The last answer: gone at the next call, so that asan sees a use after that.
  int gets;
} fake;

fake *fake_create(void);
void fake_destroy(fake *f);
// Adds or replaces, taking over the blob. Doesn't announce it.
void fake_put(fake *f, uint64_t id, spfx_load_state state, blob data);
void fake_announce(fake *f, uint64_t id);

// ---- Shorthand ----

static inline spfx_id ID(uint64_t value) {
  return (spfx_id){value};
}

#endif
