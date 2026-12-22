// Pictures that stand still, change and stand still again. A backend may skip copying what the graphics card
// still has, so every picture is drawn a second time after a frame that streams nothing, which makes that
// impossible, and both must be the same. Two views and a window share the stream.
#include "rig.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

typedef struct stage {
  rig *t;
  rnd_list *second;
  gfx_texture image;
  SDL_Window *window;
  uint32_t width, height;
  float x;          // Where the moving sprite of the first view is,
  float other;      // and that of the second one.
  bool extra;       // One sprite more in the first view.
  uint64_t written; // Bytes the test wrote itself since the last frame.
} stage;

static void fill(const stage *s, rnd_list *list, float x, bool extra) {
  rnd_camera camera = rig_camera(32, 32);
  rnd_list_reset(list, &camera, &(rnd_environment){.clear = SPFX_RGB(0x203040)});
  for (int i = 0; i < (extra ? 3 : 2); i++) {
    rnd_sprite *sprite = rnd_list_sprites(list, 1);
    float left = i == 1 ? x : 2.0f, bottom = i == 1 ? 4.0f : i == 2 ? 24.0f : 14.0f;
    *sprite = (rnd_sprite){.texture = s->image, .layer = i, .mode = RND_LAYER};
    sprite->gpu = (rnd_gpu_sprite){.position = {left + 3, bottom + 3, 0},
                                   .axis_x = {3, 0, 0},
                                   .axis_y = {0, 3, 0},
                                   .rect = {0, 0, 8, 8},
                                   .color = {255, 255, 255, 255},
                                   .flags = RND_SPRITE_UNLIT};
  }
}

// One frame of both views, into the texture and into the window if there is one. Returns what was copied.
static uint64_t show(stage *s) {
  rig *t = s->t;
  fill(s, t->list, s->x, s->extra);
  fill(s, s->second, s->other, false);
  rig_begin(t, s->width, s->height);
  rig_view(t, t->list, 0, 0, 32, 32, true);
  rig_view(t, s->second, 32, 4, 32, 32, false);
  if (s->window) {
    uint32_t width, height;
    SDL_PumpEvents();
    gfx_texture screen = gfx_window_acquire(t->gfx, s->window, &width, &height);
    if (screen.id) rnd_draw(t->renderer, t->list, &(rnd_target){.texture = screen, .clear = true});
  }
  rig_end(t);
  return gfx_get_stats(t->gfx).uploaded_bytes;
}

static void drop_pictures(rig *t) {
  for (int i = 0; i < t->picture_count; i++) free(t->pictures[i].pixels);
  t->picture_count = 0;
}

typedef enum expectation { ANY, COPIED, STILL } expectation;

// Draws the stage as the next frame and once more without help from the frame before.
static void step(stage *s, int line, expectation expected, bool differs) {
  rig *t = s->t;
  bool metal = gfx_get_caps(t->gfx)->shader_target == SPFX_SHADER_TARGET_MSL;
  uint8_t *last = NULL;
  size_t bytes = (size_t)s->width * s->height * 4;
  if (t->picture_count && t->pictures[0].width == s->width && t->pictures[0].height == s->height) {
    last = malloc(bytes);
    memcpy(last, t->pictures[t->picture_count - 1].pixels, bytes);
  }
  drop_pictures(t);
  uint64_t copied = show(s);
  if (expected == STILL && metal && copied != s->written)
    test_fail(__FILE__, line, "%s copied %d bytes of a picture that stands still", t->backend, (int)copied);
  s->written = 0;
  if (expected == COPIED && !copied) test_fail(__FILE__, line, "%s copied nothing", t->backend);

  CHECK(gfx_frame_begin(t->gfx));
  CHECK(gfx_frame_end(t->gfx));
  copied = show(s);
  if (!copied) test_fail(__FILE__, line, "%s copied nothing after a frame without a stream", t->backend);
  if (memcmp(t->pictures[0].pixels, t->pictures[1].pixels, bytes))
    test_fail(__FILE__, line, "%s shows an old picture", t->backend);
  if (last && (memcmp(last, t->pictures[0].pixels, bytes) != 0) != differs)
    test_fail(__FILE__, line, "%s: the picture should %s", t->backend, differs ? "change" : "stay");
  free(last);
}
#define STEP(expected, differs) step(&s, __LINE__, expected, differs)

static SDL_Window *open_window(gfx_device *gfx) {
  SDL_PropertiesID p = SDL_CreateProperties();
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, -20000);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, -20000);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 64);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 48);
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                        (Sint64)(gfx_window_flags(gfx) | SDL_WINDOW_NOT_FOCUSABLE | SDL_WINDOW_UTILITY |
                                 SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE));
  SDL_Window *window = SDL_CreateWindowWithProperties(p);
  SDL_DestroyProperties(p);
  if (!window) test_fail(__FILE__, __LINE__, "No window: %s", SDL_GetError());
  return window;
}

IMAGE_TEST(pictures_that_stand_still_and_move_again) {
  uint8_t pixels[8 * 8 * 4];
  memset(pixels, 200, sizeof pixels);
  stage s = {.t = t, .image = rig_image(t, 8, 8, pixels), .width = 64, .height = 40, .x = 5, .other = 9};
  s.second = rnd_list_create((spfx_allocator){0});
  rig_reset(t, 64, 40, NULL);
  STEP(ANY, false);
  STEP(STILL, false);
  s.x = 12; // The first view moves, the second doesn't.
  STEP(COPIED, true);
  STEP(STILL, false);
  s.other = 20; // The other way round.
  STEP(COPIED, true);
  STEP(STILL, false);
  s.extra = true;
  STEP(COPIED, true);
  STEP(STILL, false);
  s.extra = false;
  STEP(COPIED, true);
  STEP(STILL, false);

  // The image changes while the sprites stay where they are.
  memset(pixels, 90, sizeof pixels);
  CHECK(gfx_texture_write(t->gfx, s.image, NULL, pixels, sizeof pixels));
  s.written = sizeof pixels;
  STEP(STILL, true);

  s.width = 80; // A target of another size.
  STEP(STILL, false);
  STEP(STILL, false);
  s.x = 3;
  STEP(COPIED, true);

  // A window joins, changes its size and goes away.
  s.window = open_window(t->gfx);
  if (s.window && gfx_window_attach(t->gfx, s.window, false)) {
    STEP(ANY, false); // It may take a few frames to get an image.
    STEP(ANY, false);
    s.x = 8;
    STEP(COPIED, true);
    SDL_SetWindowSize(s.window, 100, 30);
    SDL_SyncWindow(s.window);
    STEP(ANY, false);
    s.other = 4;
    STEP(COPIED, true);
    gfx_window_detach(t->gfx, s.window);
  }
  if (s.window) SDL_DestroyWindow(s.window);
  s.window = NULL;
  STEP(ANY, false);
  STEP(STILL, false);
  s.x = 15;
  STEP(COPIED, true);
  STEP(STILL, false);
  rnd_list_destroy(s.second);
}
