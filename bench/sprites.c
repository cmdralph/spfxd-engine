// docs/plan.md: 60 pictures a second with 50,000 moving lit sprites at 1080p. On layers, and as cut-out
// sprites in the 3D world, where the samples per pixel count.
#include "frames.h"

enum { SPRITES = 50000, LIGHTS = 32 };

static void fill(rnd_list *list, const bench_frames *b, int frame, void *user) {
  const rnd_mode *mode = user;
  float width = (float)b->width, height = (float)b->height;
  spfx_mat4 at = spfx_mat4_identity();
  at.m[12] = width / 2;
  at.m[13] = height / 2;
  at.m[14] = 100;
  rnd_camera camera = {.world_from_camera = at,
                       .ortho_height = height,
                       .near_plane = 1,
                       .far_plane = 200,
                       .orthographic = true};
  rnd_list_reset(list, &camera,
                 &(rnd_environment){.ambient = {0.5f, 0.5f, 0.5f, 1}, .ambient_2d = {0.5f, 0.5f, 0.5f, 1}});
  rnd_sprite *sprites = rnd_list_sprites(list, SPRITES);
  uint64_t seed = 7;
  for (int i = 0; i < SPRITES; i++) {
    float x = bench_random(&seed) * width, y = bench_random(&seed) * height,
          turn = (float)(frame + i) * 0.05f;
    sprites[i] = (rnd_sprite){.gpu = {.position = {x + sinf(turn) * 20, y + cosf(turn) * 20, (float)(i % 64)},
                                      .axis_x = {12, 0, 0},
                                      .axis_y = {0, 12, 0},
                                      .rect = {0, 0, 32, 32},
                                      .color = {255, 255, 255, 255},
                                      .flags = RND_SPRITE_SHARP},
                              .texture = b->images[i * 4 / SPRITES],
                              .sequence = (uint32_t)i,
                              .mode = *mode};
  }
  rnd_light *lights = rnd_list_lights(list, LIGHTS);
  for (int i = 0; i < LIGHTS; i++)
    lights[i] = (rnd_light){.kind = RND_LIGHT_POINT,
                            .position = {bench_random(&seed) * width, bench_random(&seed) * height, 80},
                            .range = 250,
                            .color = {bench_random(&seed), bench_random(&seed), bench_random(&seed)}};
}

int main(void) {
  bool good = true;
  int measured = 0; // Backends.
  for (int opengl = 0; opengl < 2; opengl++) {
    bench_frames b;
    if (!bench_frames_open(&b, opengl)) continue;
    measured++;
    b.width = 1920;
    b.height = 1080;
    for (int samples = 1; samples <= 4; samples += 3) {
      rnd_renderer *r = rnd_create(&(rnd_desc){.gfx = b.gfx, .jobs = b.jobs, .single_sample = samples == 1});
      if (!r) return 1;
      if (samples > (int)gfx_get_caps(b.gfx)->samples) {
        printf("%s has only one sample per pixel here.\n", b.backend);
        rnd_destroy(r);
        continue;
      }
      for (int world = samples > 1; world < 2; world++) { // Layers always have one sample.
        rnd_mode mode = world ? RND_WORLD : RND_LAYER;
        char what[96];
        snprintf(what, sizeof what, "%s, %s, %d sample%s", b.backend, world ? "in the world" : "on layers",
                 samples, samples > 1 ? "s" : "");
        bench_series series = bench_frames_run(&b, r, fill, &mode);
        if (rnd_stats(r).sprites != SPRITES) series = (bench_series){0};
        good = bench_report(what, &series, "ms", FRAME_GOAL_MS, FRAME_LIMIT_MS) && good;
      }
      rnd_destroy(r);
    }
    bench_frames_close(&b);
  }
  return good && measured ? 0 : 1;
}
