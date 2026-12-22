// What renderer.c, draw.c, pipelines.c and gather.c share. Nothing else includes it.
#ifndef RND_INTERNAL_H
#define RND_INTERNAL_H

#include "render/render.h"

#define RND_DATA_TEXELS (RND_DATA_WIDTH * RND_DATA_ROWS)

#define RND_CUTOUT_ALPHA 0.5f // Cut-out surfaces keep what is at least this opaque.

#define RND_SCENE_TARGETS       8 // View sizes with 3D content that one frame can use without remaking them.
#define RND_SCENE_UNUSED_FRAMES 60u

#define RND_DEAD_MATERIALS 32 // After so many different ones nobody needs another message.

#define RND_MATERIAL_INDEX_BITS 20u
#define RND_MATERIAL_INDEX_MASK ((1u << RND_MATERIAL_INDEX_BITS) - 1u)

typedef struct rnd_material_slot {
  rnd_gpu_material gpu;
  gfx_texture albedo; // Zero: white.
  gfx_sampler sampler;
  uint32_t generation; // 12 bits.
  uint32_t next_free;
  bool live, double_sided, cutout;
} rnd_material_slot;

typedef struct rnd_scene_target {
  gfx_texture
      samples; // What is drawn into and then averaged into `color` or `overlay`. Zero with one sample.
  gfx_texture color, depth;
  gfx_texture overlay; // The grid's. Made when first needed.
  uint32_t width, height;
  uint64_t last_used; // Frame number.
  bool overlay_failed;
} rnd_scene_target;

// The order is the drawing order: solid meshes first, so that they hide as much as possible.
typedef enum rnd_mesh_pipeline {
  RND_MESH_PLAIN = 0,
  RND_MESH_MIRRORED,
  RND_MESH_DOUBLE_SIDED,
  RND_MESH_CUTOUT, // The same three again, cut out.
  RND_MESH_PIPELINES = 2 * RND_MESH_CUTOUT
} rnd_mesh_pipeline;

// The pipelines that draw into one format of canvas.
typedef struct rnd_canvas {
  gfx_pipeline sprite, composite, grid;
  bool failed; // Tried again later, not in every frame.
} rnd_canvas;

// Everything a draw needs from one mesh batch. No padding: compared and hashed as bytes.
typedef struct rnd_mesh_state {
  uint64_t vertex_buffer, index_buffer;
  uint32_t vertex_offset, index_offset;
  uint32_t first_index, index_count;
  uint32_t material; // Slot number.
  uint16_t pipeline; // rnd_mesh_pipeline
  uint16_t wide;
} rnd_mesh_state;
_Static_assert(sizeof(rnd_mesh_state) == 40, "mesh states are compared as bytes");

struct rnd_renderer {
  gfx_device *gfx;
  plt_jobs *jobs;
  spfx_allocator allocator;
  spfx_diag_sink diag;
  gfx_format scene_format;
  uint32_t samples; // Per pixel of the scene.

  gfx_shader sprite_shader, sprite_cutout_shader, mesh_shader, mesh_cutout_shader, composite_shader,
      grid_shader;
  rnd_canvas canvas_rgba, canvas_bgra;
  gfx_pipeline scene_sprite, scene_grid;
  gfx_pipeline scene_mesh[RND_MESH_PIPELINES];

  gfx_buffer quad_vertices, quad_indices;
  gfx_texture white;      // One texel, one layer.
  gfx_texture lights;     // The light data texture of render_list.h.
  float (*light_data)[4]; // What is written there.

  BAS_ARRAY(rnd_material_slot) materials; // Slot 0 is the material of id zero and never freed.
  uint32_t free_material;                 // Slot number, or 0.
  rnd_scene_target scenes[RND_SCENE_TARGETS];
  uint32_t failed_width, failed_height; // The scene size that could not be made.

  rnd_list *list;
  bas_arena arena;
  BAS_ARRAY(gfx_texture) images; // This view's distinct images; 0 is white.
  BAS_ARRAY(rnd_mesh_state) mesh_states;
  bas_map image_map, mesh_map;

  uint64_t frame;
  uint32_t draws, sprites, meshes, light_count, lights_dropped;
  float cpu_ms;
  uint32_t dead_materials[RND_DEAD_MATERIALS]; // Handles in use that were already spoken about.
  int dead_material_count;
  bool reported_material; // Since a material was last destroyed.
  bool reported_lights, reported_target;
};

// pipelines.c
// Files a diagnostic when it returns false.
bool rnd_pipelines_create(rnd_renderer *r);
void rnd_pipelines_destroy(rnd_renderer *r);
// The pipelines for a canvas of this format, made the first time it is seen. NULL if there are none.
const rnd_canvas *rnd_canvas_for(rnd_renderer *r, gfx_format format);

// renderer.c
spfx_vec3 rnd_linear(spfx_color color); // sRGB to linear, without alpha.
// The slot of a material. A dead handle is reported and gives slot 0.
uint32_t rnd_material_slot_of(rnd_renderer *r, rnd_material material);
// A colour and a depth target of this size for one scene pass. NULL if they can't be made.
rnd_scene_target *rnd_scene_acquire(rnd_renderer *r, uint32_t width, uint32_t height);
// A second colour target that goes with the scene's depth. Zero if it can't be made.
gfx_texture rnd_scene_overlay(rnd_renderer *r, rnd_scene_target *scene);

// grid.c
typedef struct rnd_grid_view {
  const rnd_matrices *matrices;
  double width, height;  // The whole view, in pixels.
  double skip_x, skip_y; // Where its visible part begins.
  double visible_width, visible_height;
  double scale; // Pixels per point.
} rnd_grid_view;

// What the grid's shader needs. False if there is nothing to see.
bool rnd_grid_make(const rnd_grid_view *view, spfx_color color, bool flat, rnd_gpu_grid *out);

#endif
