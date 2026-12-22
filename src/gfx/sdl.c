// The backend on SDL's GPU API, which runs on Metal and Vulkan: the device, resources and windows. sdl_draw.c
// records frames.
//
// SDL counts the uses of every buffer and texture, so releasing one is safe while the GPU still reads it.
// "Cycling" is SDL's word for giving a buffer or texture fresh memory while the GPU still uses the old one.
// Only writes that replace everything cycle; render targets never do, because each copy costs their full
// size.
#include "gfx/sdl_gpu.h"

#define STAGING_BYTES (4u << 20)
#define STAGING_SMALL (1u << 20) // Larger writes get staging memory of their own.
#define STAGING_SHARED_MAX                                                                                   \
  (16u << 20)                   // Beyond this per frame too, so that a loading peak isn't kept forever.
#define LOADING_MAX (64u << 20) // Loading waits for the GPU after this much, which bounds memory.
#define BUFFER_MAX  (1u << 30)  // What every supported device can allocate at once.

// SDL fills shader sets by these numbers, and its Vulkan backend shows 4 KB of a uniform slot.
_Static_assert(SPFX_SHADER_MAX_TEXTURES == 16 && SPFX_SHADER_UNIFORM_SLOTS == 4, "SDL's limits per stage");
_Static_assert(SPFX_SHADER_MAX_UNIFORM_BYTES == 4096, "SDL's limit per uniform slot");

// ---- Errors ----

// SDL reports some Metal failures only to its log: compiler messages and failed allocations. While one of
// these is active the log's GPU errors are kept instead, so that they can end up in the diagnostic.
typedef struct log_capture {
  SDL_LogOutputFunction next;
  void *next_user;
  char text[2048];
} log_capture;

static void SDLCALL capture_log(void *user, int category, SDL_LogPriority priority, const char *message) {
  log_capture *capture = user;
  if (category != SDL_LOG_CATEGORY_GPU || priority < SDL_LOG_PRIORITY_ERROR)
    capture->next(capture->next_user, category, priority, message);
  else if (!capture->text[0])
    SDL_strlcpy(capture->text, message, sizeof capture->text);
}

static void capture_begin(log_capture *capture) {
  capture->text[0] = 0;
  SDL_ClearError();
  SDL_GetLogOutputFunction(&capture->next, &capture->next_user);
  SDL_SetLogOutputFunction(capture_log, capture);
}

// Leaves a reason in SDL_GetError() after a failure. False if anything went wrong, also if only the log knew.
static bool capture_end(log_capture *capture, bool ok) {
  SDL_SetLogOutputFunction(capture->next, capture->next_user);
  if (ok && !capture->text[0]) return true;
  if (capture->text[0])
    SDL_SetError("%s", capture->text);
  else if (!SDL_GetError()[0])
    SDL_SetError("SDL gave no reason");
  return false;
}

// Properties that name an object for graphics debuggers. Zero without debug.
static SDL_PropertiesID name_properties(const sdl_ctx *ctx, const char *key, const char *name) {
  if (!ctx->debug || !name || !name[0]) return 0;
  SDL_PropertiesID properties = SDL_CreateProperties();
  if (properties) SDL_SetStringProperty(properties, key, name);
  return properties;
}

// ---- Formats ----

uint32_t gfx_sdl_texel_bytes(gfx_format format) {
  switch (format) {
  case GFX_R8: return 1;
  case GFX_RGBA8:
  case GFX_RGBA8_SRGB:
  case GFX_BGRA8:
  case GFX_DEPTH: return 4;
  case GFX_RGBA16F: return 8;
  case GFX_RGBA32F: return 16;
  case GFX_FORMAT_NONE: break;
  }
  return 0;
}

static SDL_GPUTextureFormat texture_format(const sdl_ctx *ctx, gfx_format format) {
  switch (format) {
  case GFX_RGBA8: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  case GFX_RGBA8_SRGB: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
  case GFX_BGRA8: return SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  case GFX_R8: return SDL_GPU_TEXTUREFORMAT_R8_UNORM;
  case GFX_RGBA16F: return SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
  case GFX_RGBA32F: return SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;
  case GFX_DEPTH: return ctx->depth_format;
  case GFX_FORMAT_NONE: break;
  }
  return SDL_GPU_TEXTUREFORMAT_INVALID;
}

static bool format_supported(const sdl_ctx *ctx, SDL_GPUTextureFormat format,
                             SDL_GPUTextureUsageFlags usage) {
  return SDL_GPUTextureSupportsFormat(ctx->device, format, SDL_GPU_TEXTURETYPE_2D, usage);
}

static SDL_GPUSampleCount sample_count(uint32_t samples) {
  return samples > 1 ? SDL_GPU_SAMPLECOUNT_4 : SDL_GPU_SAMPLECOUNT_1; // caps.samples is never anything else.
}

