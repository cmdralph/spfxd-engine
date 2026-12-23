// Two windows drawn by one device while they are resized, minimised, detached and closed. They stay outside
// the screen and never take the keyboard.
#include "gfx/gfx_internal.h"
#include "gfx/sdl_gpu.h"
#include "gpu_backends.h"
#include "test.h"

#include <SDL3/SDL.h>

static SDL_Window *open_window(gfx_device *gfx, const char *title, int width, int height,
                               SDL_WindowFlags flags) {
  SDL_PropertiesID p = SDL_CreateProperties();
  SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, -20000);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, -20000);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                        (Sint64)(gfx_window_flags(gfx) | flags | SDL_WINDOW_NOT_FOCUSABLE |
                                 SDL_WINDOW_UTILITY | SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE));
  SDL_Window *window = SDL_CreateWindowWithProperties(p);
  SDL_DestroyProperties(p);
  if (!window) test_fail(__FILE__, __LINE__, "No window: %s", SDL_GetError());
  return window;
}

// Draws one frame into each window. Returns one bit per window that had an image.
static unsigned draw_frame(gfx_device *gfx, SDL_Window **windows, int count) {
  SDL_PumpEvents();
  CHECK(gfx_frame_begin(gfx));
  unsigned drawn = 0;
  for (int i = 0; i < count; i++) {
    uint32_t width = 0, height = 0;
    gfx_texture image = gfx_window_acquire(gfx, windows[i], &width, &height);
    if (!image.id) continue;
    CHECK(width > 0 && height > 0);
    gfx_pass_begin(gfx,
                   &(gfx_pass_desc){.color = image, .clear_color = {(float)i, 0.5f, 0, 1}, .name = "window"});
    gfx_pass_end(gfx);
    drawn |= 1u << i;
  }
  CHECK(gfx_frame_end(gfx));
  return drawn;
}

// A window system may need a few frames before an image comes. Fails if none comes for any of the windows.
static void draw_until_shown(gfx_device *gfx, SDL_Window **windows, int count, int line) {
  unsigned all = (1u << count) - 1, drawn = 0;
  for (Uint64 end = SDL_GetTicks() + 10000; drawn != all && SDL_GetTicks() < end;)
    drawn = draw_frame(gfx, windows, count);
  if (drawn != all) test_fail(__FILE__, line, "Windows that got an image: %#x of %#x", drawn, all);
  for (int i = 0; i < 4; i++) draw_frame(gfx, windows, count);
}

static void check_size(gfx_device *gfx, SDL_Window *window) {
  int want_width = 0, want_height = 0;
  uint32_t width = 0, height = 0;
  SDL_GetWindowSizeInPixels(window, &want_width, &want_height);
  // A busy machine may have no image ready for a frame, even for a window that had one before.
  gfx_texture image = {0};
  for (Uint64 end = SDL_GetTicks() + 10000; !image.id && SDL_GetTicks() < end;) {
    CHECK(gfx_frame_begin(gfx));
    image = gfx_window_acquire(gfx, window, &width, &height);
    CHECK(gfx_frame_end(gfx));
  }
  CHECK(image.id != 0);
  CHECK_INT(width, want_width);
  CHECK_INT(height, want_height);
}

static void check_two_windows(gfx_device *gfx) {
  SDL_Window *windows[2] = {open_window(gfx, "one", 64, 48, 0), open_window(gfx, "two", 80, 40, 0)};
  if (!windows[0] || !windows[1]) return;
  for (int i = 0; i < 2; i++) CHECK(gfx_window_attach(gfx, windows[i], true));
  draw_until_shown(gfx, windows, 2, __LINE__);
  for (int i = 0; i < 2; i++) check_size(gfx, windows[i]);

  // Sizes change between frames, also down to a single point.
  static const int sizes[][2] = {{120, 90}, {1, 1}, {33, 77}};
  for (int i = 0; i < 3; i++) {
    SDL_SetWindowSize(windows[i & 1], sizes[i][0], sizes[i][1]);
    SDL_SyncWindow(windows[i & 1]);
    draw_until_shown(gfx, windows, 2, __LINE__);
    check_size(gfx, windows[i & 1]);
  }

  // The window that sets the pace is minimised: it has no image, and the other goes on. Not every window
  // system can minimise.
  SDL_MinimizeWindow(windows[0]);
  SDL_SyncWindow(windows[0]);
  SDL_PumpEvents();
  if (SDL_GetWindowFlags(windows[0]) & SDL_WINDOW_MINIMIZED) {
    int shown = 0; // Of the other window. As above, single frames may find no image ready.
    for (Uint64 end = SDL_GetTicks() + 10000; shown < 4 && SDL_GetTicks() < end;) {
      unsigned drawn = draw_frame(gfx, windows, 2);
      CHECK(!(drawn & 1));
      shown += drawn == 2;
    }
    CHECK_INT(shown, 4);
  }
  SDL_RestoreWindow(windows[0]);
  SDL_SyncWindow(windows[0]);
  draw_until_shown(gfx, windows, 2, __LINE__);

  // The first window goes away in the middle of a frame, after its image was drawn into.
  CHECK(gfx_frame_begin(gfx));
  uint32_t width, height;
  gfx_texture image = gfx_window_acquire(gfx, windows[0], &width, &height);
  if (image.id) {
    gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image, .name = "last picture"});
    gfx_pass_end(gfx);
  }
  gfx_window_detach(gfx, windows[0]);
  SDL_DestroyWindow(windows[0]);
  CHECK(gfx_frame_end(gfx));
  draw_until_shown(gfx, &windows[1], 1, __LINE__);

  // A new window joins, and this time the older one closes first.
  windows[0] = open_window(gfx, "three", 50, 50, 0);
  if (windows[0]) {
    CHECK(gfx_window_attach(gfx, windows[0], false));
    draw_until_shown(gfx, windows, 2, __LINE__);
  }
  gfx_window_detach(gfx, windows[1]);
  SDL_DestroyWindow(windows[1]);
  if (windows[0]) {
    draw_until_shown(gfx, windows, 1, __LINE__);
    // Detached and attached again, the window works like before.
    gfx_window_detach(gfx, windows[0]);
    CHECK(gfx_window_attach(gfx, windows[0], true));
    draw_until_shown(gfx, windows, 1, __LINE__);
    CHECK(SDL_GetKeyboardFocus() == NULL);
    gfx_window_detach(gfx, windows[0]);
    SDL_DestroyWindow(windows[0]);
  }
  CHECK(!gfx_lost(gfx));
}

