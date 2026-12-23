// docs/plan.md: 60 pictures a second with 5,000 visible meshes at 1080p. The meshes share eight models of
// 1,000 triangles, and all of them are in view. Shadows aren't built yet. 3840 x 2160 is measured too, but
// the plan promises nothing there.
#include "frames.h"

enum { MESHES = 5000, MODELS = 8, LIGHTS = 32, AROUND = 32, DOWN = 16 };

typedef struct world {
  gfx_buffer vertices[MODELS], indices[MODELS];
  rnd_material materials[4];
} world;

static void make_ball(gfx_device *gfx, float bump, gfx_buffer *vertices, gfx_buffer *indices) {
  static spfx_mesh_vertex v[(AROUND + 1) * (DOWN + 1)];
  static uint16_t corners[AROUND * DOWN][6];
  for (int y = 0; y <= DOWN; y++)
    for (int x = 0; x <= AROUND; x++) {
      float a = (float)x / AROUND * 6.2831853f, b = (float)y / DOWN * 3.14159265f;
      const float p[3] = {sinf(b) * sinf(a), cosf(b), sinf(b) * cosf(a)};
      spfx_mesh_vertex *o = &v[y * (AROUND + 1) + x];
      for (int c = 0; c < 3; c++) {
        o->position[c] = p[c] * (1 + bump * sinf(a * 5));
        o->normal[c] = (int8_t)(p[c] * 127);
      }
      o->uv[0] = (float)x / AROUND;
      o->uv[1] = (float)y / DOWN;
    }
  for (int y = 0; y < DOWN; y++)
    for (int x = 0; x < AROUND; x++) {
      uint16_t a = (uint16_t)(y * (AROUND + 1) + x), b = (uint16_t)(a + AROUND + 1);
      const uint16_t quad[6] = {a, b, (uint16_t)(b + 1), a, (uint16_t)(b + 1), (uint16_t)(a + 1)};
      memcpy(corners[y * AROUND + x], quad, sizeof quad);
    }
  *vertices = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof v, .name = "ball"});
  *indices =
      gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof corners, .index = true, .name = "ball"});
  gfx_buffer_write(gfx, *vertices, 0, v, sizeof v);
  gfx_buffer_write(gfx, *indices, 0, corners, sizeof corners);
}

static void fill(rnd_list *list, const bench_frames *b, int frame, void *user) {
  (void)b;
  const world *w = user;
  rnd_camera camera = {.world_from_camera = spfx_mat4_from_trs(SPFX_VEC3(0, 0, 60), (spfx_quat){0, 0, 0, 1},
                                                               SPFX_VEC3(1, 1, 1)),
                       .fov_y_degrees = 60,
                       .near_plane = 0.3f,
                       .far_plane = 300};
  rnd_list_reset(list, &camera, &(rnd_environment){.ambient = {0.3f, 0.3f, 0.4f, 1}});
  rnd_mesh *meshes = rnd_list_meshes(list, MESHES);
  uint64_t seed = 3;
  for (int i = 0; i < MESHES; i++) {
    spfx_vec3 place = {(float)(i % 100) - 49.5f, (float)(i / 100) - 24.5f, bench_random(&seed) * 8 - 4};
    spfx_mat4 t = spfx_mat4_from_trs(place, spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), (float)(frame + i)),
                                     SPFX_VEC3(0.6f, 0.6f, 0.6f));
    meshes[i] = (rnd_mesh){.gpu = {.model = {t.m[0], t.m[4], t.m[8], t.m[12], t.m[1], t.m[5], t.m[9], t.m[13],
                                             t.m[2], t.m[6], t.m[10], t.m[14]},
                                   .color = {255, 255, 255, 255}},
                           .vertices = {w->vertices[i % MODELS], 0},
                           .indices = {w->indices[i % MODELS], 0},
                           .index_count = AROUND * DOWN * 6,
                           .material = w->materials[i % 4],
                           .sequence = (uint32_t)i};
  }
  rnd_light *lights = rnd_list_lights(list, LIGHTS + 1);
  lights[0] = (rnd_light){.kind = RND_LIGHT_SUN, .color = {0.8f, 0.8f, 0.7f}, .direction = {0.4f, -1, -0.5f}};
  for (int i = 1; i <= LIGHTS; i++)
    lights[i] = (rnd_light){.kind = RND_LIGHT_POINT,
                            .position = {bench_random(&seed) * 100 - 50, bench_random(&seed) * 50 - 25, 6},
                            .range = 12,
                            .color = {bench_random(&seed), bench_random(&seed), bench_random(&seed)}};
}

