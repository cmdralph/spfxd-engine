#include "base/base.h"
#include "test.h"

#include <stdlib.h>

// Counts what is outstanding, so every test also proves that nothing leaks.
typedef struct {
  long long bytes;
  int calls;
} heap;
static void *heap_fn(void *user, void *ptr, size_t old_size, size_t new_size) {
  heap *h = user;
  h->bytes += (long long)new_size - (long long)old_size;
  h->calls++;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  return realloc(ptr, new_size);
}

TEST(arena_reuses_blocks_after_reset) {
  heap h = {0};
  bas_arena arena;
  bas_arena_init(&arena, (spfx_allocator){heap_fn, &h}, 256);
  for (int round = 0; round < 3; round++) {
    int calls = h.calls;
    for (int i = 0; i < 40; i++) {
      unsigned char *p = bas_arena_alloc_zero(&arena, (size_t)(i * 7 + 1));
      CHECK((uintptr_t)p % 16 == 0);
      CHECK(p[0] == 0 && p[i * 7] == 0);
      memset(p, 0xaa, (size_t)(i * 7 + 1));
    }
    if (round > 0) CHECK_INT(h.calls, calls);
    bas_arena_reset(&arena);
  }
  bas_arena_free(&arena);
  CHECK_INT(h.bytes, 0);
}

// A text that grows by a character a frame, or a scene that gains a sprite: several arrays in one arena, all
// a little larger each round.
TEST(arena_that_grows_slowly_holds_a_bounded_amount) {
  static const size_t sizes[] = {4, 4, 1, 1, 32, 4, 4, 16}; // Bytes per item of each array.
  heap h = {0};
  bas_arena arena;
  bas_arena_init(&arena, (spfx_allocator){heap_fn, &h}, 0);
  for (size_t items = 1000; items <= 70000; items += 7) {
    bas_arena_reset(&arena);
    size_t need = 0;
    for (int i = 0; i < BAS_COUNT(sizes); i++) {
      memset(bas_arena_alloc(&arena, items * sizes[i]), 0, items * sizes[i]);
      need += items * sizes[i];
    }
    if ((size_t)h.bytes > 4 * need + 4 * 65536) {
      test_fail(__FILE__, __LINE__, "%zu items need %zu bytes and the arena holds %lld", items, need,
                h.bytes);
      break;
    }
  }
  // The same round again takes nothing new.
  int calls = 0;
  for (int round = 0; round < 3; round++) {
    bas_arena_reset(&arena);
    for (int i = 0; i < BAS_COUNT(sizes); i++) bas_arena_alloc(&arena, 70000 * sizes[i]);
    if (!round) calls = h.calls;
  }
  CHECK_INT(h.calls, calls);
  bas_arena_free(&arena);
  CHECK_INT(h.bytes, 0);
}

TEST(arena_restore_gives_back_only_what_came_after) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 128);
  char *kept = bas_arena_printf(&arena, "%d coins", 7);
  bas_arena_mark mark = bas_arena_save(&arena);
  for (int i = 0; i < 20; i++) memset(bas_arena_alloc(&arena, 100), 1, 100);
  bas_arena_restore(&arena, mark);
  memset(bas_arena_alloc(&arena, 64), 2, 64);
  CHECK_STR(kept, "7 coins");
  bas_arena_free(&arena);
}

TEST(array_grows_and_keeps_items) {
  heap h = {0};
  spfx_allocator a = {heap_fn, &h};
  BAS_ARRAY(int) numbers = {0};
  for (int i = 0; i < 1000; i++) BAS_PUSH(a, &numbers, i * 3);
  CHECK_INT(numbers.count, 1000);
  for (int i = 0; i < 1000; i++) CHECK_INT(numbers.items[i], i * 3);
  BAS_ARRAY_FREE(a, &numbers);
  CHECK_INT(h.bytes, 0);
}