static SDL_GPUVertexElementFormat vertex_format(gfx_vertex_format format) {
  switch (format) {
  case GFX_FLOAT2: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
  case GFX_FLOAT3: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
  case GFX_FLOAT4: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
  case GFX_UBYTE4_NORM: return SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
  case GFX_BYTE4_NORM: return SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM;
  case GFX_USHORT2: return SDL_GPU_VERTEXELEMENTFORMAT_USHORT2;
  case GFX_USHORT4: return SDL_GPU_VERTEXELEMENTFORMAT_USHORT4;
  case GFX_UINT: return SDL_GPU_VERTEXELEMENTFORMAT_UINT;
  case GFX_VERTEX_NONE: break;
  }
  return SDL_GPU_VERTEXELEMENTFORMAT_INVALID;
}

// ---- Staging ----

SDL_GPUTransferBuffer *gfx_sdl_transfer_buffer(sdl_ctx *ctx, SDL_GPUTransferBufferUsage usage,
                                               uint32_t bytes) {
  log_capture capture;
  capture_begin(&capture);
  SDL_GPUTransferBuffer *buffer =
      bytes > BUFFER_MAX
          ? NULL
          : SDL_CreateGPUTransferBuffer(ctx->device,
                                        &(SDL_GPUTransferBufferCreateInfo){.usage = usage, .size = bytes});
  if (bytes > BUFFER_MAX) SDL_SetError("%u bytes in one piece is more than graphics memory allows", bytes);
  // On Metal a failed allocation still gives an object, which SDL would crash on, even when releasing it.
  return capture_end(&capture, buffer != NULL) ? buffer : NULL;
}

typedef struct staged {
  SDL_GPUTransferBuffer *buffer;
  uint32_t offset;
  bool own; // To be released after the copy is recorded.
} staged;

