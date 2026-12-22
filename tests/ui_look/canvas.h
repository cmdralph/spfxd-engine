// A small picture on a real graphics device, for tests that look at what the UI's painter drew. Shared by
// ui_look and ui_gallery.
#ifndef UI_LOOK_CANVAS_H
#define UI_LOOK_CANVAS_H

#include "test.h"
#include "ui/internal.h"

#include <SDL3/SDL.h>

typedef struct canvas {
  gfx_device *gfx;
  gfx_texture target;
  int width, height;
  uint8_t *pixels; // RGBA8, after canvas_read.
  int reports;
  char message[512]; // Of the last diagnostic.
} canvas;

static inline void canvas_hear(void *user, const spfx_diag *diag) {
  canvas *c = user;
  c->reports++;
  SDL_snprintf(c->message, sizeof(c->message), "%s: %s", diag->code, diag->message);
}

// SPFX_GPU_TESTS lists the backends to use, such as "sdl,gl". Without it, all that belong to this system.
static inline bool canvas_wanted(const char *name) {
  const char *list = SDL_getenv("SPFX_GPU_TESTS");
#ifndef __linux__
  if (!list && !strcmp(name, "gles")) return false;
#endif
  if (!list) return true;
  size_t length = strlen(name);
  for (const char *at = list; (at = strstr(at, name)); at += length)
    if ((at == list || at[-1] == ',') && (!at[length] || at[length] == ',')) return true;
  return false;
}

// False if this machine leaves the backend out. A device that doesn't start fails the test.
static inline bool canvas_open(canvas *c, const char *name, int width, int height) {
  *c = (canvas){.width = width, .height = height};
  if (!canvas_wanted(name)) return false;
  // The tests must never come to the front or take the keyboard from whoever uses this computer.
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  gfx_backend backend = !strcmp(name, "sdl") ? GFX_SDL : !strcmp(name, "gl") ? GFX_GL : GFX_GLES;
  c->gfx = gfx_create(&(gfx_desc){.backend = backend, .debug = true, .diag = {canvas_hear, c}});
  if (!c->gfx) {
    test_fail(__FILE__, __LINE__, "%s did not start: %s", name, c->message);
    return false;
  }
  c->target = gfx_texture_create(c->gfx, &(gfx_texture_desc){.width = (uint32_t)width,
                                                             .height = (uint32_t)height,
                                                             .format = GFX_RGBA8,
                                                             .target = true,
                                                             .name = "canvas"});
  c->pixels = SDL_calloc((size_t)width * (size_t)height, 4);
  return true;
}

// Ends the frame that is running and waits for its picture.
static inline void canvas_read(canvas *c) {
  gfx_readback ticket = gfx_readback_request(c->gfx, c->target);
  CHECK(gfx_frame_end(c->gfx));
  uint32_t width = 0, height = 0;
  const uint8_t *pixels = NULL;
  for (int i = 0; i < 200 && !pixels; i++) {
    gfx_wait_idle(c->gfx);
    pixels = gfx_readback_poll(c->gfx, ticket, &width, &height);
    if (!pixels) SDL_Delay(1);
  }
  CHECK(pixels && (int)width == c->width && (int)height == c->height);
  if (pixels) memcpy(c->pixels, pixels, (size_t)c->width * (size_t)c->height * 4);
  gfx_readback_release(c->gfx, ticket);
}

static inline void canvas_close(canvas *c) {
  if (c->reports) test_fail(__FILE__, __LINE__, "The graphics layer reported %s", c->message);
  gfx_texture_destroy(c->gfx, c->target);
  gfx_destroy(c->gfx);
  SDL_free(c->pixels);
}

static inline const uint8_t *canvas_at(const canvas *c, int x, int y) {
  return c->pixels + ((size_t)y * (size_t)c->width + (size_t)x) * 4;
}

// Writes <name>.png into the folder named by SPFX_TEST_OUTPUT, if there is one.
static inline void canvas_save(const canvas *c, const char *name) {
  const char *folder = SDL_getenv("SPFX_TEST_OUTPUT");
  if (!folder) return;
  char path[1024];
  SDL_snprintf(path, sizeof(path), "%s/%s.png", folder, name);
  SDL_Surface *picture =
      SDL_CreateSurfaceFrom(c->width, c->height, SDL_PIXELFORMAT_RGBA32, c->pixels, c->width * 4);
  if (!picture || !SDL_SavePNG(picture, path))
    test_fail(__FILE__, __LINE__, "%s could not be written: %s", path, SDL_GetError());
  SDL_DestroySurface(picture);
}

#endif
