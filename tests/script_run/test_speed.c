// Ten thousand instances: a steady tick makes nothing, neither in the engine nor in the virtual machine.
// The time is printed, not checked: bench/bench_script10k.c is where it is measured.
#include "script_run/rig.h"

#include <SDL3/SDL_timer.h>

#include <stdlib.h>

#define UNITS 10000

typedef struct counted {
  uint64_t calls;
} counted;

static void *count_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  counted *c = user;
  (void)old_size;
  if (new_size) c->calls++;
  if (new_size) return realloc(ptr, new_size);
  free(ptr);
  return NULL;
}

TEST(speed_ten_thousand_units) {
  rig r;
  counted counter = {0};
  rig_open_with(&r, NULL, (spfx_scripts_desc){.allocator = {count_alloc, &counter}});
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("speed", 60)}};
  CHECK(rig_load(&r, desc,
                 "local Unit = {}\n"
                 "function Unit.tick(self, dt)\n"
                 "  local entity = self.entity\n"
                 "  entity.position += vector.create(self.speed * dt, 0, 0)\n"
                 "end\n"
                 "return Unit\n",
                 NULL));
  static spfx_entity units[UNITS];
  for (int i = 0; i < UNITS; i++) units[i] = rig_spawn(&r, NULL, 1);
  rig_tick(&r, 20);
  uint64_t calls = counter.calls;
  size_t heap = r.scripts->heap.used;
  uint64_t best = UINT64_MAX, sum = 0;
  for (int i = 0; i < 300; i++) {
    spfx_world_tick_begin(r.world);
    uint64_t start = SDL_GetTicksNS();
    spfx_scripts_tick(r.scripts, 1.0f / 60);
    uint64_t took = SDL_GetTicksNS() - start;
    best = BAS_MIN(best, took);
    sum += took;
    spfx_world_tick_end(r.world);
  }
  printf("  10,000 units: best %.3f ms, mean %.3f ms per tick\n", (double)best / 1e6, (double)sum / 300e6);
  CHECK_INT(counter.calls - calls, 0);
  CHECK_INT(r.scripts->heap.used, heap);
  for (int i = 0; i < UNITS; i += 999)
    CHECK_NEAR(spfx_transform_get(r.world, units[i])->position.x, 320, 0.01);
  CHECK_QUIET(&r);
  rig_close(&r);
}
