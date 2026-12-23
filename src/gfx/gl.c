// The OpenGL backend: its context, windows, limits and error checks. See gl_device.h for the other parts.
#include "gfx/gl_device.h"

#define MAX_PENDING_ERRORS 16 // A lost context may report errors for ever.

bool gfx_gl_load(gl_api *api, bool es) {
  // Loading into a local first keeps the table all or nothing.
  gl_api loaded = {0};
#define LOAD(result, name, parameters)                                                                       \
  loaded.name = (result(APIENTRY *) parameters)SDL_GL_GetProcAddress("gl" #name);                            \
  if (!loaded.name) return SDL_SetError("the OpenGL driver has no function gl" #name);
  GFX_GL_FUNCTIONS(LOAD)
#undef LOAD
  if (es) {
    loaded.InvalidateFramebuffer =
        (void(APIENTRY *)(GLenum, GLsizei, const GLenum *))SDL_GL_GetProcAddress("glInvalidateFramebuffer");
    if (!loaded.InvalidateFramebuffer)
      return SDL_SetError("the OpenGL ES driver has no function glInvalidateFramebuffer");
  }
  // Drivers may return a pointer for any name at all, so the extension decides.
  const char *reset = NULL;
  if (SDL_GL_ExtensionSupported("GL_KHR_robustness"))
    reset = es ? "glGetGraphicsResetStatusKHR" : "glGetGraphicsResetStatus";
  else if (SDL_GL_ExtensionSupported("GL_ARB_robustness"))
    reset = "glGetGraphicsResetStatusARB";
  else if (SDL_GL_ExtensionSupported("GL_EXT_robustness"))
    reset = "glGetGraphicsResetStatusEXT";
  if (reset) loaded.GetGraphicsResetStatus = (GLenum(APIENTRY *)(void))SDL_GL_GetProcAddress(reset);
  *api = loaded;
  return true;
}

// ---- Errors ----

static const char *error_name(GLenum error) {
  switch (error) {
  case GL_INVALID_ENUM: return "invalid enum";
  case GL_INVALID_VALUE: return "invalid value";
  case GL_INVALID_OPERATION: return "invalid operation";
  case GL_INVALID_FRAMEBUFFER_OPERATION: return "incomplete framebuffer";
  case GL_OUT_OF_MEMORY: return "out of memory";
  case GL_CONTEXT_LOST: return "context lost";
  default: return "unknown error";
  }
}

void gfx_gl_check(gl_device *gl, const char *doing) {
  if (!gl->debug) return;
  for (int i = 0; i < MAX_PENDING_ERRORS; i++) {
    GLenum error = gl->api.GetError();
    if (error == GL_NO_ERROR) return;
    // The same fault usually comes back every frame. Once is enough.
    if (error == gl->reported_error && doing == gl->reported_doing) continue;
    gl->reported_error = error;
    gl->reported_doing = doing;
    bas_report(gl->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "gfx.driver-error"},
               "OpenGL reported an error (%s) while %s.", error_name(error), doing);
  }
}

void gfx_gl_forget_errors(gl_device *gl) {
  for (int i = 0; i < MAX_PENDING_ERRORS && gl->api.GetError() != GL_NO_ERROR; i++) {
  }
}

bool gfx_gl_succeeded(gl_device *gl) {
  GLenum error = gl->api.GetError();
  if (error == GL_NO_ERROR) return true;
  gfx_gl_forget_errors(gl);
  if (error == GL_OUT_OF_MEMORY) return SDL_SetError("the graphics card is out of memory");
  return SDL_SetError("the OpenGL driver reported: %s", error_name(error));
}

bool gfx_gl_check_lost(gl_device *gl) {
  if (!gl->lost && gl->api.GetGraphicsResetStatus && gl->api.GetGraphicsResetStatus() != GL_NO_ERROR) {
    gl->lost = true;
    SDL_SetError("the graphics driver was reset");
  }
  return gl->lost;
}

// ---- Context ----

static bool make_current(gl_device *gl, SDL_Window *window) {
  if (SDL_GL_GetCurrentContext() == gl->context && SDL_GL_GetCurrentWindow() == window) return true;
  // Some systems keep the swap interval with the window, others with the context.
  gl->interval = -1;
  return SDL_GL_MakeCurrent(window, gl->context);
}

bool gfx_gl_enter(gl_device *gl) {
  if (SDL_GL_GetCurrentContext() == gl->context) return true;
  if (make_current(gl, gl->home)) return true;
  gl->lost = true;
  return false;
}

// SDL applies these to every window created from now on. A window can only use the context if both were made
// with the same ones, so they stay set.
static void set_attributes(bool es, bool report_resets) {
  SDL_GL_ResetAttributes();
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
  // Drawing goes to our own framebuffers, so the window's needs no depth.
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                      es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, es ? 3 : 4);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 1);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, es ? 0 : SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, report_resets
                                                             ? SDL_GL_CONTEXT_RESET_LOSE_CONTEXT
                                                             : SDL_GL_CONTEXT_RESET_NO_NOTIFICATION);
}

