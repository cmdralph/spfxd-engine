// The recording half of the SDL GPU backend: frames, streams, passes, draws and readbacks.
//
// One command buffer holds a whole frame. Writes come between render passes and are recorded there in a copy
// pass, so the GPU sees them in the order the caller made them: a draw reads what was written before it, also
// when the same buffer is written again later in the frame.
#include "gfx/sdl_gpu.h"

typedef struct sdl_readback {
  SDL_GPUTransferBuffer *memory;
  uint64_t frame;
  const uint8_t *pixels; // Mapped once the frame is finished.
} sdl_readback;

// ---- Copy passes and submission ----

static bool lose(sdl_ctx *ctx) {
  ctx->lost = true;
  return false;
}

SDL_GPUCopyPass *gfx_sdl_copy_begin(sdl_ctx *ctx) {
  if (ctx->copy) return ctx->copy;
  SDL_GPUCommandBuffer *commands = ctx->commands ? ctx->commands : SDL_AcquireGPUCommandBuffer(ctx->device);
  if (!commands) {
    lose(ctx);
    return NULL;
  }
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
  if (!copy) {
    if (!ctx->commands) SDL_CancelGPUCommandBuffer(commands);
    return NULL;
  }
  ctx->copy = copy;
  if (!ctx->commands) ctx->loading = commands;
  return copy;
}

static void close_copy(sdl_ctx *ctx) {
  if (ctx->copy) SDL_EndGPUCopyPass(ctx->copy);
  ctx->copy = NULL;
}

bool gfx_sdl_copy_end(sdl_ctx *ctx) {
  if (!ctx->loading) return true; // The frame's copy pass stays open for the next write.
  close_copy(ctx);
  SDL_GPUCommandBuffer *commands = ctx->loading;
  ctx->loading = NULL;
  return SDL_SubmitGPUCommandBuffer(commands) || lose(ctx);
}

bool gfx_sdl_show(sdl_ctx *ctx, sdl_window *window) {
  if (!window->showing) return true;
  for (int i = 0; i < ctx->showing.count; ++i)
    if (ctx->showing.items[i] == window) {
      ctx->showing.items[i] = ctx->showing.items[--ctx->showing.count];
      break;
    }
  SDL_BlitGPUTexture(window->showing,
                     &(SDL_GPUBlitInfo){
                         .source = {.texture = window->image->gpu, .w = window->width, .h = window->height},
                         .destination = {.texture = window->screen, .w = window->width, .h = window->height},
                         .load_op = SDL_GPU_LOADOP_DONT_CARE,
                         .filter = SDL_GPU_FILTER_NEAREST,
                     });
  SDL_GPUCommandBuffer *commands = window->showing;
  window->showing = NULL;
  window->screen = NULL;
  return SDL_SubmitGPUCommandBuffer(commands) || lose(ctx);
}

// The last frame that was submitted.
static uint64_t submitted_frame(const sdl_ctx *ctx) {
  return ctx->commands ? ctx->frame - 1 : ctx->frame;
}

bool gfx_sdl_idle(sdl_ctx *ctx) {
  if (!SDL_WaitForGPUIdle(ctx->device)) return lose(ctx);
  ctx->completed_frame = submitted_frame(ctx);
  ctx->staged_bytes = 0;
  return true;
}

void gfx_sdl_wait_idle(void *context) {
  gfx_sdl_idle(context);
}

// ---- Frames ----

bool gfx_sdl_frame_begin(void *context) {
  sdl_ctx *ctx = context;
  if (ctx->lost) return false;
  uint64_t frame = ctx->frame + 1;
  SDL_GPUFence **fence = &ctx->fences[frame % GFX_FRAMES_IN_FLIGHT];
  if (*fence) {
    if (!SDL_WaitForGPUFences(ctx->device, true, fence, 1)) return lose(ctx);
    SDL_ReleaseGPUFence(ctx->device, *fence);
    *fence = NULL;
    ctx->completed_frame = BAS_MAX(ctx->completed_frame, frame - GFX_FRAMES_IN_FLIGHT);
  }
  ctx->commands = SDL_AcquireGPUCommandBuffer(ctx->device);
  if (!ctx->commands) return lose(ctx);
  ctx->frame = frame;
  ctx->staged_bytes = 0;
  return true;
}

