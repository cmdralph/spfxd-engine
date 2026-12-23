// Memory on its way to the GPU in the SDL GPU backend: staging for writes, and the streams.
//
// Metal's driver keeps a second pool of about 30 MB for as long as frames copy anything, be it a few bytes.
// So a stream's bytes are copied only when they differ from the last frame's, and staging memory goes away
// once nobody has written for a while.
#include "gfx/sdl_gpu.h"

#define STAGING_FIRST (256u << 10)
#define STAGING_MOST  (4u << 20)
#define STAGING_SMALL (1u << 20) // Larger writes get staging memory of their own.
#define STAGING_SHARED_MAX                                                                                   \
  (16u << 20)                    // Beyond this per frame too, so that a loading peak isn't kept forever.
#define LOADING_MAX  (64u << 20) // Loading waits for the GPU after this much, which bounds memory.
#define STAGING_KEPT 60          // Frames without a write after which staging memory is given back.
#define COMPARED_MAX (64u << 10) // Reading upload memory is slow: this much takes an M5 16 microseconds.
_Static_assert(GFX_FRAMES_IN_FLIGHT >= 2, "the last frame's bytes must still be there to compare with");

// ---- Staging ----

// Makes room for `padded` bytes at ctx->staging_used. False if there is no memory.
static bool reserve(sdl_ctx *ctx, uint32_t padded) {
  if (ctx->staging) {
    if (padded <= ctx->staging_bytes - ctx->staging_used) return true;
    // Starting over from the front costs another copy of the buffer while the GPU still reads this one. Fine
    // now and then, but whoever writes more than all of it at once is better off with a larger one.
    bool enough = ctx->staging_bytes == STAGING_MOST || ctx->staged_bytes < ctx->staging_bytes;
    if (enough && padded <= ctx->staging_bytes) {
      ctx->staging_used = 0;
      return true;
    }
  }
  uint32_t bytes = ctx->staging ? ctx->staging_bytes * 2 : STAGING_FIRST;
  while (bytes < padded) bytes *= 2;
  gfx_sdl_staging_release(ctx);
  ctx->staging = gfx_sdl_transfer_buffer(ctx, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes);
  ctx->staging_bytes = ctx->staging ? bytes : 0;
  return ctx->staging != NULL;
}
_Static_assert(STAGING_SMALL <= STAGING_MOST, "every shared write fits");

bool gfx_sdl_stage(sdl_ctx *ctx, const void *data, size_t bytes, uint32_t padded, sdl_staged *out) {
  if (!ctx->commands && ctx->staged_bytes > LOADING_MAX && !gfx_sdl_idle(ctx)) return false;
  *out = (sdl_staged){.own = padded > STAGING_SMALL || ctx->staged_bytes > STAGING_SHARED_MAX};
  if (out->own) {
    out->buffer = gfx_sdl_transfer_buffer(ctx, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, padded);
  } else {
    if (!reserve(ctx, padded)) return false;
    out->buffer = ctx->staging;
    out->offset = ctx->staging_used;
    ctx->staging_frame = ctx->frame;
  }
  if (!out->buffer) return false;
  uint8_t *memory = SDL_MapGPUTransferBuffer(ctx->device, out->buffer, !out->own && out->offset == 0);
  if (!memory) {
    if (out->own) SDL_ReleaseGPUTransferBuffer(ctx->device, out->buffer);
    return false;
  }
  memcpy(memory + out->offset, data, bytes);
  memset(memory + out->offset + bytes, 0, padded - bytes);
  SDL_UnmapGPUTransferBuffer(ctx->device, out->buffer);
  // Texture copies need offsets that are a multiple of the texel size, at most 16.
  if (!out->own) ctx->staging_used += (padded + 15) & ~15u;
  ctx->staged_bytes += padded;
  return true;
}

void gfx_sdl_unstage(sdl_ctx *ctx, const sdl_staged *from) {
  if (from->own) SDL_ReleaseGPUTransferBuffer(ctx->device, from->buffer);
}

void gfx_sdl_staging_release(sdl_ctx *ctx) {
  if (ctx->staging) SDL_ReleaseGPUTransferBuffer(ctx->device, ctx->staging);
  ctx->staging = NULL;
  ctx->staging_bytes = ctx->staging_used = 0;
}

void gfx_sdl_staging_age(sdl_ctx *ctx) {
  if (ctx->staging && ctx->frame > ctx->staging_frame + STAGING_KEPT) gfx_sdl_staging_release(ctx);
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

static uint32_t region_of(const sdl_buffer *stream, uint64_t frame) {
  return (uint32_t)(frame % GFX_FRAMES_IN_FLIGHT) * stream->bytes;
}

void *gfx_sdl_stream_map(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_buffer *stream = object;
  // The frame that last used this region is finished, so SDL needn't cycle.
  stream->memory = SDL_MapGPUTransferBuffer(ctx->device, stream->staging, false);
  return stream->memory ? stream->memory + region_of(stream, ctx->frame) : NULL;
}

// True if the GPU's buffer already holds this frame's bytes in [from, to), left there by the last frame.
static bool same_as_last_frame(const sdl_ctx *ctx, const sdl_buffer *stream, uint32_t from, uint32_t to) {
  if (!stream->still || to > stream->last_bytes || to > COMPARED_MAX) return false;
  const uint8_t *now = stream->memory + region_of(stream, ctx->frame);
  const uint8_t *before = stream->memory + region_of(stream, ctx->frame - 1);
  return memcmp(now + from, before + from, to - from) == 0;
}

uint32_t gfx_sdl_stream_flush(void *context, void *object, uint32_t from, uint32_t to) {
  sdl_ctx *ctx = context;
  sdl_buffer *stream = object;
  if (stream->frame != ctx->frame) {
    bool metal = ctx->caps.shader_target == SPFX_SHADER_TARGET_MSL;
    stream->still = metal && stream->frame && stream->frame + 1 == ctx->frame;
    stream->uploaded = false;
    stream->last_bytes = stream->frame_bytes;
    stream->frame = ctx->frame;
    stream->frame_bytes = 0;
  }
  bool same = same_as_last_frame(ctx, stream, from, to);
  SDL_UnmapGPUTransferBuffer(ctx->device, stream->staging);
  stream->memory = NULL;
  if (same) {
    stream->frame_bytes = to;
    return 0;
  }
  SDL_GPUCopyPass *copy = gfx_sdl_copy_begin(ctx);
  if (!copy) {
    // What the GPU holds now is unknown to this frame, so the next piece brings everything.
    stream->still = false;
    stream->uploaded = false;
    stream->frame_bytes = 0;
    return 0;
  }
  // The previous frame may still be drawing from the buffer. Its first copy in a frame therefore goes to
  // fresh memory, which holds nothing yet, so it brings the pieces along that didn't differ. Later copies
  // must keep what this frame already wrote.
  bool first = !stream->uploaded;
  if (first) from = 0;
  stream->uploaded = true;
  stream->still = false;
  stream->frame_bytes = to;
  uint32_t begin = from & ~3u, end = BAS_MIN((to + 3) & ~3u, stream->bytes); // Metal copies whole words.
  SDL_UploadToGPUBuffer(copy,
                        &(SDL_GPUTransferBufferLocation){.transfer_buffer = stream->staging,
                                                         .offset = region_of(stream, ctx->frame) + begin},
                        &(SDL_GPUBufferRegion){.buffer = stream->gpu, .offset = begin, .size = end - begin},
                        first);
  return to - from;
}
