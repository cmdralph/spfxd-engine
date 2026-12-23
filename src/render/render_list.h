// The render list: what one view draws, and the layout of everything the shaders read.
//
// gather.c turns a world into a list. Everything after the list knows only gfx, so the renderer is built and
// image-tested with hand-made lists, without a world. Records mirrored in shaders/spfx.slang are
// checked by _Static_assert here and by the cooker test.
#ifndef RND_LIST_H
#define RND_LIST_H

#include <spfx/math.h>
#include <spfx/mesh_format.h>

#include "gfx/gfx.h"

typedef struct rnd_material {
  uint32_t id;
} rnd_material; // Zero: plain white.

// ---- Limits ----

#define RND_MAX_LIGHTS             256u // Point and spot lights per view.
#define RND_MAX_SUNS               4u
#define RND_MAX_LIGHTS_PER_CLUSTER 32u
#define RND_CLUSTERS_X             16u
#define RND_CLUSTERS_Y             9u
#define RND_CLUSTERS_Z             24u // One slice for orthographic cameras.

// The light data texture: RGBA32F, texel i at (i % 1024, i / 1024).
#define RND_DATA_WIDTH    1024u
#define RND_DATA_ROWS     34u
#define RND_DATA_LIGHTS   0u    // 256 lights of 4 texels.
#define RND_DATA_CELLS_3D 1024u // 16*9*24 texels of (first index, count).
#define RND_DATA_CELLS_2D 4480u // 16*9 texels, for 2D layers.
#define RND_DATA_INDICES  5120u // 4 light numbers per texel.
_Static_assert((RND_DATA_INDICES + (16u * 9u * 24u + 16u * 9u) * 32u / 4u) <= RND_DATA_WIDTH * RND_DATA_ROWS,
               "the light data texture is too small");

// ---- GPU records ----

// One sprite, tile or particle: per-instance attributes, locations 1 to 7. Location 0 is the quad corner.
typedef struct rnd_gpu_sprite {
  float position[3]; // World centre: interpolated, offset applied.
  float axis_x[3];   // Half the width, in world space.
  float axis_y[3];   // Half the height, towards the top of the image.
  uint16_t rect[4];  // Texel rectangle x0 y0 x1 y1. A flip swaps a pair.
  uint8_t color[4];  // sRGB tint, straight alpha.
  uint16_t page;     // Array layer of the texture.
  uint16_t flags;    // rnd_sprite_flags
  uint8_t custom[4]; // Values for the material. Never breaks a batch.
} rnd_gpu_sprite;
_Static_assert(sizeof(rnd_gpu_sprite) == 56, "sprite instance layout");

enum rnd_sprite_flags {
  RND_SPRITE_SHARP = 1u << 0, // Pixel art: hard texel edges, antialiased over one screen pixel.
  RND_SPRITE_UNLIT = 1u << 1
};

// One mesh instance: per-instance attributes, locations 3 to 8. Locations 0 to 2 are spfx_mesh_vertex.
typedef struct rnd_gpu_mesh {
  float model[12];  // Object to world: three rows of four.
  uint8_t color[4]; // sRGB tint.
  uint8_t custom[4];
  uint32_t bone_base; // 0 until meshes can be skinned.
  uint32_t reserved;  // 0
} rnd_gpu_mesh;
_Static_assert(sizeof(rnd_gpu_mesh) == 64, "mesh instance layout");

typedef struct rnd_gpu_light { // Four texels.
  float position[3], range;
  float color[3], kind;          // Linear colour times energy.
  float direction[3], cos_outer; // Spot lights.
  float cos_inner, shadow, reserved[2];
} rnd_gpu_light;
_Static_assert(sizeof(rnd_gpu_light) == 64, "light layout");

typedef struct rnd_gpu_frame { // Uniform slot SPFX_SLOT_FRAME.
  float ambient[4];            // Linear rgb; w: time in seconds.
  float ambient_2d[4];         // Linear rgb; w: number of suns.
  float camera_position[4];    // w: 1 for an orthographic camera.
  float view_depth[4];         // dot(view_depth, (world, 1)) is the distance along the view axis.
  float slice[4];              // Depth slice scale and bias, slice count, number of lights.
  float sun_direction[RND_MAX_SUNS][4];
  float sun_color[RND_MAX_SUNS][4];
} rnd_gpu_frame;