TEST(map_matches_a_plain_table_under_random_use) {
  heap h = {0};
  bas_map map;
  bas_map_init(&map, (spfx_allocator){heap_fn, &h});
  static uint64_t table[512];
  memset(table, 0, sizeof(table));
  uint64_t r = 12345;
  int live = 0;
  for (int i = 0; i < 20000; i++) {
    r = bas_hash_u64(r + 1);
    uint64_t key = r % 511 + 1;
    if (r >> 40 & 1) {
      if (!table[key]) live++;
      table[key] = r | 1;
      bas_map_set(&map, key, r | 1);
    } else {
      CHECK(bas_map_remove(&map, key) == (table[key] != 0));
      if (table[key]) live--;
      table[key] = 0;
    }
  }
  CHECK_INT(map.count, live);
  for (uint64_t key = 1; key < 512; key++) {
    uint64_t value = 0;
    CHECK(bas_map_get(&map, key, &value) == (table[key] != 0));
    CHECK(value == table[key]);
  }
  CHECK(!bas_map_get(&map, 0, NULL));
  bas_map_free(&map);
  CHECK_INT(h.bytes, 0);
}

// The longest stretch of taken slots, which is what a lookup may have to walk.
static uint32_t longest_run(const bas_map *map) {
  uint32_t longest = 0, run = 0;
  for (uint32_t i = 0; i < 2 * map->capacity; i++) {
    run = map->keys[i % map->capacity] ? run + 1 : 0;
    if (run > longest) longest = run;
  }
  return longest;
}

// Keys a file's author can work out: their public hashes all start at one of 64 neighbouring slots.
TEST(map_stays_fast_with_keys_chosen_to_collide) {
  enum { KEYS = 2000 };
  static uint64_t keys[KEYS];
  for (uint64_t key = 1, found = 0; found < KEYS; key++)
    if ((bas_hash_u64(key) & 0xffff) < 64) keys[found++] = key;
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  bas_map map, other;
  bas_map_init(&map, a);
  bas_map_init(&other, a);
  for (int i = 0; i < KEYS; i++) {
    bas_map_set(&map, keys[i], (uint64_t)i);
    bas_map_set(&other, keys[i], (uint64_t)i);
  }
  CHECK(longest_run(&map) < 200);
  // Each map places them its own way, so nothing learnt from one says where they land in another.
  CHECK_INT(other.capacity, map.capacity);
  CHECK(memcmp(map.keys, other.keys, sizeof(*map.keys) * map.capacity) != 0);
  for (int i = 0; i < KEYS; i += 2) CHECK(bas_map_remove(&map, keys[i]));
  for (int i = 0; i < KEYS; i++) {
    uint64_t value = 0;
    CHECK(bas_map_get(&map, keys[i], &value) == (i % 2 == 1));
    CHECK(value == (i % 2 ? (uint64_t)i : 0));
  }
  bas_map_free(&map);
  bas_map_free(&other);
}

TEST(slots_never_revive_an_old_handle) {
  bas_slots slots;
  bas_slots_init(&slots, bas_allocator_or_default((spfx_allocator){0}));
  uint32_t index, again;
  uint64_t first = bas_slots_add(&slots, &index);
  CHECK(bas_slots_find(&slots, first, NULL));
  CHECK(bas_slots_remove(&slots, first));
  CHECK(!bas_slots_remove(&slots, first));
  uint64_t second = bas_slots_add(&slots, &again);
  CHECK_INT(again, index);
  CHECK(second != first);
  CHECK(!bas_slots_find(&slots, first, NULL));
  CHECK(bas_slots_handle_at(&slots, index) == second);
  CHECK(!bas_slots_find(&slots, 0, NULL));
  CHECK(!bas_slots_find(&slots, UINT64_MAX, NULL));
  CHECK(!bas_slots_find(&slots, 1, NULL)); // Generation zero is never handed out.
  bas_slots_free(&slots);
}

TEST(slots_retire_when_generations_run_out) {
  bas_slots slots;
  bas_slots_init(&slots, bas_allocator_or_default((spfx_allocator){0}));
  uint32_t index;
  bas_slots_remove(&slots, bas_slots_add(&slots, &index));
  slots.generations[index] = UINT32_MAX - 1;
  uint64_t last = bas_slots_add(&slots, NULL);
  CHECK(bas_slots_remove(&slots, last));
  uint32_t next;
  bas_slots_add(&slots, &next);
  CHECK(next != index);
  bas_slots_free(&slots);
}