// Copies data to memory the GPU can read, padded with zeros. Call it before opening a copy pass, because
// while loading it may wait for the GPU.
static bool stage(sdl_ctx *ctx, const void *data, size_t bytes, uint32_t padded, staged *out) {
  if (!ctx->commands && ctx->staged_bytes > LOADING_MAX && !gfx_sdl_idle(ctx)) return false;
  *out = (staged){.own = padded > STAGING_SMALL || ctx->staged_bytes > STAGING_SHARED_MAX};
  if (out->own) {
    out->buffer = gfx_sdl_transfer_buffer(ctx, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, padded);
  } else {
    if (padded > STAGING_BYTES - ctx->staging_used) ctx->staging_used = 0;
    out->buffer = ctx->staging;
    out->offset = ctx->staging_used;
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

static void unstage(sdl_ctx *ctx, const staged *from) {
  if (from->own) SDL_ReleaseGPUTransferBuffer(ctx->device, from->buffer);
}

// ---- Buffers ----

sdl_buffer *gfx_sdl_buffer_new(sdl_ctx *ctx, uint32_t bytes, bool index, const char *name) {
  if (bytes > BUFFER_MAX) {
    SDL_SetError("A buffer of %u bytes is more than graphics memory allows", bytes);
    return NULL;
  }
  SDL_PropertiesID properties = name_properties(ctx, SDL_PROP_GPU_BUFFER_CREATE_NAME_STRING, name);
  log_capture capture;
  capture_begin(&capture);
  SDL_GPUBuffer *gpu = SDL_CreateGPUBuffer(
      ctx->device, &(SDL_GPUBufferCreateInfo){
                       .usage = index ? SDL_GPU_BUFFERUSAGE_INDEX : SDL_GPU_BUFFERUSAGE_VERTEX,
                       .size = bytes,
                       .props = properties,
                   });
  bool ok = capture_end(&capture, gpu != NULL); // Never released on failure: see gfx_sdl_transfer_buffer.
  if (properties) SDL_DestroyProperties(properties);
  if (!ok) return NULL;
  sdl_buffer *buffer = BAS_NEW(ctx->allocator, sdl_buffer);
  *buffer = (sdl_buffer){.gpu = gpu, .bytes = bytes};
  return buffer;
}

static void *buffer_create(void *context, const gfx_buffer_desc *desc) {
  return gfx_sdl_buffer_new(context, desc->bytes, desc->index, desc->name);
}

void gfx_sdl_buffer_destroy(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_buffer *buffer = object;
  SDL_ReleaseGPUBuffer(ctx->device, buffer->gpu);
  if (buffer->staging) SDL_ReleaseGPUTransferBuffer(ctx->device, buffer->staging);
  BAS_DELETE(ctx->allocator, buffer);
}

static bool buffer_write(void *context, void *object, uint32_t offset, const void *data, uint32_t bytes) {
  sdl_ctx *ctx = context;
  sdl_buffer *buffer = object;
  uint32_t padded = (bytes + 3) & ~3u; // Metal copies whole words.
  staged from;
  if (!stage(ctx, data, bytes, padded, &from)) return false;
  SDL_GPUCopyPass *copy = gfx_sdl_copy_begin(ctx);
  if (copy)
    SDL_UploadToGPUBuffer(
        copy, &(SDL_GPUTransferBufferLocation){.transfer_buffer = from.buffer, .offset = from.offset},
        &(SDL_GPUBufferRegion){.buffer = buffer->gpu, .offset = offset, .size = padded},
        padded == buffer->bytes);
  unstage(ctx, &from);
  return copy && gfx_sdl_copy_end(ctx);
}

// ---- Textures ----

static void *texture_create(void *context, const gfx_texture_desc *desc) {
  sdl_ctx *ctx = context;
  SDL_GPUTextureUsageFlags usage =
      desc->format == GFX_DEPTH ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET : SDL_GPU_TEXTUREUSAGE_SAMPLER;
  if (desc->target && desc->format != GFX_DEPTH) usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  if (desc->samples > 1) usage &= ~SDL_GPU_TEXTUREUSAGE_SAMPLER; // Never read, only resolved.
  SDL_GPUTextureFormat format = texture_format(ctx, desc->format);
  if (!format_supported(ctx, format, usage)) {
    SDL_SetError("This graphics device doesn't support the format%s", desc->target ? " as a target" : "");
    return NULL;
  }
  SDL_PropertiesID properties = name_properties(ctx, SDL_PROP_GPU_TEXTURE_CREATE_NAME_STRING, desc->name);
  log_capture capture;
  capture_begin(&capture);
  SDL_GPUTexture *gpu = SDL_CreateGPUTexture(
      ctx->device, &(SDL_GPUTextureCreateInfo){
                       .type = desc->layers ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D,
                       .format = format,
                       .usage = usage,
                       .width = desc->width,
                       .height = desc->height,
                       .layer_count_or_depth = BAS_MAX(desc->layers, 1),
                       .num_levels = 1,
                       .sample_count = sample_count(desc->samples),
                       .props = properties,
                   });
  bool ok = capture_end(&capture, gpu != NULL);
  if (properties) SDL_DestroyProperties(properties);
  if (!ok) {
    if (gpu) SDL_ReleaseGPUTexture(ctx->device, gpu);
    return NULL;
  }
  sdl_texture *texture = BAS_NEW(ctx->allocator, sdl_texture);
  *texture = (sdl_texture){.gpu = gpu, .format = desc->format, .target = desc->target};
  return texture;
}

static void texture_destroy(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_texture *texture = object;
  SDL_ReleaseGPUTexture(ctx->device, texture->gpu);
  BAS_DELETE(ctx->allocator, texture);
}

static bool texture_write(void *context, void *object, const gfx_region *region, const void *pixels) {
  sdl_ctx *ctx = context;
  sdl_texture *texture = object;
  uint64_t bytes = (uint64_t)region->width * region->height * gfx_sdl_texel_bytes(texture->format);
  if (bytes > BUFFER_MAX) return SDL_SetError("More than 1 GB of pixels at once. Write them in parts");
  staged from;
  if (!stage(ctx, pixels, (size_t)bytes, (uint32_t)bytes, &from)) return false;
  SDL_GPUCopyPass *copy = gfx_sdl_copy_begin(ctx);
  if (copy)
    SDL_UploadToGPUTexture(copy,
                           &(SDL_GPUTextureTransferInfo){.transfer_buffer = from.buffer,
                                                         .offset = from.offset,
                                                         .pixels_per_row = region->width,
                                                         .rows_per_layer = region->height},
                           &(SDL_GPUTextureRegion){.texture = texture->gpu,
                                                   .layer = region->layer,
                                                   .x = region->x,
                                                   .y = region->y,
                                                   .w = region->width,
                                                   .h = region->height,
                                                   .d = 1},
                           region->discard && !texture->target);
  unstage(ctx, &from);
  return copy && gfx_sdl_copy_end(ctx);
}

// ---- Shaders and pipelines ----

static SDL_GPUShader *compile(sdl_ctx *ctx, const gfx_stage_code *code, SDL_GPUShaderStage stage,
                              const char *name) {
  bool metal = ctx->caps.shader_target == SPFX_SHADER_TARGET_MSL;
  size_t bytes = code->bytes;
  // The container counts the zero that ends a source text. Metal would read it as part of the program.
  if (metal && bytes && ((const char *)code->code)[bytes - 1] == 0) --bytes;
  SDL_PropertiesID properties = name_properties(ctx, SDL_PROP_GPU_SHADER_CREATE_NAME_STRING, name);
  log_capture capture;
  capture_begin(&capture);
  SDL_GPUShader *shader = SDL_CreateGPUShader(
      ctx->device, &(SDL_GPUShaderCreateInfo){
                       .code_size = bytes,
                       .code = code->code,
                       .entrypoint = metal ? "main0" : "main",
                       .format = metal ? SDL_GPU_SHADERFORMAT_MSL : SDL_GPU_SHADERFORMAT_SPIRV,
                       .stage = stage,
                       .num_samplers = code->texture_count,
                       .num_uniform_buffers = code->uniform_count,
                       .props = properties,
                   });
  bool ok = capture_end(&capture, shader != NULL);
  if (properties) SDL_DestroyProperties(properties);
  if (!ok && shader) SDL_ReleaseGPUShader(ctx->device, shader);
  return ok ? shader : NULL;
}

// SDL insists on a fragment stage, also where nothing but depth is drawn.
static SDL_GPUShader *empty_fragment(sdl_ctx *ctx) {
  static const char msl[] = "fragment void main0() {}\n";
  // void main() {} in SPIR-V 1.0. Each instruction starts with its length in words and its opcode.
  static const uint32_t spirv[] = {
      0x07230203,
      0x00010000,
      0,
      5,
      0, // Header: magic, version, generator, id bound, schema.
      2 << 16 | 17,
      1, // OpCapability Shader
      3 << 16 | 14,
      0,
      1, // OpMemoryModel Logical GLSL450
      5 << 16 | 15,
      4,
      1,
      0x6e69616d,
      0, // OpEntryPoint Fragment %1 "main"
      3 << 16 | 16,
      1,
      7, // OpExecutionMode %1 OriginUpperLeft
      2 << 16 | 19,
      2, // %2 = OpTypeVoid
      3 << 16 | 33,
      3,
      2, // %3 = OpTypeFunction %2
      5 << 16 | 54,
      2,
      1,
      0,
      3, // %1 = OpFunction %2 None %3
      2 << 16 | 248,
      4,
      1 << 16 | 253,
      1 << 16 | 56 // OpLabel, OpReturn, OpFunctionEnd
  };
  if (!ctx->empty_fragment) {
    bool metal = ctx->caps.shader_target == SPFX_SHADER_TARGET_MSL;
    gfx_stage_code code = {.code = metal ? (const void *)msl : spirv,
                           .bytes = metal ? sizeof msl : sizeof spirv};
    ctx->empty_fragment = compile(ctx, &code, SDL_GPU_SHADERSTAGE_FRAGMENT, "no fragment stage");
  }
  return ctx->empty_fragment;
}

static void copy_slots(sdl_slots *out, const gfx_stage_code *code) {
  out->count = code->texture_count;
  memcpy(out->kinds, code->texture_kinds, sizeof out->kinds);
}

static void shader_destroy(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_shader *shader = object;
  for (int i = 0; i < 2; ++i)
    if (shader->stages[i]) SDL_ReleaseGPUShader(ctx->device, shader->stages[i]);
  BAS_DELETE(ctx->allocator, shader);
}

static void *shader_create(void *context, const gfx_shader_desc *desc) {
  sdl_ctx *ctx = context;
  sdl_shader *shader = BAS_NEW(ctx->allocator, sdl_shader);
  copy_slots(&shader->slots[GFX_VERTEX], &desc->vertex);
  shader->stages[GFX_VERTEX] = compile(ctx, &desc->vertex, SDL_GPU_SHADERSTAGE_VERTEX, desc->name);
  bool ok = shader->stages[GFX_VERTEX] != NULL;
  if (ok && desc->fragment.code) {
    copy_slots(&shader->slots[GFX_FRAGMENT], &desc->fragment);
    shader->stages[GFX_FRAGMENT] = compile(ctx, &desc->fragment, SDL_GPU_SHADERSTAGE_FRAGMENT, desc->name);
    ok = shader->stages[GFX_FRAGMENT] != NULL;
  }
  if (ok) return shader;
  shader_destroy(ctx, shader);
  return NULL;
}

static SDL_GPUCullMode cull_mode(gfx_cull cull) {
  switch (cull) {
  case GFX_CULL_NONE: return SDL_GPU_CULLMODE_NONE;
  case GFX_CULL_FRONT: return SDL_GPU_CULLMODE_FRONT;
  case GFX_CULL_BACK: break;
  }
  return SDL_GPU_CULLMODE_BACK;
}

static void *pipeline_create(void *context, const gfx_pipeline_desc *desc, void *object) {
  sdl_ctx *ctx = context;
  const sdl_shader *shader = object;
  SDL_GPUShader *fragment = shader->stages[GFX_FRAGMENT] ? shader->stages[GFX_FRAGMENT] : empty_fragment(ctx);
  if (!fragment) return NULL;

  SDL_GPUVertexBufferDescription buffers[2];
  SDL_GPUVertexAttribute attributes[GFX_ATTRIBUTES];
  uint32_t buffer_count = 0, attribute_count = 0;
  for (uint32_t i = 0; i < 2; ++i)
    if (desc->stride[i])
      buffers[buffer_count++] = (SDL_GPUVertexBufferDescription){
          .slot = i,
          .pitch = desc->stride[i],
          .input_rate = i ? SDL_GPU_VERTEXINPUTRATE_INSTANCE : SDL_GPU_VERTEXINPUTRATE_VERTEX,
      };
  for (uint32_t i = 0; i < GFX_ATTRIBUTES; ++i)
    if (desc->attributes[i].format)
      attributes[attribute_count++] = (SDL_GPUVertexAttribute){
          .location = i,
          .buffer_slot = desc->attributes[i].buffer,
          .format = vertex_format((gfx_vertex_format)desc->attributes[i].format),
          .offset = desc->attributes[i].offset,
      };

  SDL_GPUColorTargetDescription color = {
      .format = texture_format(ctx, desc->color_format),
      .blend_state = {.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                      .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                      .color_blend_op = SDL_GPU_BLENDOP_ADD,
                      .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                      .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                      .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
                      .enable_blend = desc->blend},
  };
  if (desc->alpha_to_coverage)
    color.blend_state = (SDL_GPUColorTargetBlendState){.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
                                                       .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO,
                                                       .color_blend_op = SDL_GPU_BLENDOP_ADD,
                                                       .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO,
                                                       .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO,
                                                       .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
                                                       .enable_blend = true};
  SDL_PropertiesID properties =
      name_properties(ctx, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_NAME_STRING, desc->name);
  SDL_GPUGraphicsPipelineCreateInfo info = {
      .vertex_shader = shader->stages[GFX_VERTEX],
      .fragment_shader = fragment,
      .vertex_input_state = {.vertex_buffer_descriptions = buffers,
                             .num_vertex_buffers = buffer_count,
                             .vertex_attributes = attributes,
                             .num_vertex_attributes = attribute_count},
      .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
      .rasterizer_state = {.cull_mode = cull_mode(desc->cull),
                           .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE,
                           .enable_depth_clip = true},
      .multisample_state = {.sample_count = sample_count(desc->samples),
                            .enable_alpha_to_coverage = desc->alpha_to_coverage},
      .depth_stencil_state = {.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL,
                              .enable_depth_test = desc->depth != GFX_DEPTH_OFF,
                              .enable_depth_write = desc->depth == GFX_DEPTH_TEST_WRITE},
      .target_info = {.color_target_descriptions = &color,
                      .num_color_targets = desc->color_format ? 1 : 0,
                      .depth_stencil_format = texture_format(ctx, desc->depth_format),
                      .has_depth_stencil_target = desc->depth_format != GFX_FORMAT_NONE},
      .props = properties,
  };
  log_capture capture;
  capture_begin(&capture);
  SDL_GPUGraphicsPipeline *gpu = SDL_CreateGPUGraphicsPipeline(ctx->device, &info);
  bool ok = capture_end(&capture, gpu != NULL);
  if (properties) SDL_DestroyProperties(properties);
  if (!ok) {
    if (gpu) SDL_ReleaseGPUGraphicsPipeline(ctx->device, gpu);
    return NULL;
  }
  sdl_pipeline *pipeline = BAS_NEW(ctx->allocator, sdl_pipeline);
  *pipeline = (sdl_pipeline){.gpu = gpu, .slots = {shader->slots[0], shader->slots[1]}};
  return pipeline;
}

static void pipeline_destroy(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_pipeline *pipeline = object;
  SDL_ReleaseGPUGraphicsPipeline(ctx->device, pipeline->gpu);
  BAS_DELETE(ctx->allocator, pipeline);
}

// ---- Windows ----

// SDL finds the right kind of window on every system without being told.
static uint64_t window_flags(void *context) {
  (void)context;
  return 0;
}

static void *window_attach(void *context, SDL_Window *handle, bool vsync) {
  sdl_ctx *ctx = context;
  if (!SDL_ClaimWindowForGPUDevice(ctx->device, handle)) return NULL;
  // Showing an image without waiting for the screen: the newest wins if possible, else it may tear.
  SDL_GPUPresentMode no_wait = SDL_GPU_PRESENTMODE_VSYNC;
  if (SDL_WindowSupportsGPUPresentMode(ctx->device, handle, SDL_GPU_PRESENTMODE_MAILBOX))
    no_wait = SDL_GPU_PRESENTMODE_MAILBOX;
  else if (SDL_WindowSupportsGPUPresentMode(ctx->device, handle, SDL_GPU_PRESENTMODE_IMMEDIATE))
    no_wait = SDL_GPU_PRESENTMODE_IMMEDIATE;
  sdl_window *window = BAS_NEW(ctx->allocator, sdl_window);
  *window = (sdl_window){
      .window = handle, .vsync = vsync, .mode = SDL_GPU_PRESENTMODE_VSYNC, .no_wait_mode = no_wait};
  return window;
}

static void window_detach(void *context, void *object) {
  sdl_ctx *ctx = context;
  sdl_window *window = object;
  // Its command buffer points into what SDL frees here. The frame isn't submitted yet, so the window is shown
  // nothing of it.
  gfx_sdl_show(ctx, window);
  SDL_ReleaseWindowFromGPUDevice(ctx->device, window->window);
  if (window->image) texture_destroy(ctx, window->image);
  BAS_DELETE(ctx->allocator, window);
}

// Makes the window's own image match the screen's.
static bool fit_window_image(sdl_ctx *ctx, sdl_window *window, gfx_format format) {
  if (window->image && window->image_width == window->width && window->image_height == window->height &&
      window->image->format == format)
    return true;
  if (window->image) texture_destroy(ctx, window->image);
  window->image = texture_create(ctx, &(gfx_texture_desc){.width = window->width,
                                                          .height = window->height,
                                                          .format = format,
                                                          .target = true,
                                                          .name = "window"});
  window->image_width = window->width;
  window->image_height = window->height;
  return window->image != NULL;
}

static bool window_acquire(void *context, void *object, bool may_wait, gfx_window_image *out) {
  sdl_ctx *ctx = context;
  sdl_window *window = object;
  SDL_ClearError(); // So that a reason left behind means a real failure.
  if (!ctx->commands) return false;
  // Metal has no images for a window without pixels, but SDL would hand out an empty one. A hidden window is
  // fine: it can have its first picture ready before it is shown.
  int width = 0, height = 0;
  if (SDL_GetWindowFlags(window->window) & SDL_WINDOW_MINIMIZED) return false;
  if (!SDL_GetWindowSizeInPixels(window->window, &width, &height) || width < 1 || height < 1) return false;

  // Only the window that paces the frame waits for the screen. The others show images as they come.
  SDL_GPUPresentMode mode = window->vsync && may_wait ? SDL_GPU_PRESENTMODE_VSYNC : window->no_wait_mode;
  if (mode != window->mode) {
    if (!SDL_SetGPUSwapchainParameters(ctx->device, window->window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode))
      return false;
    window->mode = mode;
  }

  SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(ctx->device);
  if (!commands) return false;
  SDL_GPUTexture *screen = NULL;
  Uint32 width_now = 0, height_now = 0;
  bool ok =
      may_wait
          ? SDL_WaitAndAcquireGPUSwapchainTexture(commands, window->window, &screen, &width_now, &height_now)
          : SDL_AcquireGPUSwapchainTexture(commands, window->window, &screen, &width_now, &height_now);
  if (!ok || !screen) {
    SDL_CancelGPUCommandBuffer(commands);
    if (ok) SDL_ClearError(); // Not ready, which is no error.
    return false;
  }
  SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(ctx->device, window->window);
  bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  if (!bgra && format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM)
    ok = SDL_SetError("The window has a pixel format the engine doesn't know (%d)", (int)format);
  window->width = width_now;
  window->height = height_now;
  if (!ok || !width_now || !height_now || !fit_window_image(ctx, window, bgra ? GFX_BGRA8 : GFX_RGBA8)) {
    SDL_SubmitGPUCommandBuffer(commands); // An acquired image can only be given back.
    return false;
  }
  window->showing = commands;
  window->screen = screen;
  BAS_PUSH(ctx->allocator, &ctx->showing, window);
  *out = (gfx_window_image){
      .texture = window->image, .width = width_now, .height = height_now, .format = window->image->format};
  return true;
}

// ---- Device ----

static void get_caps(void *context, gfx_caps *out) {
  *out = ((sdl_ctx *)context)->caps;
}

static void fill_caps(sdl_ctx *ctx) {
  gfx_caps *caps = &ctx->caps;
  bool metal = (SDL_GetGPUShaderFormats(ctx->device) & SDL_GPU_SHADERFORMAT_MSL) != 0;
  caps->backend = GFX_SDL;
  caps->shader_target = metal ? SPFX_SHADER_TARGET_MSL : SPFX_SHADER_TARGET_SPIRV;
  const char *name = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(ctx->device),
                                           SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown");
  SDL_strlcpy(caps->device_name, name, sizeof caps->device_name);
  // SDL can't be asked for limits. Every Mac that Metal still runs on has these. For Vulkan they are what
  // desktop drivers have in common; the Raspberry Pi's (V3D) is the known exception.
  caps->max_texture_size = metal ? 16384 : SDL_strstr(name, "V3D") ? 4096 : 8192;
  caps->max_texture_layers = metal ? 2048 : 256;
  caps->hdr_target = format_supported(ctx, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,
                                      SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
}

static SDL_GPUDevice *create_device(bool debug, bool hardware_only) {
  SDL_PropertiesID properties = SDL_CreateProperties();
  if (!properties) return NULL;
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, debug);
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_VERBOSE_BOOLEAN, false);
  // Metal never draws in software, so only Vulkan has this.
  SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN,
                         hardware_only);
  // Features gfx.h doesn't offer. Not asking for them lets older devices in.
  static const char *const unused[] = {
      SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN,
      SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN,
      SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN,
      SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN,
  };
  for (int i = 0; i < BAS_COUNT(unused); ++i) SDL_SetBooleanProperty(properties, unused[i], false);
  log_capture capture;
  capture_begin(&capture);
  SDL_GPUDevice *device = SDL_CreateGPUDeviceWithProperties(properties);
  // A driver may complain in the log and still work, so only the missing device counts.
  capture_end(&capture, device != NULL);
  SDL_DestroyProperties(properties);
  return device;
}

