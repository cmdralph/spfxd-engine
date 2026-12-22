// The tick of 10,000 scripted objects, each of which reads its position and a field and writes its position:
// 2 ms on an Apple M5 (docs/modules/scripting.md).
#include "bench.h"
#include "script_blob/payload.h"

#include "luacode.h"

#define UNITS     10000
#define PER_ROUND 10 // Ticks whose middle is one value of the series.

static const char source[] = "local Unit = {}\n"
                             "function Unit.tick(self, dt)\n"
                             "  local entity = self.entity\n"
                             "  entity.position += vector.create(self.speed * dt, 0, 0)\n"
                             "end\n"
                             "return Unit\n";

static spfx_bytes build(void) {
  lua_CompileOptions options = {.optimizationLevel = 1, .debugLevel = 1};
  size_t size;
  char *code = luau_compile(source, strlen(source), &options, &size);
  if (!code) abort();
  payload_desc desc = {
      .id = 1,
      .path = "scripts/unit.luau",
      .code = {(const uint8_t *)code, size},
      .fields = {{.name = "speed", .kind = SPFX_KIND_F64, .number = {60}}},
  };
  spfx_bytes payload = payload_build(&desc);
  free(code);
  return payload;
}

int main(void) {
  spfx_world *world = spfx_world_create(&(spfx_world_desc){0});
  spfx_scripts *scripts = spfx_scripts_create(world, NULL);
  spfx_bytes payload = build();
  if (!scripts || !spfx_scripts_load(scripts, &payload, 1, NULL)) return 1;
  free((void *)payload.ptr);
  spfx_type type = spfx_scripts_type(scripts, (spfx_id){1});
  spfx_entity last = {0};
  for (int i = 0; i < UNITS; i++) {
    last = spfx_spawn(world, &(spfx_spawn_desc){0});
    spfx_add(world, last, type, NULL);
  }
  bench_series series = {0};
  int ticks = 0;
  for (int round = -6; round < BENCH_ROUNDS; round++) { // The first second is for warming up.
    double took[PER_ROUND];
    for (int i = 0; i < PER_ROUND; i++, ticks++) {
      spfx_world_tick_begin(world);
      double start = bench_ms();
      spfx_scripts_tick(scripts, 1.0f / 60);
      took[i] = bench_ms() - start;
      spfx_world_tick_end(world);
    }
    qsort(took, PER_ROUND, sizeof(double), bench_order);
    if (round >= 0) bench_add(&series, took[PER_ROUND / 2]);
  }
  bool good = bench_report("script10k: one tick", &series, "ms", 2, 3);
  float x = spfx_transform_get(world, last)->position.x;
  if (x < (float)ticks - 1 || x > (float)ticks + 1) { // One unit per tick.
    printf("script10k: the objects did not move as they should: %g\n", (double)x);
    good = false;
  }
  spfx_scripts_destroy(scripts);
  spfx_world_destroy(world);
  return good ? 0 : 1;
}
