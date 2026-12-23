// What the files of the OpenGL backend share. Nothing else includes it.
//
//   gl.c           the context, windows, limits and error checks
//   gl_resource.c  buffers, textures, shaders and pipelines
//   gl_draw.c      frames, streams, passes, draws and readback
//
// Images are kept top row first. The shader cooker flips clip space vertically and moves depth to GL's range,
// so viewport, scissor, fragment position, texture coordinates and readback need no change here. The picture
// is therefore mirrored in GL's own window coordinates: front faces are clockwise, and the copy to the window
// is flipped.
#ifndef GFX_GL_DEVICE_H
#define GFX_GL_DEVICE_H

#include <SDL3/SDL.h>

#include "gfx/gfx_backend.h"
#include "gfx/gl_api.h"

// Fragment slot n is texture unit n, vertex slot n comes after them. ES 3.0 promises exactly these 32 units.
#define GL_VERTEX_UNITS SPFX_SHADER_MAX_TEXTURES

// A static buffer, or a stream with one region per frame in flight.
typedef struct gl_buffer {
  GLuint name;
  uint32_t region; // Bytes per frame of a stream, 0 for a static buffer.
} gl_buffer;

typedef struct gl_texture {
  uint64_t serial; // Never used twice, unlike GL's names.
  GLuint name;
  GLenum target;
  gfx_format format;
  uint32_t width, height, layers;
  uint32_t samples;           // More than 1: `name` is a renderbuffer, which only framebuffers can use.
  GLuint framebuffer;         // Draws into this texture, or reads it. 0 until needed.
  uint64_t framebuffer_depth; // Serial of the depth texture attached to it, or 0.
} gl_texture;

// A linked program. Pipelines keep it alive.
typedef struct gl_shader {
  GLuint program;
  int references;
  uint8_t kinds[2][SPFX_SHADER_MAX_TEXTURES]; // [stage][slot], spfx_shader_texture_kind
} gl_shader;

typedef struct gl_pipeline {
  gl_shader *shader;
  gfx_pipeline_desc desc;
  uint32_t attributes; // One bit per location in use.
} gl_pipeline;

typedef struct gl_window {
  SDL_Window *window;
  bool vsync;
  bool acquired; // This frame shows it.
  bool paces;    // This frame's swap may wait for the display.
  gl_texture *image;
} gl_window;

typedef struct gl_readback {
  GLuint buffer;
  GLsync fence;
  size_t bytes;
  uint8_t *pixels; // Set once they have arrived.
} gl_readback;

typedef struct gl_device {
  gl_api api;
  spfx_allocator allocator;
  spfx_diag_sink diag;
  bool es, debug, lost;
  gfx_caps caps;
  SDL_Window *home; // Hidden. Owns the context when no other window does.
  SDL_GLContext context;
  int interval; // Swap interval of the current window, -1 if unknown.
  BAS_ARRAY(gl_window *) windows;

  uint64_t next_serial;
  GLuint vertex_array;
  GLuint samplers[2][2]; // [linear][repeat]
  GLuint shadow_sampler;
  // By spfx_shader_texture_kind: what a declared slot reads if nobody set it. White, or a shadow map in which
  // nothing casts a shadow.
  gl_texture *dummies[SPFX_SHADER_TEXTURE_2D_SHADOW + 1];

  // What a creation inside a pass has to put back.
  GLuint program, framebuffer;
  GLuint first_unit[2]; // The 2D and the array texture on unit 0, which uploads borrow.

  uint32_t frame; // Index of the current region, below GFX_FRAMES_IN_FLIGHT.
  GLsync fences[GFX_FRAMES_IN_FLIGHT];

  // Uniform data goes into buffers with one region per frame. Another buffer is added when a frame needs
  // more.
  BAS_ARRAY(GLuint) uniform_buffers;
  int uniform_buffer;
  uint32_t uniform_offset, uniform_alignment;
  GLuint unset_uniforms;

  bool drop_depth;             // The pass doesn't keep its depth.
  const gl_texture *resolve;   // Receives the pass's samples when it ends, or NULL.
  uint32_t enabled_attributes; // One bit per location.
  struct {
    GLuint buffer;
    size_t offset;
  } vertices[2]; // What the attributes point at.

  GLenum reported_error;
  const char *reported_doing;
} gl_device;