static bool create_samplers(sdl_ctx *ctx) {
  for (int linear = 0; linear < 2; ++linear)
    for (int repeat = 0; repeat < 2; ++repeat) {
      SDL_GPUFilter filter = linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
      SDL_GPUSamplerAddressMode edge =
          repeat ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
      ctx->samplers[linear][repeat] =
          SDL_CreateGPUSampler(ctx->device, &(SDL_GPUSamplerCreateInfo){.min_filter = filter,
                                                                        .mag_filter = filter,
                                                                        .address_mode_u = edge,
                                                                        .address_mode_v = edge,
                                                                        .address_mode_w = edge});
      if (!ctx->samplers[linear][repeat]) return false;
    }
  // Depth is reversed, so what is lit lies at or above the stored depth.
  SDL_GPUSamplerAddressMode clamp = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  ctx->shadow_sampler =
      SDL_CreateGPUSampler(ctx->device, &(SDL_GPUSamplerCreateInfo){
                                            .min_filter = SDL_GPU_FILTER_LINEAR,
                                            .mag_filter = SDL_GPU_FILTER_LINEAR,
                                            .address_mode_u = clamp,
                                            .address_mode_v = clamp,
                                            .address_mode_w = clamp,
                                            .compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL,
                                            .enable_compare = true,
                                        });
  return ctx->shadow_sampler != NULL;
}