// What the window's image holds, read through the backend: gfx.c doesn't read window images back. The frame
// is open and outside a pass, and ends here.
static void check_image_colour(gpu_test *g, gfx_texture image, uint32_t width, uint32_t height,
                               const uint8_t expected[3]) {
  gfx_device *gfx = g->gfx;
  const gfx_texture_record *record = gfx_record_find(gfx, GFX_KIND_TEXTURE, image.id);
  bool bgra = record->desc.format == GFX_BGRA8;
  void *ticket = gfx->ops->readback_request(gfx->ctx, record->base.object, width, height);
  CHECK(ticket);
  CHECK(gfx_frame_end(gfx));
  gfx_wait_idle(gfx);
  const uint8_t *pixels = ticket ? gfx->ops->readback_poll(gfx->ctx, ticket) : NULL;
  CHECK(pixels);
  if (pixels) {
    CHECK_INT(pixels[bgra ? 2 : 0], expected[0]);
    CHECK_INT(pixels[1], expected[1]);
    CHECK_INT(pixels[bgra ? 0 : 2], expected[2]);
  }
  if (ticket) gfx->ops->readback_release(gfx->ctx, ticket);
}

// One window goes away after it was drawn into, while the image of another is acquired and not yet drawn
// into. The other must be shown with what is drawn afterwards, so nothing of the frame may be handed to the
// screen at the detach.
static void check_detach_between_acquire_and_draw(gpu_test *g) {
  gfx_device *gfx = g->gfx;
  SDL_Window *windows[2] = {open_window(gfx, "leaves", 64, 48, 0), open_window(gfx, "stays", 80, 40, 0)};
  if (!windows[0] || !windows[1]) return;
  for (int i = 0; i < 2; i++) CHECK(gfx_window_attach(gfx, windows[i], false));
  draw_until_shown(gfx, windows, 2, __LINE__);

  gfx_texture image[2] = {{0}, {0}};
  uint32_t width = 0, height = 0;
  bool open = false;
  for (Uint64 end = SDL_GetTicks() + 10000; !(image[0].id && image[1].id) && SDL_GetTicks() < end;) {
    if (open) CHECK(gfx_frame_end(gfx));
    open = true;
    SDL_PumpEvents();
    CHECK(gfx_frame_begin(gfx));
    for (int i = 0; i < 2; i++) image[i] = gfx_window_acquire(gfx, windows[i], &width, &height);
  }
  CHECK(image[0].id && image[1].id);
  // The window that leaves has been drawn into, so the open frame still refers to what detaching frees.
  if (image[0].id) {
    gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image[0], .name = "before detach"});
    gfx_pass_end(gfx);
  }
  // Only SDL's backend records a frame into something that can be handed over early.
  const sdl_ctx *sdl = gfx_get_caps(gfx)->backend == GFX_SDL ? gfx->ctx : NULL;
  const void *recording = sdl ? sdl->commands : NULL;
  gfx_window_detach(gfx, windows[0]);
  SDL_DestroyWindow(windows[0]);
  if (sdl) CHECK(sdl->commands == recording);
  if (image[1].id) {
    gfx_pass_begin(gfx,
                   &(gfx_pass_desc){.color = image[1], .clear_color = {0, 1, 0, 1}, .name = "after detach"});
    gfx_pass_end(gfx);
    check_image_colour(g, image[1], width, height, (const uint8_t[3]){0, 255, 0});
  } else {
    CHECK(gfx_frame_end(gfx));
  }
  draw_until_shown(gfx, &windows[1], 1, __LINE__);
  gfx_window_detach(gfx, windows[1]);
  SDL_DestroyWindow(windows[1]);
  CHECK(!gfx_lost(gfx));
}

// Whether a hidden window has images depends on the system. Asking must be fine everywhere.
static void check_hidden_window(gfx_device *gfx) {
  SDL_Window *window = open_window(gfx, "hidden", 64, 48, SDL_WINDOW_HIDDEN);
  if (!window) return;
  CHECK(gfx_window_attach(gfx, window, true));
  for (int i = 0; i < 4; i++) draw_frame(gfx, &window, 1);
  gfx_window_detach(gfx, window);
  SDL_DestroyWindow(window);
  CHECK(!gfx_lost(gfx));
}

TEST(two_windows_come_and_go) {
  for (gpu_test g = {0}; gpu_next(&g);) check_two_windows(g.gfx);
}

TEST(detaching_leaves_the_other_windows_to_their_frame) {
  for (gpu_test g = {0}; gpu_next(&g);) check_detach_between_acquire_and_draw(&g);
}

TEST(a_hidden_window_is_no_error) {
  for (gpu_test g = {0}; gpu_next(&g);) check_hidden_window(g.gfx);
}
