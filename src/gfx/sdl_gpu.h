// What the two halves of the SDL GPU backend share: sdl.c makes the device, resources and windows, sdl_draw.c
// records frames.
#ifndef GFX_SDL_GPU_H
#define GFX_SDL_GPU_H

#include <SDL3/SDL.h>

#include "gfx/gfx_backend.h"

#define GFX_SDL_KINDS (SPFX_SHADER_TEXTURE_2D_SHADOW + 1)

// A plain buffer, or a stream, which also has staging memory with one region per frame in flight.
typedef struct sdl_buffer {
  SDL_GPUBuffer *gpu;
  uint32_t bytes; // Of the buffer, and of one staging region.
  SDL_GPUTransferBuffer *staging;

  // Only for streams: what the last frame that wrote to it left behind, see gfx_sdl_stream_flush.
  uint8_t *memory; // Every region, while mapped.
  uint64_t frame;
  uint32_t frame_bytes, last_bytes; // Written so far in that frame, and in the one before it.
  bool uploaded;                    // Some of that frame's bytes were copied,
  bool still;                       // or all of them so far are the same as the last frame's.
} sdl_buffer;

typedef struct sdl_texture {
  SDL_GPUTexture *gpu;
  gfx_format format;
  bool target;
} sdl_texture;

// Which textures one stage declares.
typedef struct sdl_slots {
  uint8_t count;
  uint8_t kinds[SPFX_SHADER_MAX_TEXTURES]; // spfx_shader_texture_kind
} sdl_slots;

typedef struct sdl_shader {
  SDL_GPUShader *stages[2]; // The fragment stage is NULL for depth only.
  sdl_slots slots[2];
} sdl_shader;

typedef struct sdl_pipeline {
  SDL_GPUGraphicsPipeline *gpu;
  sdl_slots slots[2];
} sdl_pipeline;

typedef struct sdl_window {
  SDL_Window *window;
  // What the frame draws into. The engine's own, so that nothing of the frame is in the command buffer that
  // holds the screen's image: that one can be handed over at any time.
  sdl_texture *image;
  SDL_GPUCommandBuffer *showing; // Holds `screen` until it is submitted. NULL when no image is waiting.
  SDL_GPUTexture *screen;        // This frame's swapchain texture,
  uint32_t width, height;        // of this size.
  uint32_t image_width, image_height;
  bool vsync;
  SDL_GPUPresentMode mode, no_wait_mode;
} sdl_window;

typedef struct sdl_ctx {
  spfx_allocator allocator;
  SDL_GPUDevice *device;
  bool debug;
  bool lost;
  gfx_caps caps;
  SDL_GPUTextureFormat depth_format;
  SDL_GPUShader *empty_fragment;  // Stands in where a shader has no fragment stage. Made when first needed.
  SDL_GPUSampler *samplers[2][2]; // [linear][repeat]
  SDL_GPUSampler *shadow_sampler;
  sdl_texture *dummies[GFX_SDL_KINDS]; // By spfx_shader_texture_kind. "Unused" shares the 2D one.

  // Staging memory for writes. SDL swaps in another copy of the buffer when it starts over from the front
  // while the GPU still reads.
  SDL_GPUTransferBuffer *staging; // NULL while nobody writes.
  uint32_t staging_bytes, staging_used;
  uint64_t staging_frame; // The last one that wrote.
  uint64_t staged_bytes;  // Since the last frame began or the GPU was last idle.

  // The frame being recorded. Frames count from 1, and frame n uses fence n % GFX_FRAMES_IN_FLIGHT.
  uint64_t frame, completed_frame;
  SDL_GPUFence *fences[GFX_FRAMES_IN_FLIGHT];
  SDL_GPUCommandBuffer *commands; // NULL outside a frame.
  SDL_GPUCommandBuffer *loading;  // Only while a write outside a frame is recorded.
  SDL_GPUCopyPass *copy;          // Open while writes follow each other between passes.
  SDL_GPURenderPass *pass;
  bool pass_named;
  uint32_t bound[2];               // Texture slots bound in this pass, one bit each.
  BAS_ARRAY(sdl_window *) showing; // The windows whose image waits to be shown.
} sdl_ctx;

// Opens a copy pass: the frame's own between render passes, else one of its own that copy_end submits.
SDL_GPUCopyPass *gfx_sdl_copy_begin(sdl_ctx *ctx);
bool gfx_sdl_copy_end(sdl_ctx *ctx);
// Copies the window's image to the screen's and submits that. It shows what was submitted before this call.
bool gfx_sdl_show(sdl_ctx *ctx, sdl_window *window);
// Waits until the GPU has nothing left to do. False if the device is lost.
bool gfx_sdl_idle(sdl_ctx *ctx);
SDL_GPUTransferBuffer *gfx_sdl_transfer_buffer(sdl_ctx *ctx, SDL_GPUTransferBufferUsage usage,
                                               uint32_t bytes);
uint32_t gfx_sdl_texel_bytes(gfx_format format);

// ---- sdl_upload.c ----

typedef struct sdl_staged {
  SDL_GPUTransferBuffer *buffer;
  uint32_t offset;
  bool own; // To be released after the copy is recorded.
} sdl_staged;

// Copies data to memory the GPU can read, padded with zeros. Call it before opening a copy pass, because
// while loading it may wait for the GPU. False with a reason in SDL_GetError() if there is no memory.
bool gfx_sdl_stage(sdl_ctx *ctx, const void *data, size_t bytes, uint32_t padded, sdl_staged *out);
void gfx_sdl_unstage(sdl_ctx *ctx, const sdl_staged *from); // After the copy is recorded.
void gfx_sdl_staging_release(sdl_ctx *ctx);
// Once per frame: gives the staging memory back when nobody has written for a while.
void gfx_sdl_staging_age(sdl_ctx *ctx);

void *gfx_sdl_stream_create(void *context, uint32_t capacity, bool index);
void *gfx_sdl_stream_map(void *context, void *stream);
uint32_t gfx_sdl_stream_flush(void *context, void *stream, uint32_t from, uint32_t to);

// The functions of sdl_draw.c that go into the table.
bool gfx_sdl_frame_begin(void *context);
bool gfx_sdl_frame_end(void *context);
void gfx_sdl_pass_begin(void *context, const gfx_pass_desc *desc, void *color, void *depth, void *resolve);
void gfx_sdl_pass_end(void *context);
void gfx_sdl_viewport(void *context, int32_t x, int32_t y, uint32_t width, uint32_t height);
void gfx_sdl_scissor(void *context, int32_t x, int32_t y, uint32_t width, uint32_t height);
void gfx_sdl_uniforms(void *context, uint32_t slot, const void *data, uint32_t bytes);
void gfx_sdl_draw(void *context, const gfx_draw_state *state, uint32_t first_index, uint32_t index_count,
                  uint32_t instance_count);
void *gfx_sdl_readback_request(void *context, void *texture, uint32_t width, uint32_t height);
const uint8_t *gfx_sdl_readback_poll(void *context, void *readback);
void gfx_sdl_readback_release(void *context, void *readback);
void gfx_sdl_wait_idle(void *context);

// From sdl.c. A stream is a buffer with staging memory, so both are made and destroyed alike.
sdl_buffer *gfx_sdl_buffer_new(sdl_ctx *ctx, uint32_t bytes, bool index, const char *name);
void gfx_sdl_buffer_destroy(void *context, void *buffer);

#endif