static bool open_context(gl_device *gl) {
  // A driver may refuse a context that reports resets. Do without the reports then.
  for (int report_resets = 1; report_resets >= 0; report_resets--) {
    set_attributes(gl->es, report_resets);
    gl->home = SDL_CreateWindow("", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!gl->home) return false;
    gl->context = SDL_GL_CreateContext(gl->home);
    if (gl->context) return true;
    SDL_DestroyWindow(gl->home);
    gl->home = NULL;
  }
  return false;
}

static bool read_caps(gl_device *gl) {
  GLint major = 0, minor = 0, size = 0, layers = 0, alignment = 0;
  gl->api.GetIntegerv(GL_MAJOR_VERSION, &major);
  gl->api.GetIntegerv(GL_MINOR_VERSION, &minor);
  if (gl->es ? major < 3 : major < 4 || (major == 4 && minor < 1))
    return SDL_SetError("the driver only offers OpenGL %s%d.%d", gl->es ? "ES " : "", major, minor);
  gl->api.GetIntegerv(GL_MAX_TEXTURE_SIZE, &size);
  gl->api.GetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layers);
  gl->api.GetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
  gl->uniform_alignment = (uint32_t)BAS_MAX(alignment, 16);
  const char *name = (const char *)gl->api.GetString(GL_RENDERER);
  gl->caps = (gfx_caps){
      .backend = gl->es ? GFX_GLES : GFX_GL,
      .shader_target = gl->es ? SPFX_SHADER_TARGET_ESSL300 : SPFX_SHADER_TARGET_GLSL410,
      .max_texture_size = (uint32_t)BAS_MAX(size, 0),
      .max_texture_layers = (uint32_t)BAS_MAX(layers, 0),
      .hdr_target = !gl->es || SDL_GL_ExtensionSupported("GL_EXT_color_buffer_float") ||
                    SDL_GL_ExtensionSupported("GL_EXT_color_buffer_half_float"),
  };
  SDL_strlcpy(gl->caps.device_name, name ? name : "OpenGL", sizeof(gl->caps.device_name));
  return true;
}

// 4 where every format that may have several samples can have them, together with depth. The limit alone
// doesn't tell for float targets on ES.
static uint32_t find_samples(gl_device *gl) {
  const gfx_format formats[] = {GFX_RGBA8, GFX_RGBA16F};
  GLint most = 0;
  gl->api.GetIntegerv(GL_MAX_SAMPLES, &most);
  if (most < 4) return 1;
  gfx_texture_desc desc = {.width = 8, .height = 8, .format = GFX_DEPTH, .target = true, .samples = 4};
  gl_texture *depth = gfx_gl_texture_create(gl, &desc);
  bool all = depth != NULL;
  for (int i = 0; i < BAS_COUNT(formats) && all; i++) {
    if (formats[i] == GFX_RGBA16F && !gl->caps.hdr_target) continue;
    desc.format = formats[i];
    gl_texture *color = gfx_gl_texture_create(gl, &desc);
    all = color != NULL;
    if (!color) break;
    gl->api.BindFramebuffer(GL_FRAMEBUFFER, color->framebuffer);
    gfx_gl_attach(gl, GL_DEPTH_ATTACHMENT, depth);
    all = gl->api.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    gl->api.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gfx_gl_texture_destroy(gl, color);
  }
  if (depth) gfx_gl_texture_destroy(gl, depth);
  gfx_gl_forget_errors(gl);
  return all ? 4 : 1;
}

