#include "gfx/gfx_internal.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>
#include <stdio.h>

#define STREAM_ALIGN     16u
#define STREAM_MAX_BYTES (512u << 20)
#define REPORTED_MAX     4096u // Forgetting old mistakes now and then beats growing for ever.

static const uint32_t stream_first_bytes[2] = {64u << 10, 16u << 10}; // They grow to what a game needs.

// ---- Messages ----

bool gfx_usable(const gfx_device *gfx) {
  BAS_ASSERT(gfx->thread == (uint64_t)SDL_GetCurrentThreadID(),
             "Graphics calls belong to the thread that made the device.");
  return !gfx->lost;
}

uint64_t gfx_subject(const char *name) {
  return bas_hash_str(bas_str(name));
}

bool gfx_refuse(gfx_device *gfx, const char *code, uint64_t subject, const char *hint, const char *format,
                ...) {
  uint64_t key = bas_hash(code, strlen(code), subject) | 1; // A map key can't be zero.
  if (bas_map_get(&gfx->reported, key, NULL)) return false;
  if (gfx->reported.count >= REPORTED_MAX) bas_map_clear(&gfx->reported);
  bas_map_set(&gfx->reported, key, 1);
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof message, format, args);
  va_end(args);
  bas_report(gfx->diag, (spfx_diag){.severity = SPFX_ERROR, .code = code, .hint = hint}, "%s", message);
  return false;
}

const char *gfx_reason(void) {
  const char *reason = SDL_GetError();
  return reason && reason[0] ? reason : "the graphics driver gave no reason";
}

// ---- Device ----

bool gfx_is_software(const char *device_name) {
  static const char *const names[] = {
      "llvmpipe", "softpipe", "SwiftShader", "GDI Generic", "Basic Render Driver", "Software"};
  for (int i = 0; i < BAS_COUNT(names); i++)
    if (SDL_strcasestr(device_name, names[i])) return true;
  return false;
}

gfx_device *gfx_create_with(const gfx_desc *desc, const gfx_ops *ops, void *ctx) {
  spfx_allocator allocator = bas_allocator_or_default(desc->allocator);
  gfx_device *gfx = BAS_NEW(allocator, gfx_device);
  gfx->allocator = allocator;
  gfx->diag = desc->diag;
  gfx->ops = ops;
  gfx->ctx = ctx;
  gfx->thread = (uint64_t)SDL_GetCurrentThreadID();
  gfx_tables_init(gfx);
  bas_map_init(&gfx->reported, allocator);
  ops->get_caps(ctx, &gfx->caps);
  gfx->caps.software = gfx_is_software(gfx->caps.device_name);
  return gfx;
}

void gfx_destroy(gfx_device *gfx) {
  if (!gfx) return;
  if (gfx->in_frame) gfx_frame_end(gfx); // The backend expects whole frames.
  if (!gfx->lost) gfx->ops->wait_idle(gfx->ctx);
  for (int i = 0; i < gfx->windows.count; i++)
    gfx->ops->window_detach(gfx->ctx, gfx->windows.items[i].object);
  for (int i = 0; i < 2; i++)
    if (gfx->streams[i].object) gfx->ops->stream_destroy(gfx->ctx, gfx->streams[i].object);
  gfx_tables_free(gfx);
  gfx->ops->destroy(gfx->ctx);
  bas_map_free(&gfx->reported);
  BAS_ARRAY_FREE(gfx->allocator, &gfx->windows);
  BAS_ARRAY_FREE(gfx->allocator, &gfx->retired);
  BAS_ARRAY_FREE(gfx->allocator, &gfx->doomed);
  BAS_DELETE(gfx->allocator, gfx);
}

const gfx_caps *gfx_get_caps(const gfx_device *gfx) {
  return &gfx->caps;
}

gfx_stats gfx_get_stats(const gfx_device *gfx) {
  return gfx->finished;
}

bool gfx_lost(const gfx_device *gfx) {
  return gfx->lost;
}

void gfx_wait_idle(gfx_device *gfx) {
  if (!gfx_usable(gfx)) return;
  if (gfx->in_frame)
    gfx_refuse(gfx, "gfx.wait-in-frame", 0, "Wait before a frame begins or after it ends.",
               "The graphics card can't become idle while a frame is open.");
  else
    gfx->ops->wait_idle(gfx->ctx);
}

// ---- Windows ----

uint64_t gfx_window_flags(const gfx_device *gfx) {
  return gfx->ops->window_flags(gfx->ctx);
}

static int window_index(const gfx_device *gfx, const SDL_Window *window) {
  for (int i = 0; i < gfx->windows.count; i++)
    if (gfx->windows.items[i].window == window) return i;
  return -1;
}