// The textures behind declared slots nobody set: white, or a shadow map in which nothing casts a shadow.
static bool create_dummies(sdl_ctx *ctx) {
  static const uint8_t white[4] = {255, 255, 255, 255};
  for (int kind = SPFX_SHADER_TEXTURE_2D; kind <= SPFX_SHADER_TEXTURE_2D_ARRAY; ++kind) {
    gfx_texture_desc desc = {.width = 1,
                             .height = 1,
                             .layers = kind == SPFX_SHADER_TEXTURE_2D_ARRAY,
                             .format = GFX_RGBA8,
                             .name = "unset texture"};
    ctx->dummies[kind] = texture_create(ctx, &desc);
    if (!ctx->dummies[kind]) return false;
    if (!texture_write(ctx, ctx->dummies[kind], &(gfx_region){.width = 1, .height = 1}, white)) return false;
  }
  ctx->dummies[SPFX_SHADER_TEXTURE_UNUSED] = ctx->dummies[SPFX_SHADER_TEXTURE_2D];

  sdl_texture *shadow = BAS_NEW(ctx->allocator, sdl_texture);
  shadow->format = GFX_DEPTH;
  shadow->gpu = SDL_CreateGPUTexture(
      ctx->device, &(SDL_GPUTextureCreateInfo){.format = ctx->depth_format,
                                               .usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                                                        SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                               .width = 1,
                                               .height = 1,
                                               .layer_count_or_depth = 1,
                                               .num_levels = 1});
  if (!shadow->gpu) {
    BAS_DELETE(ctx->allocator, shadow);
    return false;
  }
  ctx->dummies[SPFX_SHADER_TEXTURE_2D_SHADOW] = shadow;
  SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(ctx->device);
  if (!commands) return false;
  SDL_GPURenderPass *pass =
      SDL_BeginGPURenderPass(commands, NULL, 0,
                             &(SDL_GPUDepthStencilTargetInfo){.texture = shadow->gpu,
                                                              .clear_depth = 0,
                                                              .load_op = SDL_GPU_LOADOP_CLEAR,
                                                              .store_op = SDL_GPU_STOREOP_STORE,
                                                              .stencil_load_op = SDL_GPU_LOADOP_DONT_CARE,
                                                              .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE});
  if (pass) SDL_EndGPURenderPass(pass);
  return SDL_SubmitGPUCommandBuffer(commands) && pass;
}

