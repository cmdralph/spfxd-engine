// Buffers, textures, shaders and pipelines of the OpenGL backend. All of them may be created inside a pass,
// so each creation puts back the bindings a pass relies on.
#include <stdio.h>

#include "gfx/gl_device.h"

// ---- Buffers ----

GLuint gfx_gl_new_buffer(gl_device *gl, size_t bytes, GLenum usage) {
  GLuint name = 0;
  if (!gfx_gl_enter(gl)) return 0;
  gfx_gl_forget_errors(gl);
  gl->api.GenBuffers(1, &name);
  // This target belongs to no vertex array and no draw, so using it for every upload disturbs nothing.
  gl->api.BindBuffer(GL_COPY_WRITE_BUFFER, name);
  gl->api.BufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)bytes, NULL, usage);
  if (gfx_gl_succeeded(gl)) return name;
  gl->api.DeleteBuffers(1, &name);
  return 0;
}

static gl_buffer *create_buffer(gl_device *gl, size_t bytes, uint32_t region, GLenum usage) {
  GLuint name = gfx_gl_new_buffer(gl, bytes, usage);
  if (!name) return NULL;
  gl_buffer *b = BAS_NEW(gl->allocator, gl_buffer);
  *b = (gl_buffer){name, region};
  return b;
}

void *gfx_gl_buffer_create(void *ctx, const gfx_buffer_desc *desc) {
  return create_buffer(ctx, desc->bytes, 0, GL_STATIC_DRAW);
}

void *gfx_gl_stream_create(void *ctx, uint32_t capacity, bool index) {
  (void)index; // GL learns that from the first bind.
  return create_buffer(ctx, (size_t)capacity * GFX_FRAMES_IN_FLIGHT, capacity, GL_STREAM_DRAW);
}

void gfx_gl_buffer_destroy(void *ctx, void *buffer) {
  gl_device *gl = ctx;
  gl_buffer *b = buffer;
  // The driver keeps the memory until the GPU has finished with it. The same goes for textures.
  if (gfx_gl_enter(gl)) gl->api.DeleteBuffers(1, &b->name);
  BAS_DELETE(gl->allocator, b);
}

bool gfx_gl_buffer_write(void *ctx, void *buffer, uint32_t offset, const void *data, uint32_t bytes) {
  gl_device *gl = ctx;
  gl_buffer *b = buffer;
  if (!gfx_gl_enter(gl)) return false;
  gl->api.BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
  gl->api.BufferSubData(GL_COPY_WRITE_BUFFER, offset, bytes, data);
  gfx_gl_check(gl, "writing to a buffer");
  return true;
}

// ---- Textures ----

typedef struct format_info {
  GLint internal;
  GLenum format, type;
} format_info;

static format_info format_of(gfx_format format) {
  switch (format) {
  case GFX_RGBA8: return (format_info){GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE};
  case GFX_RGBA8_SRGB: return (format_info){GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE};
  case GFX_R8: return (format_info){GL_R8, GL_RED, GL_UNSIGNED_BYTE};
  case GFX_RGBA16F: return (format_info){GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT};
  case GFX_RGBA32F: return (format_info){GL_RGBA32F, GL_RGBA, GL_FLOAT};
  case GFX_DEPTH: return (format_info){GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT};
  case GFX_BGRA8: // A window format of other backends.
  case GFX_FORMAT_NONE: break;
  }
  return (format_info){0};
}

// Uploads borrow unit 0, which a pass may be using.
static void borrow_unit(gl_device *gl, const gl_texture *t) {
  gl->api.ActiveTexture(GL_TEXTURE0);
  gl->api.BindTexture(t->target, t->name);
}

static void return_unit(gl_device *gl, const gl_texture *t) {
  gl->api.BindTexture(t->target, gl->first_unit[t->target == GL_TEXTURE_2D_ARRAY]);
}

