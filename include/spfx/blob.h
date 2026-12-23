// Cooked assets, the only form the runtime loads. Part of libspfx (the assets module owns it);
// includes nothing from tools. All integers are little-endian. Every byte is hostile input: the reader checks
// each size and offset and rejects what it does not understand.
#ifndef SPFX_BLOB_H
#define SPFX_BLOB_H

#include <spfx/base.h> // spfx_id

#ifdef __cplusplus
extern "C" {
#endif

#define SPFX_BLOB_MAGIC   0x42465053u // "SPFB"
#define SPFX_BLOB_VERSION 1
#define SPFX_PACK_MAGIC   0x50465053u // "SPFP"
#define SPFX_PACK_VERSION 1

typedef enum spfx_blob_type {
  SPFX_BLOB_NONE = 0,
  SPFX_BLOB_SCENE, // scenes and prefabs; payload owned by the world module
  SPFX_BLOB_TEXTURE,
  SPFX_BLOB_MESH,
  SPFX_BLOB_MATERIAL,
  SPFX_BLOB_SHADER,
  SPFX_BLOB_SCRIPT, // scripts and compiled sheets
  SPFX_BLOB_SETTINGS
} spfx_blob_type;

// 32 bytes. Then dep_count uint64 asset IDs to load with this one, zero bytes up to a multiple of 16, then
// the payload. Payloads hold offsets from their own start, never pointers.
typedef struct spfx_blob_header {
  uint32_t magic;
  uint16_t version;
  uint16_t type; // spfx_blob_type
  spfx_id asset;
  uint64_t layout; // identifies the payload layout; a runtime with another one refuses the blob
  uint32_t payload_size;
  uint32_t dep_count;
} spfx_blob_header;

// A pack: this header, entry_count entries sorted by asset, path_count path records sorted by path, the
// path bytes, then the blobs, each at a multiple of 16.
typedef struct spfx_pack_header {
  uint32_t magic;
  uint16_t version;
  uint16_t reserved; // zero
  uint32_t entry_count;
  uint32_t path_count;
  spfx_id start_scene;
} spfx_pack_header;

typedef struct spfx_pack_entry {
  spfx_id asset;
  uint64_t offset, size;
} spfx_pack_entry;
// The project's settings, an SPFX_BLOB_SETTINGS blob, are always there and are found as "project.toml".
typedef struct spfx_pack_path {
  spfx_id asset;
  uint32_t offset, length; // of the text, counted from the start of the file; not NUL-terminated
} spfx_pack_path;

typedef enum spfx_load_state {
  SPFX_LOAD_UNKNOWN = 0, // no such asset
  SPFX_LOAD_PENDING,     // asked for; `changed` will name it
  SPFX_LOAD_READY,
  SPFX_LOAD_FAILED
} spfx_load_state;

// Where blobs come from: a project in development, a pack after export. Both give identical bytes.
typedef struct spfx_asset_source {
  void *user;
  // On READY, blob and size are set and stay valid until the next call to get or changed. A source that
  // answers FAILED has reported why, naming the file: nothing else says it. UNKNOWN is reported by the
  // engine.
  spfx_load_state (*get)(void *user, spfx_id asset, const void **blob, size_t *size);
  // The asset at a project path, or "@id" which survives renames; zero if none.
  spfx_id (*find)(void *user, const char *path);
  // Names the next asset that became ready or changed; false when there is none.
  bool (*changed)(void *user, spfx_id *asset);
} spfx_asset_source;

#ifdef __cplusplus
}
#endif
#endif