static void destroy(void *context) {
  sdl_ctx *ctx = context;
  if (ctx->device) {
    if (ctx->copy) SDL_EndGPUCopyPass(ctx->copy);
    if (ctx->commands) SDL_SubmitGPUCommandBuffer(ctx->commands);
    SDL_WaitForGPUIdle(ctx->device);
    for (int i = 0; i < BAS_COUNT(ctx->fences); ++i)
      if (ctx->fences[i]) SDL_ReleaseGPUFence(ctx->device, ctx->fences[i]);
    for (int kind = SPFX_SHADER_TEXTURE_2D; kind < GFX_SDL_KINDS; ++kind)
      if (ctx->dummies[kind]) texture_destroy(ctx, ctx->dummies[kind]);
    for (int i = 0; i < 4; ++i)
      if (ctx->samplers[i / 2][i % 2]) SDL_ReleaseGPUSampler(ctx->device, ctx->samplers[i / 2][i % 2]);
    if (ctx->shadow_sampler) SDL_ReleaseGPUSampler(ctx->device, ctx->shadow_sampler);
    if (ctx->empty_fragment) SDL_ReleaseGPUShader(ctx->device, ctx->empty_fragment);
    if (ctx->staging) SDL_ReleaseGPUTransferBuffer(ctx->device, ctx->staging);
    SDL_DestroyGPUDevice(ctx->device);
  }
  BAS_ARRAY_FREE(ctx->allocator, &ctx->showing);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  BAS_DELETE(ctx->allocator, ctx);
}

