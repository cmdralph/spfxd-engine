// Small pictures and models built in memory, a record of what a model cook asks for and sends, and the asset
// loader that the runtime uses, to read the payloads back.
#ifndef TEST_IMPORTERS_SUPPORT_H
#define TEST_IMPORTERS_SUPPORT_H

#include "assets/assets.h"
#include "import/import.h"
#include "test.h"

#include <stdlib.h>

typedef struct bytes {
  uint8_t *ptr; // Freed with free().
  size_t size;
} bytes;

// A PNG of RGBA8 pixels, stored without compression.
bytes png_make(uint32_t width, uint32_t height, const uint8_t *rgba);
// A .glb of this JSON and, unless size is 0, this binary chunk.
bytes glb_make(const char *json, const void *bin, size_t size);

typedef struct reports {
  int count, errors;
  char codes[1024];
  char message[512]; // The last one.
} reports;
spfx_diag_sink report_sink(reports *r);
bool reported(const reports *r, const char *code);

#define RECORD_MAX 64

typedef struct emitted {
  char part[64]; // Empty for the asset itself.
  spfx_blob_type type;
  uint64_t layout;
  bytes payload;
  spfx_id needs[8];
  int need_count;
} emitted;

typedef struct record {
  emitted items[RECORD_MAX];
  int count;
  spfx_id pending[8]; // Needs not yet given to a payload.
  int pending_count;
  // Files the cook may read, and the assets it may find.
  struct {
    const char *path;
    const void *data;
    size_t size;
  } files[8];
  int file_count;
  struct {
    const char *path;
    uint64_t id;
  } assets[8];
  int asset_count;
  char asked[512]; // Every path read, each followed by a space.
  reports reports;
  imp_model_io io;
} record;

#define MODEL_ASSET ((spfx_id){0x1234567890u})

record *record_new(void);
void record_free(record *r);
void record_file(record *r, const char *path, const void *data, size_t size);
bool record_cook(record *r, bytes file, const char *path, float scale);
// The payload of a part (NULL: the asset itself), or NULL if it was not sent.
const emitted *record_part(const record *r, const char *part);

// Loads every recorded payload the way a game would. Asset IDs are MODEL_ASSET and its parts.
typedef struct loaded {
  spfx_assets *assets;
  spfx_asset_source source;
  const record *record;
  uint8_t *lent;
  reports reports;
} loaded;
loaded *loaded_new(const record *r);
void loaded_free(loaded *l);
spfx_id part_id(const char *part);

#endif
