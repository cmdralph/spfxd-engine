#include "test.h"

#include "platform/jobs.h"
#include "render/render_list.h"

#include <limits.h>
#include <stdlib.h>

typedef struct heap_count {
  int calls;
  size_t live;
} heap_count;

static void *counting_heap(void *user, void *ptr, size_t old_size, size_t new_size) {
  heap_count *h = user;
  h->live += new_size;
  h->live -= old_size;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  h->calls++;
  return realloc(ptr, new_size);
}

static void check_color(spfx_color c, float r, float g, float b, float a) {
  CHECK_NEAR(c.r, r, 1e-6);
  CHECK_NEAR(c.g, g, 1e-6);
  CHECK_NEAR(c.b, b, 1e-6);
  CHECK_NEAR(c.a, a, 1e-6);
}

TEST(list_reset_fills_environment_defaults) {
  rnd_list *list = rnd_list_create((spfx_allocator){0});
  check_color(list->environment.clear, 0.10f, 0.10f, 0.12f, 1);
  check_color(list->environment.ambient_2d, 1, 1, 1, 1);
  check_color(list->environment.ambient, 0.35f, 0.37f, 0.40f, 1);

  rnd_camera camera = {.fov_y_degrees = 40, .orthographic = true};
  rnd_environment black = {.clear = {0, 0, 0, 1}, .ambient = {0.5f, 0, 0, 0}};
  rnd_list_reset(list, &camera, &black);
  check_color(list->environment.clear, 0, 0, 0, 1); // Opaque black is not the default.
  check_color(list->environment.ambient, 0.5f, 0, 0, 0);
  check_color(list->environment.ambient_2d, 1, 1, 1, 1);
  CHECK_NEAR(list->camera.fov_y_degrees, 40, 0);
  CHECK(list->camera.orthographic);

  rnd_list_reset(list, NULL, NULL);
  CHECK(!list->camera.orthographic);
  check_color(list->environment.clear, 0.10f, 0.10f, 0.12f, 1);
  rnd_list_destroy(list);
  rnd_list_destroy(NULL);
}

TEST(list_reserve_gives_zeroed_slots) {
  rnd_list *list = rnd_list_create((spfx_allocator){0});
  rnd_sprite *sprites = rnd_list_sprites(list, 3);
  rnd_mesh *meshes = rnd_list_meshes(list, 2);
  rnd_light *lights = rnd_list_lights(list, 4);
  CHECK_INT(list->sprites.count, 3);
  CHECK_INT(list->meshes.count, 2);
  CHECK_INT(list->lights.count, 4);
  memset(sprites, 0xff, 3 * sizeof *sprites);
  memset(meshes, 0xff, 2 * sizeof *meshes);
  memset(lights, 0xff, 4 * sizeof *lights);

  rnd_list_reset(list, NULL, NULL);
  CHECK_INT(list->sprites.count + list->meshes.count + list->lights.count, 0);
  sprites = rnd_list_sprites(list, 3);
  meshes = rnd_list_meshes(list, 2);
  lights = rnd_list_lights(list, 4);
  CHECK_INT(sprites[2].mode, RND_HIDDEN);
  CHECK_INT(sprites[2].texture.id, 0);
  CHECK_INT(meshes[1].index_count, 0);
  CHECK_INT(lights[3].kind, RND_LIGHT_NONE);

  rnd_sprite *more = rnd_list_sprites(list, 2);
  CHECK(more == list->sprites.items + 3);
  CHECK_INT(list->sprites.count, 5);
  rnd_list_destroy(list);
}

TEST(list_reserve_refuses_impossible_counts) {
  rnd_list *list = rnd_list_create((spfx_allocator){0});
  CHECK(!rnd_list_sprites(list, 0));
  CHECK(!rnd_list_meshes(list, -5));
  CHECK(!rnd_list_lights(list, INT_MIN));
  CHECK(rnd_list_sprites(list, 1) != NULL);
  CHECK(!rnd_list_sprites(list, INT_MAX)); // The total would not fit in an int.
  CHECK_INT(list->sprites.count, 1);
  CHECK_INT(list->meshes.count + list->lights.count, 0);
  rnd_list_destroy(list);
}

TEST(list_steady_frames_allocate_nothing) {
  heap_count heap = {0};
  rnd_list *list = rnd_list_create((spfx_allocator){counting_heap, &heap});
  rnd_list_sprites(list, 5000);
  rnd_list_meshes(list, 100);
  rnd_list_lights(list, 30);
  int warm = heap.calls;
  for (int frame = 0; frame < 3; frame++) {
    rnd_list_reset(list, NULL, NULL);
    // The same total in smaller pieces.
    for (int i = 0; i < 50; i++) rnd_list_sprites(list, 100);
    rnd_list_meshes(list, 100);
    rnd_list_lights(list, 30);
  }
  CHECK_INT(heap.calls, warm);
  rnd_list_destroy(list);
  CHECK_INT(heap.live, 0);
}

static void fill_sprites(void *user, int begin, int end, int lane) {
  rnd_sprite *sprites = user;
  for (int i = begin; i < end; i++) {
    sprites[i].sequence = (uint32_t)i;
    sprites[i].layer = lane;
    sprites[i].mode = RND_LAYER;
    sprites[i].gpu.position[0] = (float)i;
  }
}

TEST(list_reserved_slots_fill_from_several_lanes) {
  plt_jobs *jobs = plt_jobs_create(bas_allocator_or_default((spfx_allocator){0}), 4);
  rnd_list *list = rnd_list_create((spfx_allocator){0});
  const int count = 20000;
  for (int frame = 0; frame < 3; frame++) {
    rnd_list_reset(list, NULL, NULL);
    rnd_sprite *sprites = rnd_list_sprites(list, count);
    plt_jobs_for(jobs, count, 37, fill_sprites, sprites);
    int wrong = 0;
    for (int i = 0; i < count; i++)
      wrong += sprites[i].sequence != (uint32_t)i || sprites[i].mode != RND_LAYER ||
               sprites[i].gpu.position[0] != (float)i || sprites[i].layer >= plt_jobs_lanes(jobs);
    CHECK_INT(wrong, 0);
  }
  rnd_list_destroy(list);
  plt_jobs_destroy(jobs);
}
