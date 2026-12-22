// Promise (docs/modules/world.md, section 21): 50,000 entities moved every tick cost 0.5 ms of writes, 0.5 ms
// of world matrices and 0.5 ms of blending per frame, and with 10,000 the world's share of a tick stays under
// 0.3 ms. Every tenth entity is a parent of two; the rest are flat.
#include "bench.h"

#include <spfx/world.h>

#define WARM_UP 8    // The lists of what moved reach their size before anything is measured.
#define STEP    0.5f // Metres a tick, there and back, so that nothing wanders off.

// Every tenth entity has the two that follow it as children.
static spfx_entity *fill(spfx_world *world, uint32_t count) {
  spfx_entity *all = malloc(sizeof(*all) * count);
  if (!all) return NULL;
  for (uint32_t i = 0; i < count; i++) {
    bool child = i % 10 == 1 || i % 10 == 2;
    all[i] = spfx_spawn(world, &(spfx_spawn_desc){.parent = child ? all[i - i % 10] : (spfx_entity){0},
                                                  .position = {(float)(i % 500), (float)(i / 500), 0}});
  }
  return all;
}

static bool close_to(float a, float b) {
  return a - b < 1e-3f && b - a < 1e-3f;
}

// The child moved, and so did its parent: the matrix holds both, and half a tick is drawn half way.
static bool moved_right(const spfx_world *world, spfx_entity parent, spfx_entity child, float step) {
  float expected =
      spfx_transform_get(world, parent)->position.x + spfx_transform_get(world, child)->position.x;
  return close_to(spfx_world_position(world, child).x, expected) &&
         close_to(spfx_render_position(world, child).x, expected - step);
}

static bool run(uint32_t count) {
  spfx_world *world = spfx_world_create(NULL);
  spfx_entity *all = fill(world, count);
  if (!all) return false;
  spfx_world_tick_begin(world);
  spfx_world_tick_end(world);

  bench_series begin = {0}, writes = {0}, matrices = {0}, tick = {0}, blend = {0};
  bool right = true;
  for (int round = 0; round < WARM_UP + BENCH_ROUNDS; round++) {
    float step = round % 2 ? -STEP : STEP;
    double t0 = bench_ms();
    spfx_world_tick_begin(world);
    double t1 = bench_ms();
    for (uint32_t i = 0; i < count; i++) spfx_move(world, all[i], (spfx_vec3){step, 0, 0});
    double t2 = bench_ms();
    spfx_world_tick_end(world);
    double t3 = bench_ms();
    spfx_world_frame_begin(world, 0.5f);
    spfx_world_frame_sync(world);
    double t4 = bench_ms();
    if (round == WARM_UP + BENCH_ROUNDS - 1) right = moved_right(world, all[0], all[1], step);
    double t5 = bench_ms();
    spfx_world_frame_end(world);
    double t6 = bench_ms();
    if (round < WARM_UP) continue;
    bench_add(&begin, t1 - t0);
    bench_add(&writes, t2 - t1);
    bench_add(&matrices, t3 - t2);
    bench_add(&tick, t3 - t0);
    bench_add(&blend, (t4 - t3) + (t6 - t5));
  }
  spfx_world_destroy(world);
  free(all);

  printf("-- %u entities\n", count);
  bool ok = right;
  if (!right) printf("WRONG: an entity is not where it was moved to, so the times below prove nothing.\n");
  bench_info("tick begin (settles the last tick's movement)", &begin, "ms");
#ifndef NDEBUG
  // A development build also notes who wrote each transform. The plan allows that 2 ms at 50,000 writes.
  if (count == 50000)
    ok = bench_report("writes: spfx_move, noting the author", &writes, "ms", 2, 4) && ok;
  else
    bench_info("writes: spfx_move, noting the author", &writes, "ms");
  bench_info("tick end (world matrices)", &matrices, "ms");
  bench_info("whole tick", &tick, "ms");
  bench_info("blend for one frame", &blend, "ms");
#else
  if (count == 50000) {
    ok = bench_report("writes: spfx_move", &writes, "ms", 0.5, 1) && ok;
    ok = bench_report("tick end (world matrices)", &matrices, "ms", 0.5, 1) && ok;
    bench_info("whole tick", &tick, "ms");
    ok = bench_report("blend for one frame", &blend, "ms", 0.5, 1) && ok;
  } else {
    bench_info("writes: spfx_move", &writes, "ms");
    bench_info("tick end (world matrices)", &matrices, "ms");
    ok = bench_report("whole tick: the world's share", &tick, "ms", 0.3, 0.6) && ok;
    bench_info("blend for one frame", &blend, "ms");
  }
#endif
  return ok;
}

int main(void) {
  bench_machine();
  bool ok = run(50000);
  ok = run(10000) && ok;
  return ok ? 0 : 1;
}
