// The private graphics layer: one small explicit API over two backends, SDL's GPU API (Vulkan, Metal) and our
// OpenGL backend (4.1 core, ES 3.0, WebGL 2). Includes base and platform only.
//
// Conventions, identical on every backend. The GL backend adapts; callers never branch on the backend.
//   Clip space   +X right, +Y up, Z 0..1. Depth is reversed: 1 is near, clear to 0, nearer is greater.
//   Images       row 0 is the top of the picture; uv (0,0) is its top-left corner.
//   Pixels       viewport, scissor, fragment position and readback: origin top-left, +Y down.
//   Winding      front faces are counter-clockwise as seen on screen.
//   Never used   compute, storage buffers, bindless, base instance, base vertex, vertex or instance IDs.
//
// One device serves every window and world. All calls belong to the thread that created it. Handles are
// bas_slots handles; zero is none. A dead handle files one diagnostic and does nothing. A zeroed descriptor
// field means none or default. The same mistake with the same resource is reported once.
#ifndef GFX_GFX_H
#define GFX_GFX_H

#include <spfx/shader_format.h>

#include "base/base.h"

typedef struct SDL_Window SDL_Window; // Windows belong to the app module.
typedef struct gfx_device gfx_device;

typedef struct gfx_buffer {
  uint64_t id;
} gfx_buffer;
typedef struct gfx_texture {
  uint64_t id;
} gfx_texture;
typedef struct gfx_shader {
  uint64_t id;
} gfx_shader;
typedef struct gfx_pipeline {
  uint64_t id;
} gfx_pipeline;
typedef struct gfx_readback {
  uint64_t id;
} gfx_readback;

#define GFX_FRAMES_IN_FLIGHT 2u
#define GFX_ATTRIBUTES       16u

typedef enum gfx_backend {
  GFX_AUTO = 0, // SDL GPU, else OpenGL.
  GFX_SDL,
  GFX_GL,  // 4.1 core.
  GFX_GLES // 3.0, and WebGL 2 on the web.
} gfx_backend;

typedef enum gfx_format {
  GFX_FORMAT_NONE = 0,
  GFX_RGBA8,      // The 2D canvas, offscreen targets, normal maps.
  GFX_RGBA8_SRGB, // Colour images: decoded to linear when sampled, encoded when drawn into.
  GFX_BGRA8,      // Window images on some systems. Never created by callers.
  GFX_R8,         // Glyph and mask atlases.
  GFX_RGBA16F,    // The HDR 3D scene.
  GFX_RGBA32F,    // Data textures: texel fetch only, always sampled nearest.
  GFX_DEPTH       // Scene depth: 32-bit float, else 24-bit. Not sampled.
} gfx_format;

typedef struct gfx_desc {
  gfx_backend backend;
  bool debug;               // Driver validation and object names.
  spfx_allocator allocator; // Zero is the C heap.
  spfx_diag_sink diag;
} gfx_desc;

// What differs between devices. Everything not listed is guaranteed.
typedef struct gfx_caps {
  gfx_backend backend;              // Never GFX_AUTO.
  spfx_shader_target shader_target; // Which code of a container this device loads.
  uint32_t max_texture_size;        // At least 2048.
  uint32_t max_texture_layers;      // At least 256.
  bool hdr_target;                  // False only on ES and WebGL without float colour buffers.
  uint32_t samples;                 // Of a multisampled target: 4, or 1 on cards that can't do it.
  bool software;                    // The processor draws: slow, and blended colours are less exact.
  char device_name[128];
} gfx_caps;

// Counters of the last finished frame. Tests assert budgets on these.
typedef struct gfx_stats {
  uint32_t passes, draws, instances;
  uint32_t pipelines_created; // Above 0 during play means a possible hitch.
  uint64_t uploaded_bytes; // What a stream repeats from the last frame may not count, as nothing is copied.
  float gpu_wait_ms;
} gfx_stats;

// ---- Device ----

// Creates the device without a window. NULL, with a diagnostic naming what was tried.
gfx_device *gfx_create(const gfx_desc *desc);
// Waits for the GPU and frees everything. NULL is ignored.
void gfx_destroy(gfx_device *gfx);
const gfx_caps *gfx_get_caps(const gfx_device *gfx);
gfx_stats gfx_get_stats(const gfx_device *gfx);
// True once the device or context is gone. Every later call is then a safe no-op.
bool gfx_lost(const gfx_device *gfx);
// Blocks until the GPU is idle. Tests and shutdown only; does nothing on the web.
void gfx_wait_idle(gfx_device *gfx);

// ---- Windows ----

// The SDL window flags the app module must create windows with for this device.
uint64_t gfx_window_flags(const gfx_device *gfx);
// The first window attached with vsync paces the frame. Others never add a second wait.
bool gfx_window_attach(gfx_device *gfx, SDL_Window *window, bool vsync);
// Outside a pass, and before the window is destroyed. This frame's image of it is dead afterwards.
void gfx_window_detach(gfx_device *gfx, SDL_Window *window);
// This frame's image of a window, sized to its pixels. It can only be a pass's colour target, its old content
// is undefined until cleared, and it is shown at frame end. Zero when minimised or not ready: skip the window
// this frame. Call inside a frame, at most once per window.
gfx_texture gfx_window_acquire(gfx_device *gfx, SDL_Window *window, uint32_t *width, uint32_t *height);