// What a message about a window is filed under. SDL never gives an id out twice, while a new window often
// gets the address of the last one. Only something that is no window at all has no id.
static uint64_t window_subject(SDL_Window *window) {
  SDL_WindowID id = SDL_GetWindowID(window);
  return id ? id : (uint64_t)(uintptr_t)window;
}

static bool window_call_allowed(gfx_device *gfx, const char *what) {
  if (gfx->pass == GFX_PASS_NONE) return true;
  return gfx_refuse(gfx, "gfx.window-in-pass", gfx_subject(what), "Do it before the pass begins.",
                    "A window can't be %s inside a pass.", what);
}

bool gfx_window_attach(gfx_device *gfx, SDL_Window *window, bool vsync) {
  if (!gfx_usable(gfx) || !window_call_allowed(gfx, "attached")) return false;
  if (!window)
    return gfx_refuse(gfx, "gfx.no-window", 0, "Check that creating it succeeded.",
                      "A window is needed here, but none was given.");
  if (window_index(gfx, window) >= 0)
    return gfx_refuse(gfx, "gfx.window-attached", window_subject(window),
                      "Detach it first to attach it differently.", "The window is already attached.");
  uint64_t subject = window_subject(window); // Before the attempt, so that its reason stays.
  void *object = gfx->ops->window_attach(gfx->ctx, window, vsync);
  if (!object)
    return gfx_refuse(gfx, "gfx.window-failed", subject,
                      "Create the window with the flags from gfx_window_flags.",
                      "The window can't be drawn into: %s.", gfx_reason());
  BAS_PUSH(gfx->allocator, &gfx->windows, (gfx_window){.window = window, .object = object, .vsync = vsync});
  return true;
}

void gfx_window_detach(gfx_device *gfx, SDL_Window *window) {
  int index = window_index(gfx, window);
  if (index < 0) return;
  // A lost device lets go of it too, because the window itself is about to go away.
  if (gfx_usable(gfx) && !window_call_allowed(gfx, "detached")) return;
  gfx_record_remove(gfx, GFX_KIND_TEXTURE, gfx->windows.items[index].image);
  gfx->ops->window_detach(gfx->ctx, gfx->windows.items[index].object);
  gfx->windows.count--;
  memmove(&gfx->windows.items[index], &gfx->windows.items[index + 1],
          sizeof(gfx_window) * (size_t)(gfx->windows.count - index));
}

gfx_texture gfx_window_acquire(gfx_device *gfx, SDL_Window *window, uint32_t *width, uint32_t *height) {
  const gfx_texture none = {0};
  *width = *height = 0;
  if (!gfx_usable(gfx) || !window_call_allowed(gfx, "acquired")) return none;
  if (!gfx->in_frame) {
    gfx_refuse(gfx, "gfx.no-frame", gfx_subject("acquire"), "Call gfx_frame_begin first.",
               "A window's image exists only inside a frame.");
    return none;
  }
  uint64_t subject = window_subject(window);
  int index = window_index(gfx, window);
  if (index < 0) {
    gfx_refuse(gfx, "gfx.window-detached", subject, "Call gfx_window_attach first.",
               "The window is not attached to the graphics device.");
    return none;
  }
  gfx_window *w = &gfx->windows.items[index];
  if (w->acquired) {
    gfx_refuse(gfx, "gfx.window-twice", subject, "Keep the image from the first call.",
               "The window's image was asked for twice in one frame.");
    return none;
  }
  w->acquired = true;
  // Only the first window with vsync may wait, so several windows never add up their waits.
  bool paces = w->vsync;
  for (int i = 0; i < index; i++) paces = paces && !gfx->windows.items[i].vsync;
  gfx_window_image image = {0};
  SDL_ClearError(); // An old message must not look like a failure of this call.
  uint64_t start = SDL_GetTicksNS();
  bool ready = gfx->ops->window_acquire(gfx->ctx, w->object, paces, &image);
  gfx->counting.gpu_wait_ms += (float)(SDL_GetTicksNS() - start) * 1e-6f;
  if (!ready && SDL_GetError()[0])
    gfx_refuse(gfx, "gfx.window-image", subject, "Attach the window again.",
               "The window can't be drawn into: %s.", gfx_reason());
  if (!ready || !image.width || !image.height) return none;
  gfx_texture_record *record = gfx_record_add(gfx, GFX_KIND_TEXTURE, image.texture, "", &w->image);
  record->window = true;
  record->desc = (gfx_texture_desc){
      .width = image.width, .height = image.height, .format = image.format, .target = true};
  *width = image.width;
  *height = image.height;
  return (gfx_texture){w->image};
}

// ---- Streams ----

static void stream_flush(gfx_device *gfx, gfx_stream_state *s) {
  if (!s->mapped) return;
  gfx->counting.uploaded_bytes += gfx->ops->stream_flush(gfx->ctx, s->object, s->flushed, s->used);
  s->flushed = s->used;
  s->mapped = NULL;
}