typedef struct rnd_gpu_pass { // Uniform slot SPFX_SLOT_PASS.
  float view_proj[16];        // Column-major.
  float viewport[4];          // The view's origin and size inside the target, in pixels.
  float mode[4];              // x: flat 2D lighting, y: the canvas, not the scene, z: alpha chooses samples.
} rnd_gpu_pass;

typedef struct rnd_gpu_material { // Uniform slot SPFX_SLOT_MATERIAL.
  float base_color[4];            // Linear, straight alpha.
  float emissive[4];
  float surface[4]; // Roughness, metallic, cutout threshold, 1 if double sided.
} rnd_gpu_material;

typedef struct rnd_gpu_grid { // Uniform slot SPFX_SLOT_PARAMS of shaders/grid.slang, which explains it.
  float line_u[4], line_v[4], nearness[4], depth[4], color[4], more[4];
} rnd_gpu_grid;

// ---- What a view is seen with ----

typedef struct rnd_camera {
  spfx_mat4 world_from_camera; // Looks along -Z. Zero is the identity.
  float fov_y_degrees;         // 0 is 60.
  float ortho_height;          // 0 is 10. Also the height of the 2D view.
  float near_plane, far_plane; // 0 is 0.1 and 1000.
  bool orthographic;
} rnd_camera;

// Colours are sRGB. All zeroes means the default; opaque black is {0, 0, 0, 1}.
typedef struct rnd_environment {
  spfx_color clear;      // Default (0.10, 0.10, 0.12).
  spfx_color ambient_2d; // Default white: sprites look as drawn until this is darkened.
  spfx_color ambient;    // 3D. Default (0.35, 0.37, 0.40).
  // Lines at every unit, or every 10, 100, ... units from afar: on z = 0 behind everything for an
  // orthographic camera, on the ground (y = 0) otherwise. The colour of every tenth line; those between are
  // fainter. Zero alpha: none.
  spfx_color grid;
} rnd_environment;

// ---- Items ----

typedef enum rnd_mode {
  RND_HIDDEN = 0, // A zeroed slot draws nothing.
  RND_LAYER,      // A 2D layer: painter's order, no depth.
  RND_WORLD       // In the 3D world: depth tested, cut out, lit.
} rnd_mode;

typedef struct rnd_sprite {
  rnd_gpu_sprite gpu;
  gfx_texture texture;  // A 2D array. Zero: white.
  int32_t layer, order; // Layers below 0 draw behind the 3D world.
  uint32_t sequence;    // Stable tie-break: tree order.
  uint32_t mode;        // rnd_mode
} rnd_sprite;

typedef struct rnd_mesh {
  rnd_gpu_mesh gpu;
  gfx_slice vertices, indices;
  uint32_t first_index, index_count; // A count of 0 draws nothing.
  rnd_material material;
  uint32_t sequence;
  bool wide_indices;
} rnd_mesh;

typedef enum rnd_light_kind {
  RND_LIGHT_NONE = 0,
  RND_LIGHT_SUN,
  RND_LIGHT_POINT,
  RND_LIGHT_SPOT
} rnd_light_kind;

typedef struct rnd_light {
  uint32_t kind; // rnd_light_kind
  spfx_vec3 position;
  float range;                // 0 is 10.
  spfx_vec3 color;            // Linear, times energy.
  spfx_vec3 direction;        // Suns and spots: the way the light travels.
  float cos_inner, cos_outer; // Spots.
} rnd_light;

// Capacity is kept from frame to frame, so a steady frame allocates nothing.
typedef struct rnd_list {
  spfx_allocator allocator;
  rnd_camera camera;
  rnd_environment environment;
  BAS_ARRAY(rnd_sprite) sprites;
  BAS_ARRAY(rnd_mesh) meshes;
  BAS_ARRAY(rnd_light) lights;
} rnd_list;

rnd_list *rnd_list_create(spfx_allocator allocator);
void rnd_list_destroy(rnd_list *list);
// Empties the list and sets what it is seen with.
void rnd_list_reset(rnd_list *list, const rnd_camera *camera, const rnd_environment *environment);
// Reserve zeroed slots to fill, from several jobs if wanted. Valid until the next reset or the next reserve
// of the same kind. Reserving belongs to the owning thread; filling does not.
rnd_sprite *rnd_list_sprites(rnd_list *list, int count);
rnd_mesh *rnd_list_meshes(rnd_list *list, int count);
rnd_light *rnd_list_lights(rnd_list *list, int count);

#endif
