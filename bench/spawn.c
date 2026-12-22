// Promise (docs/modules/world.md, section 21): instantiating a prefab of 100 entities takes under 20
// microseconds. Removing one has no promise; it is measured too, because a game does both all the time.
#include "bench.h"

#include <spfx/cooked.h>
#include <spfx/sprite.h>

#define ENTITIES 100
#define WARM_UP  8

static double now_us(void) {
  return bench_ms() * 1000.0;
}

// A root with nine arms of ten parts. A bare prefab is transforms only; a dressed one is what a project
// cooks: every entity has a name, a permanent id and a sprite.
static spfx_prefab *make_prefab(const spfx_registry *registry, bool dressed) {
  spfx_world *source = spfx_world_create(NULL);
  spfx_entity root = {0}, arm = {0};
  for (int i = 0; i < ENTITIES; i++) {
    char name[16];
    snprintf(name, sizeof(name), "Part %d", i);
    spfx_entity parent = i == 0 ? (spfx_entity){0} : (i - 1) % 11 == 0 ? root : arm;
    spfx_entity e = spfx_spawn(source, &(spfx_spawn_desc){.name = dressed ? name : NULL,
                                                          .parent = parent,
                                                          .position = {(float)(i % 10), (float)(i / 10), 0},
                                                          .stable_id = {dressed ? 1000u + (uint64_t)i : 0}});
    if (i == 0) root = e;
    if (i && (i - 1) % 11 == 0) arm = e;
    if (dressed) spfx_sprite_add(source, e, NULL);
  }
  spfx_bytes blob = spfx_cook(source, root, (spfx_id){dressed ? 77u : 78u}, (spfx_allocator){0});
  spfx_prefab *prefab = blob.len ? spfx_prefab_load(registry, blob, (spfx_diag_sink){0}) : NULL;
  spfx_cooked_free((spfx_allocator){0}, blob);
  spfx_world_destroy(source);
  return prefab;
}

static void tick(spfx_world *world) {
  spfx_world_tick_begin(world);
  spfx_world_tick_end(world);
}

static uint32_t subtree(const spfx_world *world, spfx_entity top) {
  uint32_t count = 1;
  for (spfx_entity child = spfx_first_child(world, top); child.id; child = spfx_next_sibling(world, child))
    count += subtree(world, child);
  return count;
}

static bool run(const char *title, bool dressed) {
  spfx_world *world = spfx_world_create(NULL);
  spfx_prefab *prefab = make_prefab(spfx_world_registry(world), dressed);
  // One instance stays, so that the measured ones are a second bullet or enemy and not the first: ids that
  // are taken have to be made anew.
  spfx_entity kept = prefab ? spfx_instantiate(world, prefab, NULL) : (spfx_entity){0};
  tick(world);
  bool right = kept.id && subtree(world, kept) == ENTITIES;

  bench_series instantiate = {0}, compose = {0}, despawn = {0}, reclaim = {0};
  for (int round = 0; right && round < WARM_UP + BENCH_ROUNDS; round++) {
    spfx_world_tick_begin(world);
    double t0 = now_us();
    spfx_entity made = spfx_instantiate(world, prefab, NULL);
    double t1 = now_us();
    spfx_world_tick_end(world);
    double t2 = now_us();
    right = made.id && subtree(world, made) == ENTITIES &&
            spfx_count(world, SPFX_TYPE_SPRITE) == (dressed ? 2u * ENTITIES : 0u);
    spfx_world_tick_begin(world);
    double t3 = now_us();
    spfx_despawn(world, made);
    double t4 = now_us();
    spfx_world_tick_end(world);
    double t5 = now_us();
    right = right && !spfx_alive(world, made) &&
            spfx_count(world, SPFX_TYPE_SPRITE) == (dressed ? (uint32_t)ENTITIES : 0u);
    if (round < WARM_UP) continue;
    bench_add(&instantiate, t1 - t0);
    bench_add(&compose, t2 - t1);
    bench_add(&despawn, t4 - t3);
    bench_add(&reclaim, t5 - t4);
  }

  printf("-- %s\n", title);
  if (!right) printf("WRONG: the prefab did not appear or go as a whole, so nothing was measured.\n");
  bool ok = right && bench_report("instantiate 100 entities", &instantiate, "us", 20, 40);
  if (right) {
    bench_info("then the tick that places them (world matrices)", &compose, "us");
    bench_info("despawn the 100 (the call)", &despawn, "us");
    bench_info("then the tick that frees them", &reclaim, "us");
  }
  spfx_prefab_destroy(prefab);
  spfx_world_destroy(world);
  return ok;
}

int main(void) {
  bench_machine();
  bool ok = run("bare: transforms only", false);
  ok = run("dressed: a name, a permanent id and a sprite each", true) && ok;
  return ok ? 0 : 1;
}