// Gives a borrowed texture new memory with undefined content. Draws that still read the old memory keep it.
static void allocate_texture(gl_device *gl, const gl_texture *t) {
  format_info info = format_of(t->format);
  GLsizei width = (GLsizei)t->width, height = (GLsizei)t->height;
  if (t->target == GL_TEXTURE_2D_ARRAY)
    gl->api.TexImage3D(t->target, 0, info.internal, width, height, (GLsizei)t->layers, 0, info.format,
                       info.type, NULL);
  else
    gl->api.TexImage2D(t->target, 0, info.internal, width, height, 0, info.format, info.type, NULL);
}

static void allocate_first(gl_device *gl, gl_texture *t) {
  gl->api.GenTextures(1, &t->name);
  borrow_unit(gl, t);
  allocate_texture(gl, t);
  // Without mip levels a texture only counts as complete if it says so. The filters come from samplers.
  gl->api.TexParameteri(t->target, GL_TEXTURE_BASE_LEVEL, 0);
  gl->api.TexParameteri(t->target, GL_TEXTURE_MAX_LEVEL, 0);
  gl->api.TexParameteri(t->target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  gl->api.TexParameteri(t->target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  return_unit(gl, t);
}

// ES 3.0 has no multisampled textures, only renderbuffers. Nothing reads them, so they do everywhere.
static void allocate_samples(gl_device *gl, gl_texture *t) {
  gl->api.GenRenderbuffers(1, &t->name);
  gl->api.BindRenderbuffer(GL_RENDERBUFFER, t->name);
  gl->api.RenderbufferStorageMultisample(GL_RENDERBUFFER, (GLsizei)t->samples,
                                         (GLenum)format_of(t->format).internal, (GLsizei)t->width,
                                         (GLsizei)t->height);
  gl->api.BindRenderbuffer(GL_RENDERBUFFER, 0);
}

void *gfx_gl_texture_create(void *ctx, const gfx_texture_desc *desc) {
  gl_device *gl = ctx;
  if (!gfx_gl_enter(gl)) return NULL;
  gfx_gl_forget_errors(gl);
  gl_texture *t = BAS_NEW(gl->allocator, gl_texture);
  *t = (gl_texture){
      .serial = ++gl->next_serial,
      .target = desc->layers ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D,
      .format = desc->format,
      .width = desc->width,
      .height = desc->height,
      .layers = desc->layers,
      .samples = desc->samples,
  };
  if (t->samples > 1)
    allocate_samples(gl, t);
  else
    allocate_first(gl, t);
  if (gfx_gl_succeeded(gl) && (!desc->target || gfx_gl_texture_framebuffer(gl, t))) return t;
  gfx_gl_texture_destroy(gl, t);
  return NULL;
}

void gfx_gl_texture_destroy(void *ctx, void *texture) {
  gl_device *gl = ctx;
  gl_texture *t = texture;
  if (gfx_gl_enter(gl)) {
    if (t->framebuffer) gl->api.DeleteFramebuffers(1, &t->framebuffer);
    if (gl->framebuffer == t->framebuffer) gl->framebuffer = 0;
    GLuint *first = &gl->first_unit[t->target == GL_TEXTURE_2D_ARRAY];
    if (t->samples > 1) {
      gl->api.DeleteRenderbuffers(1, &t->name);
    } else {
      gl->api.DeleteTextures(1, &t->name);
      if (*first == t->name) *first = 0;
    }
  }
  BAS_DELETE(gl->allocator, t);
}

bool gfx_gl_texture_write(void *ctx, void *texture, const gfx_region *region, const void *pixels) {
  gl_device *gl = ctx;
  gl_texture *t = texture;
  format_info info = format_of(t->format);
  GLint x = (GLint)region->x, y = (GLint)region->y;
  GLsizei width = (GLsizei)region->width, height = (GLsizei)region->height;
  if (!gfx_gl_enter(gl)) return false;
  borrow_unit(gl, t);
  // New memory saves the driver from waiting for frames that still read the old one, or from copying it.
  // That can fail for want of memory, so it is asked about also in release.
  if (region->discard) {
    gfx_gl_forget_errors(gl);
    allocate_texture(gl, t);
  }
  if (t->target == GL_TEXTURE_2D_ARRAY)
    gl->api.TexSubImage3D(t->target, 0, x, y, (GLint)region->layer, width, height, 1, info.format, info.type,
                          pixels);
  else
    gl->api.TexSubImage2D(t->target, 0, x, y, width, height, info.format, info.type, pixels);
  return_unit(gl, t);
  if (region->discard) return gfx_gl_succeeded(gl);
  gfx_gl_check(gl, "writing to a texture");
  return true;
}

void gfx_gl_attach(gl_device *gl, GLenum attachment, const gl_texture *t) {
  if (t && t->samples > 1)
    gl->api.FramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, t->name);
  else
    gl->api.FramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, t ? t->name : 0, 0);
}

