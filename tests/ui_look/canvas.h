// A small picture on a real graphics device, for tests that look at what the UI's painter drew. Shared by
// ui_look and ui_gallery.
#ifndef UI_LOOK_CANVAS_H
#define UI_LOOK_CANVAS_H

#include "gpu_backends.h"
#include "ui/internal.h"

#include <SDL3/SDL.h>

typedef struct canvas {
  gfx_device *gfx;
  gfx_texture target;
  int width, height;
  uint8_t *pixels; // RGBA8, after canvas_read.
} canvas;

static inline void canvas_open(canvas *c, gfx_device *gfx, int width, int height) {
  *c = (canvas){.gfx = gfx, .width = width, .height = height};
  c->target = gfx_texture_create(gfx, &(gfx_texture_desc){.width = (uint32_t)width,
                                                          .height = (uint32_t)height,
                                                          .format = GFX_RGBA8,
                                                          .target = true,
                                                          .name = "canvas"});
  c->pixels = SDL_calloc((size_t)width * (size_t)height, 4);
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
  gfx_texture_destroy(c->gfx, c->target);
  SDL_free(c->pixels);
}

static inline const uint8_t *canvas_at(const canvas *c, int x, int y) {
  return c->pixels + ((size_t)y * (size_t)c->width + (size_t)x) * 4;
}

// Writes <name>.png into the folder named by SPFX_TEST_OUTPUT, if there is one.
static inline void canvas_save(const canvas *c, const char *name) {
  const char *folder = SDL_getenv("SPFX_TEST_OUTPUT"); // Its own for each backend.
  if (!folder) return;
  SDL_CreateDirectory(folder);
  char path[1024];
  SDL_snprintf(path, sizeof(path), "%s/%s.png", folder, name);
  SDL_Surface *picture =
      SDL_CreateSurfaceFrom(c->width, c->height, SDL_PIXELFORMAT_RGBA32, c->pixels, c->width * 4);
  if (!picture || !SDL_SavePNG(picture, path))
    test_fail(__FILE__, __LINE__, "%s could not be written: %s", path, SDL_GetError());
  SDL_DestroySurface(picture);
}

#endif
