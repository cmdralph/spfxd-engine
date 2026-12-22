// The seam between gfx.c and a backend. Only gfx.c and the two backends include it.
//
// gfx.c owns handles, validation, the current bindings, stream bookkeeping and statistics, so the rules of
// gfx.h are enforced once. A backend owns API objects, returned as opaque pointers, and may assume that every
// argument is valid. Tests drive gfx.c with a recording backend that needs no GPU.
#ifndef GFX_BACKEND_H
#define GFX_BACKEND_H

#include "gfx/gfx.h"

#define GFX_DIRTY_PIPELINE 1u
#define GFX_DIRTY_VERTICES 2u
#define GFX_DIRTY_INDICES  4u

typedef struct gfx_bound_texture {
  void *texture; // NULL: the backend's dummy for the slot's kind.
  gfx_sampler sampler;
} gfx_bound_texture;

// Everything the next draw reads. The backend applies what the dirty bits name.
typedef struct gfx_draw_state {
  void *pipeline;
  const gfx_pipeline_desc *pipeline_desc;
  void *vertex_buffer[2];
  uint32_t vertex_offset[2];
  void *index_buffer;
  uint32_t index_offset;
  bool wide_indices;
  gfx_bound_texture textures[2][SPFX_SHADER_MAX_TEXTURES]; // [stage][slot]
  uint32_t dirty;                                          // GFX_DIRTY_*
  uint32_t texture_dirty[2];                               // One bit per slot.
} gfx_draw_state;

typedef struct gfx_window_image {
  void *texture; // Owned by the backend's window.
  uint32_t width, height;
  gfx_format format;
} gfx_window_image;

typedef struct gfx_ops {
  void (*destroy)(void *ctx);
  void (*get_caps)(void *ctx, gfx_caps *out);
  uint64_t (*window_flags)(void *ctx);
  void *(*window_attach)(void *ctx, SDL_Window *window, bool vsync); // NULL on failure.
  void (*window_detach)(void *ctx, void *window);
  bool (*window_acquire)(void *ctx, void *window, bool may_wait, gfx_window_image *out);

  void *(*buffer_create)(void *ctx, const gfx_buffer_desc *desc);
  void (*buffer_destroy)(void *ctx, void *buffer);
  bool (*buffer_write)(void *ctx, void *buffer, uint32_t offset, const void *data, uint32_t bytes);
  void *(*texture_create)(void *ctx, const gfx_texture_desc *desc);
  void (*texture_destroy)(void *ctx, void *texture);
  bool (*texture_write)(void *ctx, void *texture, const gfx_region *region, const void *pixels);
  void *(*shader_create)(void *ctx, const gfx_shader_desc *desc);
  void (*shader_destroy)(void *ctx, void *shader);
  void *(*pipeline_create)(void *ctx, const gfx_pipeline_desc *desc, void *shader);
  void (*pipeline_destroy)(void *ctx, void *pipeline);

  // A stream is a buffer with one CPU-writable region per frame in flight. map returns byte 0 of this
  // frame's region; flush makes [from, to) visible to draws and is only called outside a pass.
  void *(*stream_create)(void *ctx, uint32_t capacity, bool index);
  void (*stream_destroy)(void *ctx, void *stream);
  void *(*stream_map)(void *ctx, void *stream);
  void (*stream_flush)(void *ctx, void *stream, uint32_t from, uint32_t to);

  bool (*frame_begin)(void *ctx);
  bool (*frame_end)(void *ctx);
  void (*pass_begin)(void *ctx, const gfx_pass_desc *desc, void *color, void *depth);
  void (*pass_end)(void *ctx);
  void (*viewport)(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height);
  void (*scissor)(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height);
  void (*uniforms)(void *ctx, uint32_t slot, const void *data, uint32_t bytes);
  void (*draw)(void *ctx, const gfx_draw_state *state, uint32_t first_index, uint32_t index_count,
               uint32_t instance_count);

  void *(*readback_request)(void *ctx, void *texture, uint32_t width, uint32_t height);
  const uint8_t *(*readback_poll)(void *ctx, void *readback);
  void (*readback_release)(void *ctx, void *readback);
  void (*wait_idle)(void *ctx);
} gfx_ops;

// Each returns its context and table, or NULL after filing a diagnostic.
void *gfx_sdl_open(const gfx_desc *desc, const gfx_ops **ops);
void *gfx_gl_open(const gfx_desc *desc, const gfx_ops **ops);
// The same gfx.c over a backend the caller provides. Used by tests.
gfx_device *gfx_create_with(const gfx_desc *desc, const gfx_ops *ops, void *ctx);

#endif