GLuint gfx_gl_texture_framebuffer(gl_device *gl, gl_texture *t) {
  if (t->framebuffer) return t->framebuffer;
  gl_api *api = &gl->api;
  bool depth = t->format == GFX_DEPTH;
  GLenum attachment = depth ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
  api->GenFramebuffers(1, &t->framebuffer);
  api->BindFramebuffer(GL_FRAMEBUFFER, t->framebuffer);
  gfx_gl_attach(gl, attachment, t);
  if (depth) {
    // 4.1 calls a framebuffer incomplete if it names a colour attachment that isn't there.
    const GLenum none = GL_NONE;
    api->DrawBuffers(1, &none);
    api->ReadBuffer(GL_NONE);
  }
  GLenum status = api->CheckFramebufferStatus(GL_FRAMEBUFFER);
  api->BindFramebuffer(GL_FRAMEBUFFER, gl->framebuffer);
  if (status == GL_FRAMEBUFFER_COMPLETE) return t->framebuffer;
  api->DeleteFramebuffers(1, &t->framebuffer);
  t->framebuffer = 0;
  SDL_SetError("the OpenGL driver can't draw into this format (framebuffer status 0x%x)", (unsigned)status);
  return 0;
}

// ---- Shaders ----

#define LOG_BYTES 2048

// Drivers end their log with line breaks, or leave it empty.
static const char *tidy_log(char *log, GLsizei length) {
  while (length > 0 && (unsigned char)log[length - 1] <= ' ') length--;
  log[length] = 0;
  return length ? log : "nothing more";
}

static GLuint compile(gl_device *gl, GLenum kind, const char *text, uint32_t bytes) {
  gl_api *api = &gl->api;
  GLint length = (GLint)SDL_strnlen(text, bytes), done = 0;
  GLuint shader = api->CreateShader(kind);
  api->ShaderSource(shader, 1, &text, &length);
  api->CompileShader(shader);
  api->GetShaderiv(shader, GL_COMPILE_STATUS, &done);
  if (done) return shader;
  char log[LOG_BYTES];
  GLsizei written = 0;
  api->GetShaderInfoLog(shader, sizeof(log), &written, log);
  api->DeleteShader(shader);
  SDL_SetError("the OpenGL driver can't compile the %s shader. It says: %s",
               kind == GL_VERTEX_SHADER ? "vertex" : "fragment", tidy_log(log, written));
  return 0;
}

static GLuint link_program(gl_device *gl, GLuint vertex, GLuint fragment) {
  gl_api *api = &gl->api;
  GLint done = 0;
  GLuint program = api->CreateProgram();
  api->AttachShader(program, vertex);
  api->AttachShader(program, fragment);
  api->LinkProgram(program);
  api->GetProgramiv(program, GL_LINK_STATUS, &done);
  if (done) return program;
  char log[LOG_BYTES];
  GLsizei written = 0;
  api->GetProgramInfoLog(program, sizeof(log), &written, log);
  api->DeleteProgram(program);
  SDL_SetError("the OpenGL driver can't link the vertex and fragment shader. It says: %s",
               tidy_log(log, written));
  return 0;
}

