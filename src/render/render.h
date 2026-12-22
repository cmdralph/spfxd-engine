// The renderer. Includes base, platform, gfx, text, ui, world and assets. Reads worlds and never changes
// them. One per app, shared by all windows and worlds.
#ifndef RND_RENDER_H
#define RND_RENDER_H

#include <spfx/render.h>

#include "platform/jobs.h"
#include "render/render_list.h"

typedef struct spfx_assets spfx_assets; // Owned by the assets module.
typedef struct rnd_renderer rnd_renderer;

typedef struct rnd_desc {
  gfx_device *gfx;
  plt_jobs *jobs;           // NULL runs everything inline.
  spfx_allocator allocator; // Zero is the C heap.
  spfx_diag_sink diag;
} rnd_desc;

typedef struct rnd_material_desc {
  gfx_texture albedo; // A 2D array, layer 0. Zero: white.
  gfx_sampler sampler;
  spfx_color base_color; // Zero: white.
  spfx_color emissive;   // Zero: none.
  float roughness;       // 0 is 0.8; 0.04 is a mirror finish.
  float metallic;
  bool double_sided;
  bool cutout; // Leaves out pixels under half opacity: image, base colour and tint multiplied.
} rnd_material_desc;

// Where a view is drawn.
typedef struct rnd_target {
  gfx_texture texture; // A window image or an RGBA8 target.
  int32_t x, y;
  uint32_t width, height; // The view rectangle.
  bool clear;             // First use of this texture in this frame.
  float scale;            // Pixels per point, for the width of lines. 0 is 1.
} rnd_target;

// Creates the engine's shaders and pipelines. NULL after filing a diagnostic.
rnd_renderer *rnd_create(const rnd_desc *desc);
void rnd_destroy(rnd_renderer *renderer);

rnd_material rnd_material_create(rnd_renderer *renderer, const rnd_material_desc *desc);
bool rnd_material_update(rnd_renderer *renderer, rnd_material material, const rnd_material_desc *desc);
void rnd_material_destroy(rnd_renderer *renderer, rnd_material material);

// Resets the frame arena and the statistics. Call after gfx_frame_begin.
void rnd_frame_begin(rnd_renderer *renderer);
// The renderer's reusable list: reset, fill, draw, once per view.
rnd_list *rnd_view_list(rnd_renderer *renderer);
// Sorts, batches and draws a filled list. Call inside a gfx frame, outside any pass.
void rnd_draw(rnd_renderer *renderer, rnd_list *list, const rnd_target *target);
spfx_render_stats rnd_stats(const rnd_renderer *renderer);

// gather.c: culls and fills the list for one view from the world's drawn matrices. Call after the world's
// frame_sync.
void rnd_gather(rnd_renderer *renderer, rnd_list *list, const spfx_world *world, spfx_assets *assets,
                spfx_entity camera, uint32_t width, uint32_t height);

// ---- Pure functions (camera.c, sort.c, cluster.c): no GPU, unit tested ----

typedef struct rnd_matrices {
  spfx_mat4 view;
  spfx_mat4 view_proj;    // 3D, reversed depth.
  spfx_mat4 view_proj_2d; // Orthographic XY view for layers. Depth is constant, so z never clips.
  spfx_mat4 inverse_view_proj;
} rnd_matrices;

void rnd_camera_build(const rnd_camera *camera, uint32_t width, uint32_t height, rnd_matrices *out);
// World to view pixels. False behind the camera.
bool rnd_camera_project(const rnd_matrices *m, uint32_t width, uint32_t height, spfx_vec3 world,
                        spfx_vec2 *pixel);
// The ray under a view pixel: its start on the near plane and its unit direction.
void rnd_camera_ray(const rnd_matrices *m, uint32_t width, uint32_t height, spfx_vec2 pixel,
                    spfx_vec3 *origin, spfx_vec3 *direction);

typedef struct rnd_sort_item {
  uint64_t key;
  uint32_t sequence; // Orders equal keys.
  uint32_t item;
} rnd_sort_item;

// Stable radix sort by (key, sequence). `scratch` holds `count` items.
void rnd_sort(rnd_sort_item *items, rnd_sort_item *scratch, int count);
uint64_t rnd_layer_key(int32_t layer, int32_t order);

typedef struct rnd_batch {
  uint32_t state, first, count; // One draw: `count` instances with state `state`.
} rnd_batch;

// Merges neighbours with equal state. Never reorders. Returns the number of batches.
int rnd_batch_build(const rnd_sort_item *sorted, const uint32_t *state_of_item, int count, rnd_batch *out);

typedef struct rnd_cluster_grid {
  spfx_mat4 view;
  float proj_x, proj_y; // Projection scale.
  float near_plane, far_plane;
  uint32_t slices; // 1 or RND_CLUSTERS_Z.
  bool orthographic;
  bool flat; // 2D layers: depth is ignored.
} rnd_cluster_grid;

// The grid that matches rnd_camera_build, so lights land in the cells the shader looks in. `flat` is the 2D
// view of the layers. Flat and orthographic grids have one slice.
void rnd_cluster_grid_make(const rnd_camera *camera, uint32_t width, uint32_t height, bool flat,
                           rnd_cluster_grid *out);
// The slice of a view depth is log(depth) * scale + bias: rnd_gpu_frame.slice[0] and [1].
void rnd_cluster_slices(const rnd_cluster_grid *grid, float *scale, float *bias);

// Assigns point and spot lights to clusters, treating each as a sphere. `cells` receives (first index, count,
// 0, 0) per cluster and `indices` the light numbers; offsets start at `first_index`. Returns the indices
// written; `dropped` counts the lights that did not fit.
uint32_t rnd_cluster_build(const rnd_cluster_grid *grid, const rnd_gpu_light *lights, uint32_t light_count,
                           float (*cells)[4], float *indices, uint32_t index_capacity, uint32_t first_index,
                           uint32_t *dropped);

#endif