void gfx_streams_flush(gfx_device *gfx) {
  stream_flush(gfx, &gfx->streams[0]);
  stream_flush(gfx, &gfx->streams[1]);
}

// Where the next piece would start.
static uint32_t stream_end(const gfx_stream_state *s) {
  return (s->used + STREAM_ALIGN - 1) / STREAM_ALIGN * STREAM_ALIGN;
}

// Replaces the stream by a larger one. The old one lives until the frame ends, because its slices are still
// in use.
static bool stream_grow(gfx_device *gfx, bool index, uint64_t needed) {
  gfx_stream_state *s = &gfx->streams[index];
  uint64_t capacity = s->capacity ? s->capacity : stream_first_bytes[index];
  while (capacity < needed) capacity *= 2;
  capacity = BAS_MIN(capacity, STREAM_MAX_BYTES);
  void *object = gfx->ops->stream_create(gfx->ctx, (uint32_t)capacity, index);
  if (!object)
    return gfx_refuse(gfx, "gfx.stream-failed", index, "Draw less at once, or close other programs.",
                      "The graphics card has no room for this frame's geometry (%u MB): %s.",
                      (unsigned)(capacity >> 20), gfx_reason());
  stream_flush(gfx, s);
  if (s->handle)
    BAS_PUSH(gfx->allocator, &gfx->retired, (gfx_retired){s->handle, s->object});
  else if (s->object)
    gfx->ops->stream_destroy(gfx->ctx, s->object);
  *s = (gfx_stream_state){
      .object = object, .capacity = (uint32_t)capacity, .outgrown = s->outgrown + stream_end(s)};
  return true;
}

// A frame that outgrew a stream leaves one behind that would have held all of it, so the same frame again
// makes no new one.
static void streams_settle(gfx_device *gfx) {
  for (int i = 0; i < 2; i++) {
    const gfx_stream_state *s = &gfx->streams[i];
    uint64_t total = (uint64_t)s->outgrown + stream_end(s);
    if (s->outgrown && total > s->capacity && s->capacity < STREAM_MAX_BYTES) stream_grow(gfx, i == 1, total);
  }
}

void *gfx_stream(gfx_device *gfx, bool index, uint32_t bytes, gfx_slice *out) {
  *out = (gfx_slice){0};
  if (!gfx_usable(gfx) || !bytes) return NULL;
  if (!gfx->in_frame || gfx->pass != GFX_PASS_NONE) {
    gfx_refuse(gfx, "gfx.stream-time", gfx->in_frame, "Ask for it inside a frame, before the pass begins.",
               "Geometry can't be streamed %s.", gfx->in_frame ? "inside a pass" : "outside a frame");
    return NULL;
  }
  if (bytes > STREAM_MAX_BYTES) {
    gfx_refuse(gfx, "gfx.stream-size", index, "Put geometry this large into a buffer.",
               "One frame can stream at most %u MB, but %u MB were asked for.", STREAM_MAX_BYTES >> 20,
               bytes >> 20);
    return NULL;
  }
  gfx_stream_state *s = &gfx->streams[index];
  uint32_t offset = stream_end(s);
  if ((uint64_t)offset + bytes > s->capacity) {
    if (!stream_grow(gfx, index, (uint64_t)s->outgrown + offset + bytes)) return NULL;
    offset = 0;
  }
  if (!s->mapped) {
    s->mapped = gfx->ops->stream_map(gfx->ctx, s->object);
    if (!s->mapped) {
      gfx_refuse(gfx, "gfx.stream-map", index, "Start again if pictures are missing.",
                 "This frame's geometry can't be written: %s.", gfx_reason());
      return NULL;
    }
  }
  if (!s->handle) {
    gfx_buffer_record *record = gfx_record_add(gfx, GFX_KIND_BUFFER, s->object, "", &s->handle);
    record->bytes = s->capacity;
    record->index = index;
    record->stream = true;
  }
  // Whatever an earlier frame left between two pieces would make equal frames look different.
  if (offset > s->used) memset(s->mapped + s->used, 0, offset - s->used);
  s->used = offset + bytes;
  *out = (gfx_slice){{s->handle}, offset};
  return s->mapped + offset;
}

// ---- Frames ----

static void lose(gfx_device *gfx) {
  bas_report(gfx->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "gfx.device-lost",
                         .hint = "Save your work and start again. If it keeps happening, update the graphics "
                                 "driver."},
             "The graphics card stopped responding: %s.", gfx_reason());
  gfx->lost = true;
}