// ---- gl.c ----

// Makes sure our context is current, whatever other code did meanwhile. False once the context is unusable.
bool gfx_gl_enter(gl_device *gl);
// Files every pending GL error in debug mode, once per place. Free of GL calls otherwise.
void gfx_gl_check(gl_device *gl, const char *doing);
// For creations, in release too: forget earlier errors, then ask whether the calls since worked. False leaves
// the reason in SDL_GetError().
void gfx_gl_forget_errors(gl_device *gl);
bool gfx_gl_succeeded(gl_device *gl);
// True once the driver says that the context is gone, and from then on.
bool gfx_gl_check_lost(gl_device *gl);
// Whether a window in this state can take a picture. If not, frames leave it out.
bool gfx_gl_window_visible(SDL_WindowFlags flags, int width, int height);
// Copies the images of all acquired windows to the screen.
void gfx_gl_present(gl_device *gl);

// ---- gl_resource.c ----

void *gfx_gl_buffer_create(void *ctx, const gfx_buffer_desc *desc);
void gfx_gl_buffer_destroy(void *ctx, void *buffer);
bool gfx_gl_buffer_write(void *ctx, void *buffer, uint32_t offset, const void *data, uint32_t bytes);
void *gfx_gl_stream_create(void *ctx, uint32_t capacity, bool index);
void *gfx_gl_texture_create(void *ctx, const gfx_texture_desc *desc);
void gfx_gl_texture_destroy(void *ctx, void *texture);
bool gfx_gl_texture_write(void *ctx, void *texture, const gfx_region *region, const void *pixels);
// The framebuffer that has this texture as its only colour or depth attachment, or 0 with the reason in
// SDL_GetError(). A colour texture's one may also hold the depth texture of its last pass.
GLuint gfx_gl_texture_framebuffer(gl_device *gl, gl_texture *texture);
// Attaches a texture to the framebuffer that is bound, or with NULL takes away what is there.
void gfx_gl_attach(gl_device *gl, GLenum attachment, const gl_texture *texture);
void *gfx_gl_shader_create(void *ctx, const gfx_shader_desc *desc);
void gfx_gl_shader_destroy(void *ctx, void *shader);
void *gfx_gl_pipeline_create(void *ctx, const gfx_pipeline_desc *desc, void *shader);
void gfx_gl_pipeline_destroy(void *ctx, void *pipeline);
// A GL buffer with undefined content, or 0 with the reason in SDL_GetError().
GLuint gfx_gl_new_buffer(gl_device *gl, size_t bytes, GLenum usage);

// ---- gl_draw.c ----

void *gfx_gl_stream_map(void *ctx, void *stream);
uint32_t gfx_gl_stream_flush(void *ctx, void *stream, uint32_t from, uint32_t to);
bool gfx_gl_frame_begin(void *ctx);
bool gfx_gl_frame_end(void *ctx);
void gfx_gl_pass_begin(void *ctx, const gfx_pass_desc *desc, void *color, void *depth, void *resolve);
void gfx_gl_pass_end(void *ctx);
void gfx_gl_viewport(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height);
void gfx_gl_scissor(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height);
void gfx_gl_uniforms(void *ctx, uint32_t slot, const void *data, uint32_t bytes);
void gfx_gl_draw(void *ctx, const gfx_draw_state *state, uint32_t first_index, uint32_t index_count,
                 uint32_t instance_count);
void *gfx_gl_readback_request(void *ctx, void *texture, uint32_t width, uint32_t height);
const uint8_t *gfx_gl_readback_poll(void *ctx, void *readback);
void gfx_gl_readback_release(void *ctx, void *readback);
void gfx_gl_wait_idle(void *ctx);

#endif