// State that never changes afterwards, and the objects every frame uses.
static bool set_up(gl_device *gl) {
  gl_api *api = &gl->api;
  gfx_gl_forget_errors(gl);
  api->GenVertexArrays(1, &gl->vertex_array);
  api->BindVertexArray(gl->vertex_array);
  api->PixelStorei(GL_UNPACK_ALIGNMENT, 1);
  api->FrontFace(GL_CW); // See gl_device.h.
  api->DepthFunc(GL_GEQUAL);
  api->Disable(GL_DITHER); // On by default, and allowed to change exact colours.
  api->GenSamplers(4, &gl->samplers[0][0]);
  for (int linear = 0; linear < 2; linear++) {
    for (int repeat = 0; repeat < 2; repeat++) {
      GLuint sampler = gl->samplers[linear][repeat];
      GLint filter = linear ? GL_LINEAR : GL_NEAREST, wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
      api->SamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, filter);
      api->SamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, filter);
      api->SamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrap);
      api->SamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrap);
    }
  }
  api->GenSamplers(1, &gl->shadow_sampler);
  api->SamplerParameteri(gl->shadow_sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  api->SamplerParameteri(gl->shadow_sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  api->SamplerParameteri(gl->shadow_sampler, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
  api->SamplerParameteri(gl->shadow_sampler, GL_TEXTURE_COMPARE_FUNC, GL_GEQUAL);

  static const uint8_t white[4] = {255, 255, 255, 255};
  static const float far_plane = 0;
  for (int kind = 0; kind < BAS_COUNT(gl->dummies); kind++) {
    bool shadow = kind == SPFX_SHADER_TEXTURE_2D_SHADOW;
    gl->dummies[kind] =
        gfx_gl_texture_create(gl, &(gfx_texture_desc){.width = 1,
                                                      .height = 1,
                                                      .layers = kind == SPFX_SHADER_TEXTURE_2D_ARRAY,
                                                      .format = shadow ? GFX_DEPTH : GFX_RGBA8});
    if (!gl->dummies[kind]) return false;
    const void *pixel = shadow ? (const void *)&far_plane : white;
    gfx_gl_texture_write(gl, gl->dummies[kind], &(gfx_region){.width = 1, .height = 1}, pixel);
  }

  gl->caps.samples = find_samples(gl);

  static const uint8_t zeros[SPFX_SHADER_MAX_UNIFORM_BYTES];
  gl->unset_uniforms = gfx_gl_new_buffer(gl, sizeof(zeros), GL_STATIC_DRAW);
  if (!gl->unset_uniforms) return false;
  api->BufferSubData(GL_COPY_WRITE_BUFFER, 0, sizeof(zeros), zeros);
  return gfx_gl_succeeded(gl);
}

static void close_device(void *ctx) {
  gl_device *gl = ctx;
  gl_api *api = &gl->api;
  // Without the function table there is nothing to delete, and without a context nowhere to delete it from.
  if (gl->context && api->GetError && gfx_gl_enter(gl)) {
    api->Finish();
    for (uint32_t i = 0; i < GFX_FRAMES_IN_FLIGHT; i++) {
      if (gl->fences[i]) api->DeleteSync(gl->fences[i]);
    }
    for (int kind = 0; kind < BAS_COUNT(gl->dummies); kind++) {
      if (gl->dummies[kind]) gfx_gl_texture_destroy(gl, gl->dummies[kind]);
    }
    api->DeleteBuffers(gl->uniform_buffers.count, gl->uniform_buffers.items);
    api->DeleteBuffers(1, &gl->unset_uniforms);
    api->DeleteSamplers(4, &gl->samplers[0][0]);
    api->DeleteSamplers(1, &gl->shadow_sampler);
    api->DeleteVertexArrays(1, &gl->vertex_array);
  }
  if (gl->context) SDL_GL_DestroyContext(gl->context);
  if (gl->home) SDL_DestroyWindow(gl->home);
  BAS_ARRAY_FREE(gl->allocator, &gl->uniform_buffers);
  BAS_ARRAY_FREE(gl->allocator, &gl->windows);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  BAS_DELETE(gl->allocator, gl);
}

// ---- Windows ----

static uint64_t window_flags(void *ctx) {
  (void)ctx;
  return SDL_WINDOW_OPENGL;
}

static void *window_attach(void *ctx, SDL_Window *window, bool vsync) {
  gl_device *gl = ctx;
  if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_OPENGL)) {
    SDL_SetError("the window was not created with the flags from gfx_window_flags");
    return NULL;
  }
  // Fails here rather than in the first frame if the window doesn't fit the context.
  if (!make_current(gl, window)) return NULL;
  gl_window *w = BAS_NEW(gl->allocator, gl_window);
  w->window = window;
  w->vsync = vsync;
  BAS_PUSH(gl->allocator, &gl->windows, w);
  return w;
}