bool gfx_sdl_frame_end(void *context) {
  sdl_ctx *ctx = context;
  close_copy(ctx);
  SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(ctx->commands);
  ctx->commands = NULL;
  if (fence)
    ctx->fences[ctx->frame % GFX_FRAMES_IN_FLIGHT] = fence;
  else
    lose(ctx);
  // After the frame, so that the screens get what it drew. Also when it failed: the images must go back.
  while (ctx->showing.count) gfx_sdl_show(ctx, ctx->showing.items[0]);
  return !ctx->lost;
}

// ---- Streams ----

void *gfx_sdl_stream_create(void *context, uint32_t capacity, bool index) {
  sdl_ctx *ctx = context;
  if (capacity > UINT32_MAX / GFX_FRAMES_IN_FLIGHT) {
    SDL_SetError("A stream of %u bytes is too large", capacity);
    return NULL;
  }
  sdl_buffer *stream = gfx_sdl_buffer_new(ctx, capacity, index, "stream");
  if (!stream) return NULL;
  stream->staging =
      gfx_sdl_transfer_buffer(ctx, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, capacity * GFX_FRAMES_IN_FLIGHT);
  if (!stream->staging) {
    gfx_sdl_buffer_destroy(ctx, stream);
    return NULL;
  }
  return stream;
}

static uint32_t stream_region(const sdl_ctx *ctx, const sdl_buffer *stream) {
  return (uint32_t)(ctx->frame % GFX_FRAMES_IN_FLIGHT) * stream->bytes;
}

void *gfx_sdl_stream_map(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_buffer *stream = object;
  // The frame that last used this region is finished, so SDL needn't cycle.
  uint8_t *memory = SDL_MapGPUTransferBuffer(ctx->device, stream->staging, false);
  return memory ? memory + stream_region(ctx, stream) : NULL;
}

void gfx_sdl_stream_flush(void *context, void *object, uint32_t from, uint32_t to) {
  sdl_ctx *ctx = context;
  sdl_buffer *stream = object;
  SDL_UnmapGPUTransferBuffer(ctx->device, stream->staging);
  // Metal copies whole words.
  from &= ~3u;
  to = BAS_MIN((to + 3) & ~3u, stream->bytes);
  if (from >= to) return;
  SDL_GPUCopyPass *copy = gfx_sdl_copy_begin(ctx);
  if (!copy) return;
  // The previous frame may still be drawing from the buffer. Its first write in a frame therefore gets a
  // fresh copy; later ones must keep what this frame already wrote.
  bool cycle = stream->flushed_frame != ctx->frame;
  stream->flushed_frame = ctx->frame;
  SDL_UploadToGPUBuffer(copy,
                        &(SDL_GPUTransferBufferLocation){.transfer_buffer = stream->staging,
                                                         .offset = stream_region(ctx, stream) + from},
                        &(SDL_GPUBufferRegion){.buffer = stream->gpu, .offset = from, .size = to - from},
                        cycle);
}

// ---- Passes ----

static SDL_GPULoadOp load_op(gfx_load load) {
  switch (load) {
  case GFX_LOAD_KEEP: return SDL_GPU_LOADOP_LOAD;
  case GFX_LOAD_DISCARD: return SDL_GPU_LOADOP_DONT_CARE;
  case GFX_LOAD_CLEAR: break;
  }
  return SDL_GPU_LOADOP_CLEAR;
}