// GLSL 4.10 and ESSL 3.00 have no binding numbers, so the cooker puts the slot into the name.
static void assign_slots(gl_device *gl, GLuint program) {
  gl_api *api = &gl->api;
  char name[16];
  for (GLuint slot = 0; slot < SPFX_SHADER_UNIFORM_SLOTS; slot++) {
    snprintf(name, sizeof(name), "spfx_u%u", (unsigned)slot);
    GLuint block = api->GetUniformBlockIndex(program, name);
    if (block != GL_INVALID_INDEX) api->UniformBlockBinding(program, block, slot);
  }
  api->UseProgram(program);
  for (int stage = GFX_VERTEX; stage <= GFX_FRAGMENT; stage++) {
    for (int slot = 0; slot < (int)SPFX_SHADER_MAX_TEXTURES; slot++) {
      snprintf(name, sizeof(name), "spfx_%c%d", stage == GFX_VERTEX ? 'v' : 'f', slot);
      GLint location = api->GetUniformLocation(program, name);
      if (location >= 0) api->Uniform1i(location, stage == GFX_VERTEX ? (GLint)GL_VERTEX_UNITS + slot : slot);
    }
  }
  api->UseProgram(gl->program);
}

void *gfx_gl_shader_create(void *ctx, const gfx_shader_desc *desc) {
  gl_device *gl = ctx;
  if (!gfx_gl_enter(gl)) return NULL;
  // ES needs a fragment shader even where nothing is coloured.
  const char *nothing = gl->es ? "#version 300 es\nvoid main() {}\n" : "#version 410 core\nvoid main() {}\n";
  const char *text = desc->fragment.code ? desc->fragment.code : nothing;
  uint32_t bytes = desc->fragment.code ? desc->fragment.bytes : (uint32_t)strlen(nothing);

  gfx_gl_forget_errors(gl);
  GLuint vertex = compile(gl, GL_VERTEX_SHADER, desc->vertex.code, desc->vertex.bytes);
  if (!vertex) return NULL;
  GLuint fragment = compile(gl, GL_FRAGMENT_SHADER, text, bytes);
  GLuint program = fragment ? link_program(gl, vertex, fragment) : 0;
  // The program keeps what it needs of them.
  gl->api.DeleteShader(vertex);
  if (fragment) gl->api.DeleteShader(fragment);
  if (!program) return NULL;
  assign_slots(gl, program);
  if (!gfx_gl_succeeded(gl)) {
    gl->api.DeleteProgram(program);
    return NULL;
  }
  gl_shader *s = BAS_NEW(gl->allocator, gl_shader);
  s->program = program;
  s->references = 1;
  memcpy(s->kinds[GFX_VERTEX], desc->vertex.texture_kinds, sizeof(s->kinds[0]));
  memcpy(s->kinds[GFX_FRAGMENT], desc->fragment.texture_kinds, sizeof(s->kinds[0]));
  return s;
}

void gfx_gl_shader_destroy(void *ctx, void *shader) {
  gl_device *gl = ctx;
  gl_shader *s = shader;
  if (--s->references > 0) return;
  if (gfx_gl_enter(gl)) {
    if (gl->program == s->program) {
      gl->program = 0;
      gl->api.UseProgram(0);
    }
    gl->api.DeleteProgram(s->program);
  }
  BAS_DELETE(gl->allocator, s);
}

void *gfx_gl_pipeline_create(void *ctx, const gfx_pipeline_desc *desc, void *shader) {
  gl_device *gl = ctx;
  gl_pipeline *p = BAS_NEW(gl->allocator, gl_pipeline);
  p->shader = shader;
  p->shader->references++;
  p->desc = *desc;
  for (uint32_t i = 0; i < GFX_ATTRIBUTES; i++) {
    if (desc->attributes[i].format != GFX_VERTEX_NONE) p->attributes |= 1u << i;
  }
  return p;
}

void gfx_gl_pipeline_destroy(void *ctx, void *pipeline) {
  gl_device *gl = ctx;
  gl_pipeline *p = pipeline;
  gfx_gl_shader_destroy(gl, p->shader);
  BAS_DELETE(gl->allocator, p);
}