static void window_detach(void *ctx, void *window) {
  gl_device *gl = ctx;
  gl_window *w = window;
  // SDL takes the context away from us when the window it is current in gets destroyed, so leave first.
  bool usable = SDL_GL_GetCurrentWindow() == w->window ? make_current(gl, gl->home) : gfx_gl_enter(gl);
  if (!usable) gl->lost = true;
  if (w->image) gfx_gl_texture_destroy(gl, w->image);
  for (int i = 0; i < gl->windows.count; i++) {
    if (gl->windows.items[i] != w) continue;
    // Keeps the order: it decides who is shown first.
    memmove(&gl->windows.items[i], &gl->windows.items[i + 1],
            sizeof(gl->windows.items[0]) * (size_t)(gl->windows.count - i - 1));
    gl->windows.count--;
    break;
  }
  BAS_DELETE(gl->allocator, w);
}

bool gfx_gl_window_visible(SDL_WindowFlags flags, int width, int height) {
  return !(flags & SDL_WINDOW_MINIMIZED) && width > 0 && height > 0;
}

static bool window_acquire(void *ctx, void *window, bool may_wait, gfx_window_image *out) {
  gl_device *gl = ctx;
  gl_window *w = window;
  int width = 0, height = 0;
  if (!SDL_GetWindowSizeInPixels(w->window, &width, &height)) return false;
  if (!gfx_gl_window_visible(SDL_GetWindowFlags(w->window), width, height)) return false;
  if (!gfx_gl_enter(gl)) return false;
  if (!w->image || w->image->width != (uint32_t)width || w->image->height != (uint32_t)height) {
    if (w->image) gfx_gl_texture_destroy(gl, w->image);
    w->image = gfx_gl_texture_create(
        gl, &(gfx_texture_desc){
                .width = (uint32_t)width, .height = (uint32_t)height, .format = GFX_RGBA8, .target = true});
    if (!w->image) return false;
    // macOS resizes a context's drawable only after the next swap, or when the context enters the window.
    // Leaving now makes the first frame of the new size arrive at that size.
    if (SDL_GL_GetCurrentWindow() == w->window && !make_current(gl, gl->home)) return false;
  }
  w->acquired = true;
  w->paces = w->vsync && may_wait;
  *out = (gfx_window_image){w->image, w->image->width, w->image->height, GFX_RGBA8};
  gfx_gl_check(gl, "making a window's image");
  return true;
}