// ---- Resources ----

typedef struct gfx_buffer_desc {
  uint32_t bytes;
  bool index; // A buffer holds vertices or indices, never both.
  const char *name;
} gfx_buffer_desc;

typedef struct gfx_texture_desc {
  uint32_t width, height;
  uint32_t layers; // 0 is a plain 2D texture, 1 or more a 2D array.
  gfx_format format;
  bool target; // Can be rendered into. Only without layers, and never RGBA32F.
  // Per pixel. 0 is 1; caps.samples gives smooth edges. More than 1 is for targets in RGBA8, RGBA16F and
  // DEPTH, which can then only be drawn into: see gfx_pass_desc.resolve. Not RGBA8_SRGB, because some OpenGL
  // drivers average its encoded values instead of the light.
  uint32_t samples;
  const char *name;
} gfx_texture_desc;

typedef struct gfx_region {
  uint32_t x, y;
  uint32_t width, height; // 0 is the rest of the layer.
  uint32_t layer;
  bool discard; // The rest of the texture may become undefined. For rewrites every frame.
} gfx_region;

typedef struct gfx_stage_code {
  const void *code; // Borrowed until the shader is destroyed, so that it can be rebuilt.
  uint32_t bytes;
  uint8_t uniform_count, texture_count;
  uint8_t texture_kinds[SPFX_SHADER_MAX_TEXTURES]; // spfx_shader_texture_kind
} gfx_stage_code;

typedef struct gfx_shader_desc {
  gfx_stage_code vertex;
  gfx_stage_code fragment; // code NULL: depth only.
  const char *name;
} gfx_shader_desc;

typedef enum gfx_vertex_format {
  GFX_VERTEX_NONE = 0, // Location unused.
  GFX_FLOAT2,
  GFX_FLOAT3,
  GFX_FLOAT4,
  GFX_UBYTE4_NORM,
  GFX_BYTE4_NORM,
  GFX_USHORT2, // Unsigned integers in the shader.
  GFX_USHORT4,
  GFX_UINT
} gfx_vertex_format;

typedef struct gfx_attribute {
  uint8_t format; // gfx_vertex_format
  uint8_t buffer; // 0 advances per vertex, 1 per instance.
  uint16_t offset;
} gfx_attribute;

typedef enum gfx_depth {
  GFX_DEPTH_OFF = 0,
  GFX_DEPTH_TEST_WRITE, // Passes if greater or equal, and writes.
  GFX_DEPTH_TEST        // Passes if greater or equal.
} gfx_depth;

typedef enum gfx_cull { GFX_CULL_BACK = 0, GFX_CULL_NONE, GFX_CULL_FRONT } gfx_cull;

typedef struct gfx_pipeline_desc {
  gfx_shader shader;
  gfx_attribute attributes[GFX_ATTRIBUTES]; // The index is the shader location.
  uint16_t stride[2];                       // Per vertex, per instance. Multiples of 4, like the offsets.
  gfx_format color_format;                  // NONE: depth only.
  gfx_format depth_format;                  // NONE: the pass has no depth.
  gfx_depth depth;
  gfx_cull cull;
  bool blend;       // Premultiplied alpha: ONE, ONE_MINUS_SRC_ALPHA. An output alpha of 0 adds.
  uint32_t samples; // Those of the targets. 0 is 1.
  // The output's alpha says how much of the pixel is covered, and that share of its samples is drawn. Their
  // alpha becomes 0, whatever the output says. Needs samples and a colour target, and excludes blend.
  bool alpha_to_coverage;
  const char *name;
} gfx_pipeline_desc;

gfx_buffer gfx_buffer_create(gfx_device *gfx, const gfx_buffer_desc *desc);
// Destroying is always safe: the release waits for the GPU. The same holds for every resource.
void gfx_buffer_destroy(gfx_device *gfx, gfx_buffer buffer);
// Copies data in. Allowed while loading or inside a frame, never inside a pass. The offset is a multiple of
// 4, and so is the length unless it reaches the buffer's end.
bool gfx_buffer_write(gfx_device *gfx, gfx_buffer buffer, uint32_t offset, const void *data, uint32_t bytes);

gfx_texture gfx_texture_create(gfx_device *gfx, const gfx_texture_desc *desc);
void gfx_texture_destroy(gfx_device *gfx, gfx_texture texture);
// Tightly packed rows, top row first. Same timing rule as gfx_buffer_write.
bool gfx_texture_write(gfx_device *gfx, gfx_texture texture, const gfx_region *region, const void *pixels,
                       size_t bytes);
// What a texture was made with. Window images report their size and format.
bool gfx_texture_info(gfx_device *gfx, gfx_texture texture, gfx_texture_desc *out);

