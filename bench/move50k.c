// Promise (docs/modules/world.md, section 21): 50,000 entities moved every tick cost 0.5 ms of writes, 0.5 ms
// of world matrices and 0.5 ms of blending per frame, and with 10,000 the world's share of a tick stays under
// 0.3 ms. Every tenth entity is a parent of two; the rest are flat.
#include "bench.h"

#include <spfx/world.h>

#define ROUNDS  400  // Many, because on a busy machine few run undisturbed on a fast core.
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

  bench_work begin = {0}, writes = {0}, matrices = {0}, tick = {0}, sync = {0}, blend = {0};
  for (int round = 0; round < WARM_UP + ROUNDS; round++) {
    float step = round % 2 ? -STEP : STEP;
    bench_moment t0 = bench_now();
    spfx_world_tick_begin(world);
    bench_moment t1 = bench_now();
    for (uint32_t i = 0; i < count; i++) spfx_move(world, all[i], (spfx_vec3){step, 0, 0});
    bench_moment t2 = bench_now();
    spfx_world_tick_end(world);
    bench_moment t3 = bench_now();
    spfx_world_frame_begin(world, 0.5f);
    spfx_world_frame_sync(world);
    bench_moment t4 = bench_now();
    spfx_world_frame_end(world);
    bench_moment t5 = bench_now();
    if (round < WARM_UP) continue;
    bench_work_add(&begin, t0, t1);
    bench_work_add(&writes, t1, t2);
    bench_work_add(&matrices, t2, t3);
    bench_work_add(&tick, t0, t3);
    bench_work_add(&sync, t3, t4);
    bench_work_add(&blend, t3, t5);
  }
  // The last round once more, looked at while its matrices are ready to draw.
  spfx_world_frame_begin(world, 0.5f);
  spfx_world_frame_sync(world);
  bool right = moved_right(world, all[0], all[1], (WARM_UP + ROUNDS) % 2 ? STEP : -STEP);
  spfx_world_frame_end(world);
  spfx_world_destroy(world);
  free(all);

  printf("-- %u entities\n", count);
  bool ok = right;
  if (!right) printf("WRONG: an entity is not where it was moved to, so the times below prove nothing.\n");
  bench_report_work("frame sync alone (part of the blend)", &sync, count, 0, 0);
  bench_report_work("tick begin (settles the last tick's movement)", &begin, count, 0, 0);
#ifndef NDEBUG
  // A development build also notes who wrote each transform. The plan allows that 2 ms at 50,000 writes.
  if (count == 50000)
    ok = bench_report_work("writes: spfx_move, noting the author", &writes, count, 2, 4) && ok;
  else
    bench_report_work("writes: spfx_move, noting the author", &writes, count, 0, 0);
  bench_report_work("tick end (world matrices)", &matrices, count, 0, 0);
  bench_report_work("whole tick", &tick, count, 0, 0);
  bench_report_work("blend for one frame", &blend, count, 0, 0);
#else
  if (count == 50000) {
    ok = bench_report_work("writes: spfx_move", &writes, count, 0.5, 1) && ok;
    ok = bench_report_work("tick end (world matrices)", &matrices, count, 0.5, 1) && ok;
    bench_report_work("whole tick", &tick, count, 0, 0);
    ok = bench_report_work("blend for one frame", &blend, count, 0.5, 1) && ok;
  } else {
    bench_report_work("writes: spfx_move", &writes, count, 0, 0);
    bench_report_work("tick end (world matrices)", &matrices, count, 0, 0);
    ok = bench_report_work("whole tick: the world's share", &tick, count, 0.3, 0.6) && ok;
    bench_report_work("blend for one frame", &blend, count, 0, 0);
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
