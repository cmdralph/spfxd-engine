// The one binary form of scenes and prefabs. Every byte given to these functions is hostile.
#ifndef SPFX_COOKED_H
#define SPFX_COOKED_H

#include <spfx/reflect.h>

#ifdef __cplusplus
extern "C" {
#endif

// A checked copy of a cooked blob, converted to the registry's current layouts.
typedef struct spfx_prefab spfx_prefab;

// Checks and converts a blob. The bytes are not used after the call. NULL, with a diagnostic, if it is
// damaged or over a limit; unknown types with data and unknown fields are skipped with a warning, and unknown
// tags are declared when the prefab is placed. Memory comes from the registry's allocator, and the prefab
// must be destroyed before the registry.
SPFX_API spfx_prefab *spfx_prefab_load(const spfx_registry *registry, spfx_bytes data, spfx_diag_sink diag);

// Frees a prefab; NULL is ignored. Entities made from it stay.
SPFX_API void spfx_prefab_destroy(spfx_prefab *prefab);

// Creates the prefab's entities and returns its first root; zero, creating nothing, if the world cannot hold
// them. Fields of desc that are not zero override the first root's; desc may be NULL. A scene is a prefab.
SPFX_API spfx_entity spfx_instantiate_at(spfx_world *world, spfx_prefab *prefab, const spfx_spawn_desc *desc,
                                         const char *file, int line);
#define spfx_instantiate(world, prefab, ...) spfx_instantiate_at((world), (prefab), __VA_ARGS__, SPFX_SITE)

typedef struct spfx_asset_use {
  spfx_id id;
  const char *kind; // "image", "mesh" and so on; valid while the prefab is.
} spfx_asset_use;

// Lists the assets a prefab needs, each once, so they can be loaded before it appears. Writes up to max and
// returns how many there are.
SPFX_API size_t spfx_prefab_assets(const spfx_prefab *prefab, spfx_asset_use *out, size_t max);

// Cooks the subtree under root (zero: the whole world). The same state always gives the same bytes. The
// result is empty on failure; free it with spfx_cooked_free and the same allocator.
// `asset` is the id of the scene or prefab, kept in the blob: the stable ids of its instances are derived
// from it. Zero if it has none; loading then uses a hash of the bytes instead, so those ids change with the
// content.
SPFX_API spfx_bytes spfx_cook(const spfx_world *world, spfx_entity root, spfx_id asset,
                              spfx_allocator allocator);
SPFX_API void spfx_cooked_free(spfx_allocator allocator, spfx_bytes data);

#ifdef __cplusplus
}
#endif
#endif