gfx_shader gfx_shader_create(gfx_device *gfx, const gfx_shader_desc *desc);
void gfx_shader_destroy(gfx_device *gfx, gfx_shader shader);
// The driver may take milliseconds: call while loading, never per draw.
gfx_pipeline gfx_pipeline_create(gfx_device *gfx, const gfx_pipeline_desc *desc);
void gfx_pipeline_destroy(gfx_device *gfx, gfx_pipeline pipeline);

// ---- Shader containers: the parser of spfx/shader_format.h. The input is hostile. ----

typedef struct gfx_container {
  const uint8_t *bytes; // Borrowed.
  size_t size;
} gfx_container;

// Checks the whole container once. False, with a diagnostic, if anything is out of range.
bool gfx_container_open(const void *bytes, size_t size, spfx_diag_sink diag, gfx_container *out);
// Fills `out` with one variant in one language. False if the container has no such variant.
bool gfx_container_variant(const gfx_container *container, spfx_shader_geometry geometry,
                           spfx_shader_pass pass, uint32_t flags, spfx_shader_target target,
                           gfx_shader_desc *out);
// ---- Frames and passes ----

// Waits while GFX_FRAMES_IN_FLIGHT frames are unfinished (the web paces itself). False if lost.
bool gfx_frame_begin(gfx_device *gfx);
// Submits, and shows every acquired window. False means the device is now lost.
bool gfx_frame_end(gfx_device *gfx);

typedef struct gfx_slice {
  gfx_buffer buffer;
  uint32_t offset;
} gfx_slice;

// Write-only memory for this frame's vertices, instances or indices, aligned to 16. Only inside a frame and
// outside a pass. Fill it before the next gfx_pass_begin; never read it back. NULL if lost. A steady frame
// allocates nothing.
void *gfx_stream(gfx_device *gfx, bool index, uint32_t bytes, gfx_slice *out);

typedef enum gfx_load { GFX_LOAD_CLEAR = 0, GFX_LOAD_KEEP, GFX_LOAD_DISCARD } gfx_load;

typedef struct gfx_pass_desc {
  gfx_texture color; // Zero: depth only.
  gfx_texture depth; // Zero: none.
  // Receives the average of each pixel's samples when the pass ends. Needed exactly when `color` has several,
  // whose own content is then lost, so it can't be loaded with GFX_LOAD_KEEP. Same size and format.
  gfx_texture resolve;
  gfx_load color_load, depth_load;
  float clear_color[4]; // What a shader would output: linear for sRGB and float targets.
  float clear_depth;    // 0 is the far plane.
  bool keep_depth;      // Store depth after the pass.
  const char *name;     // Debug group.
} gfx_pass_desc;

// Passes do not nest. Viewport and scissor start as the whole target; bindings start empty.
void gfx_pass_begin(gfx_device *gfx, const gfx_pass_desc *desc);
void gfx_pass_end(gfx_device *gfx);
// The viewport lies inside the target, or draws are skipped with a diagnostic. The scissor is clipped to it.
void gfx_viewport(gfx_device *gfx, int32_t x, int32_t y, uint32_t width, uint32_t height);
void gfx_scissor(gfx_device *gfx, int32_t x, int32_t y, uint32_t width, uint32_t height);

typedef enum gfx_stage { GFX_VERTEX = 0, GFX_FRAGMENT = 1 } gfx_stage;

// A value, not an object. Zero is nearest and clamped.
typedef struct gfx_sampler {
  bool linear;
  bool repeat;
} gfx_sampler;

// Redundant binds are dropped, so callers never track state.
void gfx_set_pipeline(gfx_device *gfx, gfx_pipeline pipeline);
// Buffer 0 or 1. The offset is a multiple of 4.
void gfx_set_vertices(gfx_device *gfx, uint32_t buffer, gfx_slice slice);
// wide: 32-bit. The offset is a multiple of the index size.
void gfx_set_indices(gfx_device *gfx, gfx_slice slice, bool wide);
// A declared slot left unset reads a dummy of the right shape. A texture the current pass renders into is
// refused.
void gfx_set_texture(gfx_device *gfx, gfx_stage stage, uint32_t slot, gfx_texture texture,
                     gfx_sampler sampler);
// std140 data for one slot, seen by both stages, kept until set again or the frame ends. More than
// SPFX_SHADER_MAX_UNIFORM_BYTES is refused on every backend.
void gfx_set_uniforms(gfx_device *gfx, uint32_t slot, const void *data, uint32_t bytes);
// The only draw: indexed triangles. Instance data starts where buffer 1 was bound. Skipped, with a
// diagnostic, while something the pipeline needs is unset or was refused.
void gfx_draw(gfx_device *gfx, uint32_t first_index, uint32_t index_count, uint32_t instance_count);

// ---- Readback ----

// Queues a copy of an RGBA8 texture (not a window image). Inside a frame, outside a pass.
gfx_readback gfx_readback_request(gfx_device *gfx, gfx_texture texture);
// NULL until the pixels arrive; then tight RGBA8 rows, top first, valid until release.
const uint8_t *gfx_readback_poll(gfx_device *gfx, gfx_readback readback, uint32_t *width, uint32_t *height);
void gfx_readback_release(gfx_device *gfx, gfx_readback readback);

#endif