static void present_window(gl_device *gl, gl_window *w) {
  gl_api *api = &gl->api;
  if (!make_current(gl, w->window)) {
    // The window is unusable, which says nothing about the device. Its image is made again next frame.
    if (!gfx_gl_enter(gl)) gl->lost = true;
    return;
  }
  int interval = w->paces ? 1 : 0;
  if (gl->interval != interval) {
    SDL_GL_SetSwapInterval(interval); // Where that isn't possible, the driver's own choice has to do.
    gl->interval = interval;
  }
  GLint width = (GLint)w->image->width, height = (GLint)w->image->height;
  api->BindFramebuffer(GL_READ_FRAMEBUFFER, w->image->framebuffer);
  api->BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  // A window that was never shown may have nothing to draw into. The swap still keeps the pace.
  if (api->CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
    api->BlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  gfx_gl_check(gl, "copying an image to its window");
  SDL_GL_SwapWindow(w->window);
}

void gfx_gl_present(gl_device *gl) {
  gl->api.Disable(GL_SCISSOR_TEST);
  if (!gl->es) gl->api.Disable(GL_FRAMEBUFFER_SRGB);
  // The window that may wait goes last, so that it doesn't hold up the others.
  for (int waiting = 0; waiting < 2; waiting++) {
    for (int i = 0; i < gl->windows.count; i++) {
      gl_window *w = gl->windows.items[i];
      if (!w->acquired || w->paces != (waiting == 1)) continue;
      w->acquired = false;
      present_window(gl, w);
    }
  }
}

// ---- The backend ----

static void get_caps(void *ctx, gfx_caps *out) {
  *out = ((gl_device *)ctx)->caps;
}

static const gfx_ops gl_ops = {
    .destroy = close_device,
    .get_caps = get_caps,
    .window_flags = window_flags,
    .window_attach = window_attach,
    .window_detach = window_detach,
    .window_acquire = window_acquire,
    .buffer_create = gfx_gl_buffer_create,
    .buffer_destroy = gfx_gl_buffer_destroy,
    .buffer_write = gfx_gl_buffer_write,
    .texture_create = gfx_gl_texture_create,
    .texture_destroy = gfx_gl_texture_destroy,
    .texture_write = gfx_gl_texture_write,
    .shader_create = gfx_gl_shader_create,
    .shader_destroy = gfx_gl_shader_destroy,
    .pipeline_create = gfx_gl_pipeline_create,
    .pipeline_destroy = gfx_gl_pipeline_destroy,
    .stream_create = gfx_gl_stream_create,
    .stream_destroy = gfx_gl_buffer_destroy,
    .stream_map = gfx_gl_stream_map,
    .stream_flush = gfx_gl_stream_flush,
    .frame_begin = gfx_gl_frame_begin,
    .frame_end = gfx_gl_frame_end,
    .pass_begin = gfx_gl_pass_begin,
    .pass_end = gfx_gl_pass_end,
    .viewport = gfx_gl_viewport,
    .scissor = gfx_gl_scissor,
    .uniforms = gfx_gl_uniforms,
    .draw = gfx_gl_draw,
    .readback_request = gfx_gl_readback_request,
    .readback_poll = gfx_gl_readback_poll,
    .readback_release = gfx_gl_readback_release,
    .wait_idle = gfx_gl_wait_idle,
};

void *gfx_gl_open(const gfx_desc *desc, const gfx_ops **ops) {
  bool es = desc->backend == GFX_GLES;
#if defined(__APPLE__) || defined(_WIN32)
  // SDL would switch its video driver over to EGL for this and not back again.
  if (es) {
    SDL_SetError("OpenGL ES is only supported on Linux and the web");
    return NULL;
  }
#endif
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return NULL;
  spfx_allocator allocator = bas_allocator_or_default(desc->allocator);
  gl_device *gl = BAS_NEW(allocator, gl_device);
  gl->allocator = allocator;
  gl->diag = desc->diag;
  gl->debug = desc->debug;
  gl->es = es;
  gl->interval = -1;
  if (!open_context(gl) || !gfx_gl_load(&gl->api, es) || !read_caps(gl) || !set_up(gl)) {
    char reason[512];
    SDL_strlcpy(reason, SDL_GetError(), sizeof(reason)); // Closing may replace it.
    close_device(gl);
    SDL_SetError("%s", reason);
    return NULL;
  }
  *ops = &gl_ops;
  return gl;
}
