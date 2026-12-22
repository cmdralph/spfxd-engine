// Whole frames of the renderer into a texture, without a window: what bench/sprites.c and bench/meshes.c
// share.
#ifndef SPFX_BENCH_FRAMES_H
#define SPFX_BENCH_FRAMES_H

#include "bench.h"
#include "platform/jobs.h"
#include "render/render.h"

#include <SDL3/SDL_hints.h>
#include <math.h>
#include <string.h>

// 60 pictures a second is what the plan promises. A program fails at 30.
#define FRAME_GOAL_MS  16.6
#define FRAME_LIMIT_MS 33.3

typedef struct bench_frames {
  gfx_device *gfx;
  plt_jobs *jobs;
  const char *backend;
  gfx_texture images[4]; // 32 x 32 pixels, round, with holes around them.
  uint32_t width, height;
} bench_frames;

static inline float bench_random(uint64_t *seed) {
  *seed = bas_hash_u64(*seed + 1);
  return (float)(*seed & 0xffffff) / (float)0xffffff;
}

static inline bool bench_frames_open(bench_frames *b, bool opengl) {
  *b = (bench_frames){.backend = opengl ? "OpenGL" : "SDL GPU"};
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  b->gfx = gfx_create(&(gfx_desc){.backend = opengl ? GFX_GL : GFX_SDL});
  if (!b->gfx) {
    printf("%s doesn't start here, so nothing is measured on it.\n", b->backend);
    return false;
  }
  b->jobs = plt_jobs_create(bas_allocator_or_default((spfx_allocator){0}), PLT_JOBS_AUTO);
  for (uint32_t n = 0; n < 4; n++) {
    uint8_t pixels[32 * 32 * 4];
    for (int i = 0; i < 32 * 32; i++) {
      int x = i % 32 - 16, y = i / 32 - 16;
      uint64_t color = bas_hash_u64((uint64_t)i / 5 + n * 1000 + 1);
      memcpy(pixels + i * 4, &color, 3);
      pixels[i * 4 + 3] = x * x + y * y < 230 ? 255 : 0;
    }
    b->images[n] = gfx_texture_create(
        b->gfx, &(gfx_texture_desc){
                    .width = 32, .height = 32, .layers = 1, .format = GFX_RGBA8_SRGB, .name = "round"});
    gfx_texture_write(b->gfx, b->images[n], NULL, pixels, sizeof pixels);
  }
  return true;
}

static inline void bench_frames_close(bench_frames *b) {
  plt_jobs_destroy(b->jobs);
  gfx_destroy(b->gfx);
}

typedef void (*bench_fill)(rnd_list *list, const bench_frames *b, int frame, void *user);

// Times whole frames, from filling the list until the graphics card is done. A game overlaps the two, so it
// is at least this fast. The series is empty, which bench_report fails, if any frame may have drawn nothing:
// timing a refused draw or a lost device would look very good.
static inline bench_series bench_frames_run(bench_frames *b, rnd_renderer *r, bench_fill fill, void *user) {
  enum { WARM_UP = 20 };
  bench_series series = {0};
  gfx_texture target = gfx_texture_create(
      b->gfx,
      &(gfx_texture_desc){
          .width = b->width, .height = b->height, .format = GFX_RGBA8, .target = true, .name = "picture"});
  bool drawn = target.id != 0;
  for (int frame = 0; drawn && frame < WARM_UP + BENCH_ROUNDS; frame++) {
    double start = bench_ms();
    rnd_list *list = rnd_view_list(r);
    fill(list, b, frame, user);
    gfx_frame_begin(b->gfx);
    rnd_frame_begin(r);
    rnd_draw(r, list, &(rnd_target){.texture = target, .clear = true});
    gfx_frame_end(b->gfx);
    gfx_wait_idle(b->gfx);
    drawn = rnd_stats(r).draws > 0 && !gfx_lost(b->gfx);
    if (frame >= WARM_UP) bench_add(&series, bench_ms() - start);
  }
  gfx_texture_destroy(b->gfx, target);
  return drawn ? series : (bench_series){0};
}

#endif