static const gfx_ops ops_table = {
    .destroy = destroy,
    .get_caps = get_caps,
    .window_flags = window_flags,
    .window_attach = window_attach,
    .window_detach = window_detach,
    .window_acquire = window_acquire,
    .buffer_create = buffer_create,
    .buffer_destroy = gfx_sdl_buffer_destroy,
    .buffer_write = buffer_write,
    .texture_create = texture_create,
    .texture_destroy = texture_destroy,
    .texture_write = texture_write,
    .shader_create = shader_create,
    .shader_destroy = shader_destroy,
    .pipeline_create = pipeline_create,
    .pipeline_destroy = pipeline_destroy,
    .stream_create = gfx_sdl_stream_create,
    .stream_destroy = gfx_sdl_buffer_destroy,
    .stream_map = gfx_sdl_stream_map,
    .stream_flush = gfx_sdl_stream_flush,
    .frame_begin = gfx_sdl_frame_begin,
    .frame_end = gfx_sdl_frame_end,
    .pass_begin = gfx_sdl_pass_begin,
    .pass_end = gfx_sdl_pass_end,
    .viewport = gfx_sdl_viewport,
    .scissor = gfx_sdl_scissor,
    .uniforms = gfx_sdl_uniforms,
    .draw = gfx_sdl_draw,
    .readback_request = gfx_sdl_readback_request,
    .readback_poll = gfx_sdl_readback_poll,
    .readback_release = gfx_sdl_readback_release,
    .wait_idle = gfx_sdl_wait_idle,
};

