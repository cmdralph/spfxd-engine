#include "render/render_list.h"

#include <limits.h>

rnd_list *rnd_list_create(spfx_allocator allocator) {
  spfx_allocator a = bas_allocator_or_default(allocator);
  rnd_list *list = BAS_NEW(a, rnd_list);
  list->allocator = a;
  rnd_list_reset(list, NULL, NULL);
  return list;
}

void rnd_list_destroy(rnd_list *list) {
  if (!list) return;
  spfx_allocator a = list->allocator;
  BAS_ARRAY_FREE(a, &list->sprites);
  BAS_ARRAY_FREE(a, &list->meshes);
  BAS_ARRAY_FREE(a, &list->lights);
  BAS_DELETE(a, list);
}

static spfx_color color_or(spfx_color color, spfx_color fallback) {
  bool zero = color.r == 0.0f && color.g == 0.0f && color.b == 0.0f && color.a == 0.0f;
  return zero ? fallback : color;
}

void rnd_list_reset(rnd_list *list, const rnd_camera *camera, const rnd_environment *environment) {
  list->sprites.count = list->meshes.count = list->lights.count = 0;
  list->camera = camera ? *camera : (rnd_camera){0};
  rnd_environment e = environment ? *environment : (rnd_environment){0};
  list->environment = (rnd_environment){
      .clear = color_or(e.clear, (spfx_color){0.10f, 0.10f, 0.12f, 1.0f}),
      .ambient_2d = color_or(e.ambient_2d, (spfx_color){1.0f, 1.0f, 1.0f, 1.0f}),
      .ambient = color_or(e.ambient, (spfx_color){0.35f, 0.37f, 0.40f, 1.0f}),
      .grid = e.grid,
  };
}

// The three reserves differ only in their item type.
#define LIST_RESERVE(list, array, n)                                                                         \
  do {                                                                                                       \
    if ((n) <= 0 || (n) > INT_MAX - (list)->array.count) return NULL;                                        \
    BAS_RESERVE((list)->allocator, &(list)->array, (list)->array.count + (n));                               \
    void *first = (list)->array.items + (list)->array.count;                                                 \
    memset(first, 0, sizeof((list)->array.items[0]) * (size_t)(n));                                          \
    (list)->array.count += (n);                                                                              \
    return first;                                                                                            \
  } while (0)

rnd_sprite *rnd_list_sprites(rnd_list *list, int count) {
  LIST_RESERVE(list, sprites, count);
}

rnd_mesh *rnd_list_meshes(rnd_list *list, int count) {
  LIST_RESERVE(list, meshes, count);
}

rnd_light *rnd_list_lights(rnd_list *list, int count) {
  LIST_RESERVE(list, lights, count);
}
