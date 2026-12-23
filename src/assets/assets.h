// Cooked assets by id, on the graphics card and ready to draw. Asks a source for them when they're first
// needed, shows placeholders until they arrive, and swaps in new versions while the game runs.
//
// Never fails for the caller: a missing or damaged asset is reported once and stays a placeholder.
#ifndef AST_ASSETS_H
#define AST_ASSETS_H

#include <spfx/asset_format.h>
#include <spfx/blob.h>
#include <spfx/cooked.h>

#include "base/base.h"
#include "gfx/gfx.h"

typedef struct spfx_assets spfx_assets;

typedef struct ast_desc {
  gfx_device *gfx;                 // NULL: sizes and values are known, but nothing is uploaded.
  const spfx_asset_source *source; // NULL: every asset is missing.
  const spfx_registry *registry;   // For scenes.
  spfx_allocator allocator;
  spfx_diag_sink diag;
} ast_desc;

// Placeholders: an image is clear while loading and a magenta checkerboard once it failed. A mesh has no
// parts. A material is a plain white one.
typedef enum ast_state {
  AST_LOADING = 0, // Asked for. What's shown is the placeholder.
  AST_READY,
  AST_FAILED // Reported. The placeholder stays until the asset changes.
} ast_state;

typedef struct ast_image {
  gfx_texture texture;    // A 2D array.
  uint32_t page;          // Its layer.
  uint32_t x, y;          // Where the picture sits in the layer, in texels.
  uint32_t width, height; // Never 0.
  uint32_t flags;         // SPFX_TEXTURE_*
  uint32_t version;       // Goes up when the picture changes.
  ast_state state;
} ast_image;

typedef struct ast_mesh_part {
  uint32_t first_index, index_count;
  spfx_id material;
} ast_mesh_part;

typedef struct ast_mesh {
  gfx_slice vertices, indices;
  bool wide; // 32-bit indices.
  const ast_mesh_part *parts;
  uint32_t part_count;
  spfx_vec3 min, max;
  uint32_t version;
  ast_state state;
} ast_mesh;

typedef struct ast_material {
  spfx_id image;
  spfx_color color, emissive;
  float roughness, metallic;
  uint32_t flags; // SPFX_MATERIAL_*
  uint32_t version;
  ast_state state;
} ast_material;

// NULL only if the placeholders can't be made, which is reported.
spfx_assets *ast_create(const ast_desc *desc);
void ast_destroy(spfx_assets *assets); // NULL is ignored.

// Takes in what finished loading or changed since the last call. Call once per frame, inside a gfx frame and
// outside any pass. Uploads at most a few megabytes per call, so a big picture never stalls a frame, unless
// `all` is set. The source's `get` is called again for each piece of a big asset, so it must be cheap once an
// asset is ready. A new version that is damaged or gone is reported, and the last good one stays.
void ast_update(spfx_assets *assets, bool all);

// What to draw for an id. Asks for it if this is the first time, and never returns NULL. Zero is the default:
// a white picture, no mesh, a plain material. Pointers stay valid until the assets are destroyed, and their
// contents change only in ast_update.
const ast_image *ast_get_image(spfx_assets *assets, spfx_id image);
const ast_mesh *ast_get_mesh(spfx_assets *assets, spfx_id mesh);
const ast_material *ast_get_material(spfx_assets *assets, spfx_id material);

// Asks for assets before they are needed, with everything they need in turn. True once all of them have
// arrived or failed, in the version that the source has by now: a scene started right after an edit would
// otherwise be the one from before it.
bool ast_preload(spfx_assets *assets, const spfx_id *ids, size_t count);

// The assets of one type that have arrived among `asset` and everything it needs in turn, each once, in no
// particular order. Writes up to max and returns how many there are. Complete once ast_preload said true.
// With SPFX_BLOB_NONE, those that couldn't be loaded, whose type nobody knows.
size_t ast_list_needs(spfx_assets *assets, spfx_id asset, spfx_blob_type type, spfx_id *out, size_t max);

// A cooked scene, or NULL while it's loading or if it failed; `state` may be NULL. It's read here rather than
// when it arrives, because the types of its scripts must be known by then: load the scripts it needs first. A
// damaged new version is reported and leaves the last good one. The pointer is valid until the first call
// after the scene changed, or until ast_forget_scenes.
spfx_prefab *ast_get_scene(spfx_assets *assets, spfx_id scene, ast_state *state);
// Destroys every scene read so far, so that the next ast_get_scene reads it again. For when script types
// changed.
void ast_forget_scenes(spfx_assets *assets);

// The payload of a script or of the settings, which other modules read themselves. Empty while it's loading
// or if it failed. Valid until the next ast_update.
spfx_bytes ast_get_payload(spfx_assets *assets, spfx_id asset, spfx_blob_type type, ast_state *state);

// Names assets that arrived again after a change, oldest first. False when there are none.
// An asset that failed before and has now arrived counts too. A scene counts before it's read.
bool ast_next_change(spfx_assets *assets, spfx_id *asset, spfx_blob_type *type);

// The source's answer for a path or "@id"; zero, with a diagnostic naming near matches if it can, if none.
spfx_id ast_find(spfx_assets *assets, const char *path);

#endif