bool gfx_frame_begin(gfx_device *gfx) {
  if (!gfx_usable(gfx)) return false;
  if (gfx->in_frame) {
    gfx_refuse(gfx, "gfx.frame-open", 0, "End the frame before the next one begins.",
               "A frame began while another one was open.");
    return true;
  }
  uint64_t start = SDL_GetTicksNS();
  gfx->in_frame = gfx->ops->frame_begin(gfx->ctx);
  gfx->counting.gpu_wait_ms += (float)(SDL_GetTicksNS() - start) * 1e-6f;
  if (!gfx->in_frame) lose(gfx);
  return gfx->in_frame;
}

bool gfx_frame_end(gfx_device *gfx) {
  if (!gfx_usable(gfx)) return false;
  if (!gfx->in_frame) {
    gfx_refuse(gfx, "gfx.no-frame", gfx_subject("end"), "Call gfx_frame_begin first.",
               "A frame ended that never began.");
    return true;
  }
  if (gfx->pass != GFX_PASS_NONE) {
    gfx_refuse(gfx, "gfx.pass-open", 0, "Call gfx_pass_end before gfx_frame_end.",
               "The frame ended inside a pass.");
    gfx_pass_end(gfx);
  }
  gfx_streams_flush(gfx);
  streams_settle(gfx);
  if (!gfx->ops->frame_end(gfx->ctx)) lose(gfx);
  gfx->in_frame = false;
  for (int i = 0; i < gfx->windows.count; i++) {
    gfx_window *w = &gfx->windows.items[i];
    gfx_record_remove(gfx, GFX_KIND_TEXTURE, w->image);
    w->image = 0;
    w->acquired = false;
  }
  for (int i = 0; i < gfx->retired.count; i++) {
    gfx_record_remove(gfx, GFX_KIND_BUFFER, gfx->retired.items[i].handle);
    gfx->ops->stream_destroy(gfx->ctx, gfx->retired.items[i].object);
  }
  gfx->retired.count = 0;
  for (int i = 0; i < 2; i++) {
    gfx_stream_state *s = &gfx->streams[i];
    gfx_record_remove(gfx, GFX_KIND_BUFFER, s->handle);
    s->handle = 0;
    s->used = s->flushed = s->outgrown = 0;
  }
  gfx->finished = gfx->counting;
  gfx->counting = (gfx_stats){0};
  return !gfx->lost;
}

// ---- Readback ----

gfx_readback gfx_readback_request(gfx_device *gfx, gfx_texture texture) {
  const gfx_readback none = {0};
  if (!gfx_usable(gfx)) return none;
  const gfx_texture_record *t = gfx_record_find(gfx, GFX_KIND_TEXTURE, texture.id);
  if (!t) return none;
  if (t->window) {
    gfx_refuse(gfx, "gfx.readback-window", 0, "Draw into an RGBA8 texture and read that.",
               "A window's image can't be read back.");
    return none;
  }
  gfx_label_text label = gfx_label(GFX_KIND_TEXTURE, t->base.name);
  if (t->desc.format != GFX_RGBA8 || t->desc.layers || t->desc.samples > 1) {
    gfx_refuse(gfx, "gfx.readback-format", texture.id, "Draw into an RGBA8 texture without layers.",
               "%s can't be read back, because it is not a plain RGBA8 texture.", label.text);
    return none;
  }
  if (!gfx->in_frame || gfx->pass != GFX_PASS_NONE) {
    gfx_refuse(gfx, "gfx.readback-time", texture.id, "Ask for it inside a frame, after the pass ends.",
               "%s can't be read back %s.", label.text, gfx->in_frame ? "inside a pass" : "outside a frame");
    return none;
  }
  uint32_t width = t->desc.width, height = t->desc.height;
  void *object = gfx->ops->readback_request(gfx->ctx, t->base.object, width, height);
  if (!object) {
    gfx_refuse(gfx, "gfx.readback-failed", texture.id, "Close other programs that use the graphics card.",
               "%s can't be read back: %s.", label.text, gfx_reason());
    return none;
  }
  gfx_readback readback;
  gfx_readback_record *record = gfx_record_add(gfx, GFX_KIND_READBACK, object, "", &readback.id);
  record->width = width;
  record->height = height;
  return readback;
}

const uint8_t *gfx_readback_poll(gfx_device *gfx, gfx_readback readback, uint32_t *width, uint32_t *height) {
  *width = *height = 0;
  if (!gfx_usable(gfx)) return NULL;
  const gfx_readback_record *record = gfx_record_find(gfx, GFX_KIND_READBACK, readback.id);
  const uint8_t *pixels = record ? gfx->ops->readback_poll(gfx->ctx, record->base.object) : NULL;
  if (!pixels) return NULL;
  *width = record->width;
  *height = record->height;
  return pixels;
}

void gfx_readback_release(gfx_device *gfx, gfx_readback readback) {
  gfx_resource_destroy(gfx, GFX_KIND_READBACK, readback.id);
}