// 4 where every format that may have several samples can have them.
static uint32_t find_samples(const sdl_ctx *ctx) {
  const gfx_format formats[] = {GFX_RGBA8, GFX_DEPTH, GFX_RGBA16F};
  for (int i = 0; i < BAS_COUNT(formats); ++i) {
    if (formats[i] == GFX_RGBA16F && !ctx->caps.hdr_target) continue;
    if (!SDL_GPUTextureSupportsSampleCount(ctx->device, texture_format(ctx, formats[i]),
                                           SDL_GPU_SAMPLECOUNT_4))
      return 1;
  }
  return 4;
}

static bool set_up(sdl_ctx *ctx, bool hardware_only) {
  ctx->device = create_device(ctx->debug, hardware_only);
  if (!ctx->device || !SDL_SetGPUAllowedFramesInFlight(ctx->device, GFX_FRAMES_IN_FLIGHT)) return false;
  fill_caps(ctx);
  // Every Vulkan device has one of the two.
  bool full = format_supported(ctx, SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
                               SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
  ctx->depth_format = full ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT : SDL_GPU_TEXTUREFORMAT_D24_UNORM;
  ctx->caps.samples = find_samples(ctx);
  ctx->staging = gfx_sdl_transfer_buffer(ctx, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, STAGING_BYTES);
  return ctx->staging && create_samplers(ctx) && create_dummies(ctx);
}

void *gfx_sdl_open(const gfx_desc *desc, bool hardware_only, const gfx_ops **ops) {
  // SDL looks for graphics drivers through its video system. Tools have no window, so nobody else starts it.
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return NULL;
  spfx_allocator allocator = bas_allocator_or_default(desc->allocator);
  sdl_ctx *ctx = BAS_NEW(allocator, sdl_ctx);
  ctx->allocator = allocator;
  ctx->debug = desc->debug;
  if (!set_up(ctx, hardware_only)) {
    char reason[2048];
    SDL_strlcpy(reason, SDL_GetError(), sizeof reason);
    destroy(ctx);
    SDL_SetError("%s", reason);
    return NULL;
  }
  *ops = &ops_table;
  return ctx;
}