void gfx_sdl_pass_begin(void *context, const gfx_pass_desc *desc, void *color, void *depth, void *resolve) {
  sdl_ctx *ctx = context;
  close_copy(ctx);
  ctx->bound[GFX_VERTEX] = ctx->bound[GFX_FRAGMENT] = 0;
  if (!ctx->commands) return;
  SDL_GPUColorTargetInfo color_target = {0};
  if (color)
    color_target = (SDL_GPUColorTargetInfo){
        .texture = ((sdl_texture *)color)->gpu,
        .clear_color = {desc->clear_color[0], desc->clear_color[1], desc->clear_color[2],
                        desc->clear_color[3]},
        .load_op = load_op(desc->color_load),
        .store_op = resolve ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE,
        .resolve_texture = resolve ? ((sdl_texture *)resolve)->gpu : NULL,
    };
  SDL_GPUDepthStencilTargetInfo depth_target = {0};
  if (depth)
    depth_target = (SDL_GPUDepthStencilTargetInfo){
        .texture = ((sdl_texture *)depth)->gpu,
        .clear_depth = desc->clear_depth,
        .load_op = load_op(desc->depth_load),
        .store_op = desc->keep_depth ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE,
        .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE,
        .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE,
    };
  ctx->pass_named = ctx->debug && desc->name && desc->name[0];
  if (ctx->pass_named) SDL_PushGPUDebugGroup(ctx->commands, desc->name);
  ctx->pass =
      SDL_BeginGPURenderPass(ctx->commands, &color_target, color ? 1 : 0, depth ? &depth_target : NULL);
}

void gfx_sdl_pass_end(void *context) {
  sdl_ctx *ctx = context;
  if (ctx->pass) SDL_EndGPURenderPass(ctx->pass);
  ctx->pass = NULL;
  if (ctx->pass_named) SDL_PopGPUDebugGroup(ctx->commands);
  ctx->pass_named = false;
}

void gfx_sdl_viewport(void *context, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  sdl_ctx *ctx = context;
  if (!ctx->pass) return;
  SDL_SetGPUViewport(ctx->pass, &(SDL_GPUViewport){.x = (float)x,
                                                   .y = (float)y,
                                                   .w = (float)width,
                                                   .h = (float)height,
                                                   .min_depth = 0,
                                                   .max_depth = 1});
}

void gfx_sdl_scissor(void *context, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  sdl_ctx *ctx = context;
  if (ctx->pass) SDL_SetGPUScissor(ctx->pass, &(SDL_Rect){x, y, (int)width, (int)height});
}

// ---- Draws ----

void gfx_sdl_uniforms(void *context, uint32_t slot, const void *data, uint32_t bytes) {
  sdl_ctx *ctx = context;
  if (!ctx->commands || !bytes) return;
  SDL_PushGPUVertexUniformData(ctx->commands, slot, data, bytes);
  SDL_PushGPUFragmentUniformData(ctx->commands, slot, data, bytes);
}

static void bind_texture(sdl_ctx *ctx, gfx_stage stage, uint32_t slot, uint8_t kind,
                         const gfx_bound_texture *bound) {
  const sdl_texture *texture = bound->texture ? bound->texture : ctx->dummies[kind];
  // Filtering 32-bit floats is optional in Vulkan, and gfx.h promises nearest.
  bool linear = bound->sampler.linear && texture->format != GFX_RGBA32F;
  SDL_GPUTextureSamplerBinding binding = {
      .texture = texture->gpu,
      .sampler = kind == SPFX_SHADER_TEXTURE_2D_SHADOW ? ctx->shadow_sampler
                                                       : ctx->samplers[linear][bound->sampler.repeat],
  };
  if (stage == GFX_VERTEX)
    SDL_BindGPUVertexSamplers(ctx->pass, slot, &binding, 1);
  else
    SDL_BindGPUFragmentSamplers(ctx->pass, slot, &binding, 1);
  ctx->bound[stage] |= 1u << slot;
}

static void bind_textures(sdl_ctx *ctx, const gfx_draw_state *state, gfx_stage stage) {
  const sdl_slots *slots = &((const sdl_pipeline *)state->pipeline)->slots[stage];
  for (uint32_t slot = 0; slot < slots->count; ++slot) {
    uint8_t kind = slots->kinds[slot];
    // SDL wants every slot below the count filled, also the gaps a shader leaves. A gap keeps what an earlier
    // pipeline of the pass bound there, because gfx.c still counts on it.
    if (kind == SPFX_SHADER_TEXTURE_UNUSED) {
      if (!(ctx->bound[stage] >> slot & 1)) bind_texture(ctx, stage, slot, kind, &(gfx_bound_texture){0});
    } else if (state->texture_dirty[stage] >> slot & 1) {
      bind_texture(ctx, stage, slot, kind, &state->textures[stage][slot]);
    }
  }
}

