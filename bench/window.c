// What a window costs beside a texture of the same size: every window is drawn into a texture of its own and
// copied to the screen when the frame ends. The plan promises nothing, so the goal is our own: a millisecond
// at 1920 x 1080. The window lies outside the screen and never takes the keyboard.
#include "frames.h"

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>

enum { WIDTH = 1920, HEIGHT = 1080, FRAMES = 80 };

static SDL_Window *open_window(gfx_device *gfx) {
  SDL_PropertiesID p = SDL_CreateProperties();
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, -20000);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, -20000);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, WIDTH);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, HEIGHT);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                        (Sint64)(gfx_window_flags(gfx) | SDL_WINDOW_NOT_FOCUSABLE | SDL_WINDOW_UTILITY |
                                 SDL_WINDOW_BORDERLESS));
  SDL_Window *window = SDL_CreateWindowWithProperties(p);
  SDL_DestroyProperties(p);
  if (!window) return NULL;
  float density = SDL_GetWindowPixelDensity(window);
  if (density > 1) SDL_SetWindowSize(window, (int)(WIDTH / density), (int)(HEIGHT / density));
  SDL_SyncWindow(window);
  return window;
}

// One empty frame, from the moment its target is there until the graphics card is done. Negative if the
// window had no image to give.
static double frame(bench_frames *b, SDL_Window *window, gfx_texture target) {
  SDL_PumpEvents();
  gfx_frame_begin(b->gfx);
  if (window) target = gfx_window_acquire(b->gfx, window, &b->width, &b->height);
  double start = bench_ms();
  if (target.id) {
    gfx_pass_begin(b->gfx,
                   &(gfx_pass_desc){.color = target, .clear_color = {0, 0.5f, 0, 1}, .name = "picture"});
    gfx_pass_end(b->gfx);
  }
  gfx_frame_end(b->gfx);
  gfx_wait_idle(b->gfx);
  return target.id ? bench_ms() - start : -1;
}

int main(void) {
  bool good = true;
  int measured = 0; // Backends.
  for (int opengl = 0; opengl < 2; opengl++) {
    bench_frames b;
    if (!bench_frames_open(&b, opengl)) continue;
    measured++;
    SDL_Window *window = open_window(b.gfx);
    if (!window || !gfx_window_attach(b.gfx, window, false)) return 1;
    gfx_texture texture = gfx_texture_create(
        b.gfx, &(gfx_texture_desc){
                   .width = WIDTH, .height = HEIGHT, .format = GFX_RGBA8, .target = true, .name = "picture"});
    bench_series copied = {0}, plain = {0}, more = {0};
    for (int i = 0; i < FRAMES; i++) { // In turn, so that a busy machine slows both down alike.
      double with = frame(&b, window, (gfx_texture){0}), without = frame(&b, NULL, texture);
      if (with < 0 || without < 0 || i < FRAMES - BENCH_ROUNDS) continue;
      bench_add(&copied, with);
      bench_add(&plain, without);
      bench_add(&more, with - without);
    }
    printf("%s, a window of %u x %u pixels\n", b.backend, b.width, b.height);
    bench_report("  empty frame into a texture", &plain, "ms", FRAME_GOAL_MS, FRAME_LIMIT_MS);
    bench_report("  empty frame into a window", &copied, "ms", FRAME_GOAL_MS, FRAME_LIMIT_MS);
    good = bench_report("  so the window costs", &more, "ms", 1, 4) && good;
    gfx_window_detach(b.gfx, window);
    SDL_DestroyWindow(window);
    bench_frames_close(&b);
  }
  SDL_Quit();
  return good && measured ? 0 : 1;
}
