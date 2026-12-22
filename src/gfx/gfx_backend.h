// The seam between gfx.c and a backend. Only gfx.c and the two backends include it.
//
// gfx.c owns handles, validation, the current bindings, stream bookkeeping and statistics, so the rules of
// gfx.h are enforced once. A backend owns API objects, returned as opaque pointers, and may assume that every
// argument is valid. Tests drive gfx.c with a recording backend that needs no GPU.
//
// What a backend can rely on:
//   Failure   It returns NULL or false and leaves the reason in SDL_GetError() (SDL_SetError for its own).
//             gfx.c files the diagnostic, which names the resource. A backend only files the driver's debug
//             messages.
//   Loss      frame_begin or frame_end returning false means the device is gone. A backend that notices a
//             loss elsewhere fails that call and says so in the next frame_begin or frame_end. After that it
//             only gets the destroy functions, window_detach, readback_release and destroy.
//   Passes    Writes, streams, readback requests, window calls and destroys never come inside a pass: gfx.c
//             refuses them or holds destroys back until the pass ends. Creating a resource inside a pass is
//             allowed and must not disturb the pass.
//   Lifetime  gfx.c never uses an object after destroying it, but frames in flight may. The backend waits.
//             Before destroy, every object has been destroyed and every window detached.
//   Names     Descriptor names are never NULL, but may be empty.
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

// Everything the next draw reads. The backend applies exactly what the dirty bits name, and gfx.c clears
// them. The first draw of a pass has everything dirty. A new pipeline also makes the vertices and every unset
// texture slot dirty, so what depends on the pipeline (vertex layout, a dummy's kind) needs no tracking.
typedef struct gfx_draw_state {
  void *pipeline;
  const gfx_pipeline_desc *pipeline_desc;
  void *vertex_buffer[2]; // From buffer_create or stream_create. Set if the pipeline reads it, else anything.
  uint32_t vertex_offset[2];
  void *index_buffer;
  uint32_t index_offset;
  bool wide_indices;
  gfx_bound_texture textures[2][SPFX_SHADER_MAX_TEXTURES]; // [stage][slot]
  uint32_t dirty;                                          // GFX_DIRTY_*
  uint32_t texture_dirty[2]; // One bit per slot, only for slots the shader reads.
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
  // Also after the window was acquired in the open frame. Its image is then neither used again nor shown.
  void (*window_detach)(void *ctx, void *window);
  // At most once per window and frame. False without an SDL error: minimised or not ready. False with one: a
  // failure. Only the window that paces the frame may wait: the first one attached with vsync.
  bool (*window_acquire)(void *ctx, void *window, bool may_wait, gfx_window_image *out);

  // Sizes are multiples of 4. A write starts at a multiple of 4. Its length is one too, or it reaches the end
  // of what the caller asked for: then the copy may be rounded up to 4, but not the read from data.
  void *(*buffer_create)(void *ctx, const gfx_buffer_desc *desc);
  void (*buffer_destroy)(void *ctx, void *buffer);
  bool (*buffer_write)(void *ctx, void *buffer, uint32_t offset, const void *data, uint32_t bytes);
  void *(*texture_create)(void *ctx, const gfx_texture_desc *desc);
  void (*texture_destroy)(void *ctx, void *texture);
  // The region is never NULL and its size is filled in.
  bool (*texture_write)(void *ctx, void *texture, const gfx_region *region, const void *pixels);
  void *(*shader_create)(void *ctx, const gfx_shader_desc *desc);
  void (*shader_destroy)(void *ctx, void *shader);
  void *(*pipeline_create)(void *ctx, const gfx_pipeline_desc *desc, void *shader);
  void (*pipeline_destroy)(void *ctx, void *pipeline);

  // A stream is a buffer with one CPU-writable region per frame in flight. It is bound like a buffer, so both
  // are the same type inside a backend; offsets in the draw state count from this frame's region. map returns
  // byte 0 of that region, NULL on failure. flush makes [from, to) visible to draws and ends the mapping:
  // each map is followed by one flush before the next pass or the end of the frame, and a later map in the
  // same frame returns the same region with the flushed bytes untouched. flush returns how many bytes it had
  // to copy or hand to the driver; a backend may leave out what the GPU still has from the last frame.
  void *(*stream_create)(void *ctx, uint32_t capacity, bool index);
  void (*stream_destroy)(void *ctx, void *stream);
  void *(*stream_map)(void *ctx, void *stream);
  uint32_t (*stream_flush)(void *ctx, void *stream, uint32_t from, uint32_t to);

  bool (*frame_begin)(void *ctx);
  bool (*frame_end)(void *ctx);
  // The viewport and scissor of the whole target always follow at once. Later ones lie inside the target and
  // are never empty.
  // `resolve` is NULL unless the colour target has several samples.
  void (*pass_begin)(void *ctx, const gfx_pass_desc *desc, void *color, void *depth, void *resolve);
  void (*pass_end)(void *ctx);
  void (*viewport)(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height);
  void (*scissor)(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height);
  // Anywhere inside a frame. Kept across passes until the frame ends. A slot that was never set, or set to
  // less than the shader reads, may give any value but must not fail.
  void (*uniforms)(void *ctx, uint32_t slot, const void *data, uint32_t bytes);
  void (*draw)(void *ctx, const gfx_draw_state *state, uint32_t first_index, uint32_t index_count,
               uint32_t instance_count);

  void *(*readback_request)(void *ctx, void *texture, uint32_t width, uint32_t height);
  const uint8_t *(*readback_poll)(void *ctx, void *readback); // NULL until the pixels are there. Never waits.
  void (*readback_release)(void *ctx, void *readback);
  void (*wait_idle)(void *ctx);
} gfx_ops;

// Whether a driver draws on the processor, by a part of the name it gives itself. Mesa's Vulkan one,
// lavapipe, calls itself llvmpipe too.
bool gfx_is_software(const char *device_name);

// Each returns its context and table, or NULL with the reason in SDL_GetError(). desc->backend is never AUTO:
// it tells gfx_gl_open which of its two versions to use. hardware_only refuses drivers that draw on the
// processor. OpenGL can't be asked for that, so select.c goes by caps.device_name, which must be the name the
// driver gives itself.
void *gfx_sdl_open(const gfx_desc *desc, bool hardware_only, const gfx_ops **ops);
void *gfx_gl_open(const gfx_desc *desc, const gfx_ops **ops);
// The same gfx.c over any backend, which it then owns. Never NULL.
gfx_device *gfx_create_with(const gfx_desc *desc, const gfx_ops *ops, void *ctx);

#endif