void gfx_sdl_draw(void *context, const gfx_draw_state *state, uint32_t first_index, uint32_t index_count,
                  uint32_t instance_count) {
  sdl_ctx *ctx = context;
  if (!ctx->pass) return;
  if (state->dirty & GFX_DIRTY_PIPELINE)
    SDL_BindGPUGraphicsPipeline(ctx->pass, ((const sdl_pipeline *)state->pipeline)->gpu);
  if (state->dirty & GFX_DIRTY_VERTICES)
    for (uint32_t i = 0; i < 2; ++i)
      if (state->vertex_buffer[i])
        SDL_BindGPUVertexBuffers(
            ctx->pass, i,
            &(SDL_GPUBufferBinding){.buffer = ((sdl_buffer *)state->vertex_buffer[i])->gpu,
                                    .offset = state->vertex_offset[i]},
            1);
  if (state->dirty & GFX_DIRTY_INDICES)
    SDL_BindGPUIndexBuffer(ctx->pass,
                           &(SDL_GPUBufferBinding){.buffer = ((sdl_buffer *)state->index_buffer)->gpu,
                                                   .offset = state->index_offset},
                           state->wide_indices ? SDL_GPU_INDEXELEMENTSIZE_32BIT
                                               : SDL_GPU_INDEXELEMENTSIZE_16BIT);
  for (int stage = GFX_VERTEX; stage <= GFX_FRAGMENT; ++stage)
    if (state->dirty & GFX_DIRTY_PIPELINE || state->texture_dirty[stage])
      bind_textures(ctx, state, (gfx_stage)stage);
  SDL_DrawGPUIndexedPrimitives(ctx->pass, index_count, instance_count, first_index, 0, 0);
}

// ---- Readback ----

void *gfx_sdl_readback_request(void *context, void *object, uint32_t width, uint32_t height) {
  sdl_ctx *ctx = context;
  const sdl_texture *texture = object;
  uint64_t bytes = (uint64_t)width * height * gfx_sdl_texel_bytes(texture->format);
  if (bytes > UINT32_MAX) {
    SDL_SetError("Reading back %ux%u pixels at once is too much", width, height);
    return NULL;
  }
  SDL_GPUTransferBuffer *memory =
      gfx_sdl_transfer_buffer(ctx, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, (uint32_t)bytes);
  if (!memory) return NULL;
  SDL_GPUCopyPass *copy = gfx_sdl_copy_begin(ctx);
  if (!copy) {
    SDL_ReleaseGPUTransferBuffer(ctx->device, memory);
    return NULL;
  }
  SDL_DownloadFromGPUTexture(
      copy, &(SDL_GPUTextureRegion){.texture = texture->gpu, .w = width, .h = height, .d = 1},
      &(SDL_GPUTextureTransferInfo){
          .transfer_buffer = memory, .pixels_per_row = width, .rows_per_layer = height});
  sdl_readback *readback = BAS_NEW(ctx->allocator, sdl_readback);
  *readback = (sdl_readback){.memory = memory, .frame = ctx->frame};
  return readback;
}

const uint8_t *gfx_sdl_readback_poll(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_readback *readback = object;
  if (readback->pixels) return readback->pixels;
  // Frames finish in order.
  while (ctx->completed_frame < BAS_MIN(readback->frame, submitted_frame(ctx))) {
    SDL_GPUFence *fence = ctx->fences[(ctx->completed_frame + 1) % GFX_FRAMES_IN_FLIGHT];
    if (!fence || !SDL_QueryGPUFence(ctx->device, fence)) return NULL;
    ++ctx->completed_frame;
  }
  if (ctx->completed_frame < readback->frame) return NULL;
  readback->pixels = SDL_MapGPUTransferBuffer(ctx->device, readback->memory, false);
  return readback->pixels;
}

void gfx_sdl_readback_release(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_readback *readback = object;
  if (readback->pixels) SDL_UnmapGPUTransferBuffer(ctx->device, readback->memory);
  SDL_ReleaseGPUTransferBuffer(ctx->device, readback->memory);
  BAS_DELETE(ctx->allocator, readback);
}
