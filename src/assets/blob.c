#include "assets/internal.h"

#include <spfx/script_blob.h>
#include <stdio.h>

// An asset that needs more others than this is damaged, not big.
#define MAX_NEEDS 65536u

SPFX_STATIC_ASSERT(sizeof(spfx_blob_header) == 32, "spfx_blob_header layout");

const char *ast_type_name(spfx_blob_type type) {
  switch (type) {
  case SPFX_BLOB_SCENE: return "a scene";
  case SPFX_BLOB_TEXTURE: return "a picture";
  case SPFX_BLOB_MESH: return "a mesh";
  case SPFX_BLOB_MATERIAL: return "a material";
  case SPFX_BLOB_SHADER: return "a shader";
  case SPFX_BLOB_SCRIPT: return "a script";
  case SPFX_BLOB_SETTINGS: return "the project's settings";
  case SPFX_BLOB_NONE: break;
  }
  return "nothing";
}

bool ast_damaged(spfx_diag_sink diag, spfx_id asset, const char *format, ...) {
  char what[256];
  va_list args;
  va_start(args, format);
  vsnprintf(what, sizeof(what), format, args);
  va_end(args);
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "asset.damaged",
                         .hint = "Import or export it again.",
                         .asset = asset},
             "An asset is damaged: %s.", what);
  return false;
}

// Zero for shaders, whose containers carry a version of their own.
static uint64_t layout_of(spfx_blob_type type) {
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

static bool other_version(spfx_diag_sink diag, spfx_id asset) {
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "asset.version",
                         .hint = "Import or export the project again with this version.",
                         .asset = asset},
             "An asset was made by another version of the engine.");
  return false;
}

bool ast_blob_read(spfx_id asset, spfx_bytes bytes, spfx_diag_sink diag, ast_blob *out) {
  *out = (ast_blob){0};
  spfx_blob_header h;
  if (!bytes.ptr || bytes.len < sizeof(h)) return ast_damaged(diag, asset, "it's cut short");
  memcpy(&h, bytes.ptr, sizeof(h));
  if (h.magic != SPFX_BLOB_MAGIC) return ast_damaged(diag, asset, "it isn't a cooked asset");
  if (h.version != SPFX_BLOB_VERSION) return other_version(diag, asset);
  if (h.type == SPFX_BLOB_NONE || h.type > SPFX_BLOB_SETTINGS)
    return ast_damaged(diag, asset, "its type %u is unknown", h.type);
  spfx_blob_type type = (spfx_blob_type)h.type;
  if (layout_of(type) && h.layout != layout_of(type)) return other_version(diag, asset);
  if (h.asset.value != asset.value) return ast_damaged(diag, asset, "it holds a different asset");
  if (h.dep_count > MAX_NEEDS) return ast_damaged(diag, asset, "it needs %u other assets", h.dep_count);

  size_t needs_end = sizeof(h) + (size_t)h.dep_count * sizeof(spfx_id);
  size_t start = (needs_end + 15) & ~(size_t)15;
  if (bytes.len < start || bytes.len - start != h.payload_size)
    return ast_damaged(diag, asset, "it has %zu bytes, which isn't what it says", bytes.len);
  const uint8_t *at = bytes.ptr;
  for (size_t i = needs_end; i < start; i++)
    if (at[i]) return ast_damaged(diag, asset, "its header isn't clean");

  *out = (ast_blob){.type = type,
                    .need_count = h.dep_count,
                    .needs = at + sizeof(h),
                    .payload = {at + start, h.payload_size}};
  for (uint32_t i = 0; i < h.dep_count; i++)
    if (!ast_blob_need(out, i).value) return ast_damaged(diag, asset, "it needs an asset without an id");
  return true;
}

spfx_id ast_blob_need(const ast_blob *blob, uint32_t index) {
  spfx_id id;
  memcpy(&id, blob->needs + (size_t)index * sizeof(id), sizeof(id));
  return id;
}