// One turning ball in an empty world, or only the empty world.
static void draw_ball(const bench_frames *b, rnd_renderer *r, const world *w, gfx_texture target, bool ball,
                      int frame) {
  rnd_list *list = rnd_view_list(r);
  fill(list, b, frame, (void *)(uintptr_t)w);
  list->meshes.count = ball;
  list->lights.count = ball;
  gfx_frame_begin(b->gfx);
  rnd_frame_begin(r);
  rnd_draw(r, list, &(rnd_target){.texture = target, .clear = true});
  gfx_frame_end(b->gfx);
  gfx_wait_idle(b->gfx);
}

// The targets of the 3D world exist only while something in it is visible, so the first object pays for them.
static void measure_first_object(bench_frames *b, rnd_renderer *r, const world *w) {
  enum { ROUNDS = 12, EMPTY = 70, AFTER = 5 }; // The renderer gives the targets back after 60 frames.
  bench_series without = {0}, first = {0}, second = {0}, later = {0};
  gfx_texture target = gfx_texture_create(
      b->gfx, &(gfx_texture_desc){
                  .width = 1920, .height = 1080, .format = GFX_RGBA8, .target = true, .name = "picture"});
  if (!target.id) return; // The frames above have said that nothing can be measured.
  for (int round = 0; round < ROUNDS; round++)
    for (int frame = 0; frame < EMPTY + AFTER; frame++) {
      double start = bench_ms();
      draw_ball(b, r, w, target, frame >= EMPTY, frame);
      double ms = bench_ms() - start;
      if (frame == EMPTY - 1) bench_add(&without, ms);
      if (frame == EMPTY) bench_add(&first, ms);
      if (frame == EMPTY + 1) bench_add(&second, ms);
      if (frame == EMPTY + AFTER - 1) bench_add(&later, ms);
    }
  gfx_texture_destroy(b->gfx, target);
  printf("%s, 1920 x 1080, a 3D object appears:\n", b->backend);
  bench_info("  the frame before", &without, "ms");
  bench_info("  the first frame with it", &first, "ms");
  bench_info("  the second", &second, "ms");
  bench_info("  the fifth", &later, "ms");
}

int main(void) {
  static const uint32_t sizes[2][2] = {{1920, 1080}, {3840, 2160}};
  bool good = true;
  int measured = 0; // Backends.
  for (int opengl = 0; opengl < 2; opengl++) {
    bench_frames b;
    if (!bench_frames_open(&b, opengl)) continue;
    measured++;
    world w;
    for (int i = 0; i < MODELS; i++) make_ball(b.gfx, 0.02f * (float)i, &w.vertices[i], &w.indices[i]);
    for (int samples = 1; samples <= 4; samples += 3) {
      rnd_renderer *r = rnd_create(&(rnd_desc){.gfx = b.gfx, .jobs = b.jobs, .single_sample = samples == 1});
      if (!r) return 1;
      if (samples > (int)gfx_get_caps(b.gfx)->samples) {
        printf("%s has only one sample per pixel here.\n", b.backend);
        rnd_destroy(r);
        continue;
      }
      for (int i = 0; i < 4; i++)
        w.materials[i] = rnd_material_create(r, &(rnd_material_desc){.albedo = b.images[i],
                                                                     .sampler = {.linear = true},
                                                                     .roughness = 0.3f + 0.15f * (float)i});
      for (int size = 0; size < 2; size++) {
        b.width = sizes[size][0];
        b.height = sizes[size][1];
        char what[96];
        snprintf(what, sizeof what, "%s, %u x %u, %d sample%s", b.backend, b.width, b.height, samples,
                 samples > 1 ? "s" : "");
        bench_series series = bench_frames_run(&b, r, fill, &w);
        if (rnd_stats(r).meshes != MESHES) series = (bench_series){0};
        bool within = bench_report(what, &series, "ms", FRAME_GOAL_MS, FRAME_LIMIT_MS);
        good = (within || (size > 0 && series.count > 0)) && good;
      }
      if (samples == (int)gfx_get_caps(b.gfx)->samples) measure_first_object(&b, r, &w);
      rnd_destroy(r);
    }
    bench_frames_close(&b);
  }
  return good && measured ? 0 : 1;
}
