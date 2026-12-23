#include "base/base.h"

#ifdef __EMSCRIPTEN__
#include <unistd.h>
#endif

// ---- Map: open addressing with linear probing and backward-shift removal, so there are no tombstones. ----

void bas_map_init(bas_map *map, spfx_allocator a) {
  *map = (bas_map){.allocator = a};
}

void bas_map_free(bas_map *map) {
  BAS_FREE_ARRAY(map->allocator, map->keys, map->capacity);
  BAS_FREE_ARRAY(map->allocator, map->values, map->capacity);
  *map = (bas_map){.allocator = map->allocator};
}

void bas_map_clear(bas_map *map) {
  if (map->capacity) memset(map->keys, 0, sizeof(uint64_t) * map->capacity);
  map->count = 0;
}

// Desktop systems load programs and place heaps at random addresses, which is what a file's author can't
// know. A web page does neither, so there the browser is asked for a random number.
static uint64_t map_seed(const void *keys) {
  static const char loaded_at = 0;
  uint64_t seed = bas_hash_u64((uintptr_t)keys) ^ (uintptr_t)&loaded_at;
#ifdef __EMSCRIPTEN__
  uint64_t random;
  if (!getentropy(&random, sizeof(random))) seed ^= random;
#endif
  return seed;
}

static uint32_t map_home(const bas_map *map, uint64_t key) {
  return (uint32_t)bas_hash_u64(key ^ map->seed) & (map->capacity - 1);
}

static uint32_t map_slot(const bas_map *map, uint64_t key) {
  uint32_t mask = map->capacity - 1, i = map_home(map, key);
  while (map->keys[i] && map->keys[i] != key) i = (i + 1) & mask;
  return i;
}

static void map_grow(bas_map *map) {
  bas_map old = *map;
  map->capacity = old.capacity ? old.capacity * 2 : 16;
  map->keys = BAS_NEW_ARRAY(map->allocator, uint64_t, map->capacity);
  map->values = BAS_NEW_ARRAY(map->allocator, uint64_t, map->capacity);
  if (!old.capacity) map->seed = map_seed(map->keys);
  for (uint32_t i = 0; i < old.capacity; i++) {
    if (!old.keys[i]) continue;
    uint32_t slot = map_slot(map, old.keys[i]);
    map->keys[slot] = old.keys[i];
    map->values[slot] = old.values[i];
  }
  BAS_FREE_ARRAY(old.allocator, old.keys, old.capacity);
  BAS_FREE_ARRAY(old.allocator, old.values, old.capacity);
}

void bas_map_set(bas_map *map, uint64_t key, uint64_t value) {
  BAS_ASSERT(key != 0, "A map key can't be zero.");
  if (!key) return;
  if (map->count >= map->capacity / 4 * 3) map_grow(map);
  uint32_t i = map_slot(map, key);
  if (!map->keys[i]) {
    map->keys[i] = key;
    map->count++;
  }
  map->values[i] = value;
}

bool bas_map_get(const bas_map *map, uint64_t key, uint64_t *value) {
  if (!map->count || !key) return false;
  uint32_t i = map_slot(map, key);
  if (!map->keys[i]) return false;
  if (value) *value = map->values[i];
  return true;
}

bool bas_map_remove(bas_map *map, uint64_t key) {
  if (!map->count || !key) return false;
  uint32_t mask = map->capacity - 1, hole = map_slot(map, key);
  if (!map->keys[hole]) return false;
  for (uint32_t i = (hole + 1) & mask; map->keys[i]; i = (i + 1) & mask) {
    uint32_t home = map_home(map, map->keys[i]);
    // Move the entry back only if the hole lies between its home and where it is now.
    if (((i - home) & mask) >= ((i - hole) & mask)) {
      map->keys[hole] = map->keys[i];
      map->values[hole] = map->values[i];
      hole = i;
    }
  }
  map->keys[hole] = 0;
  map->count--;
  return true;
}

// ---- Slots ----

void bas_slots_init(bas_slots *slots, spfx_allocator a) {
  *slots = (bas_slots){.allocator = a};
}

void bas_slots_free(bas_slots *slots) {
  BAS_FREE_ARRAY(slots->allocator, slots->generations, slots->capacity);
  BAS_FREE_ARRAY(slots->allocator, slots->next_free, slots->capacity);
  *slots = (bas_slots){.allocator = slots->allocator};
}

static uint64_t slot_handle(const bas_slots *slots, uint32_t index) {
  return (uint64_t)slots->generations[index] << 32 | (index + 1);
}

uint64_t bas_slots_add(bas_slots *slots, uint32_t *index) {
  uint32_t i;
  if (slots->first_free) {
    i = slots->first_free - 1;
    slots->first_free = slots->next_free[i];
  } else {
    if (slots->used == slots->capacity) {
      uint32_t old = slots->capacity, grown = old ? old * 2 : 64;
      BAS_ASSERT(grown > old, "Too many objects are alive at once.");
      slots->generations = bas_realloc(slots->allocator, slots->generations, sizeof(uint32_t) * old,
                                       bas_mul_size(sizeof(uint32_t), grown));
      slots->next_free = bas_realloc(slots->allocator, slots->next_free, sizeof(uint32_t) * old,
                                     bas_mul_size(sizeof(uint32_t), grown));
      memset(slots->generations + old, 0, sizeof(uint32_t) * (grown - old));
      slots->capacity = grown;
    }
    i = slots->used++;
  }
  slots->generations[i]++;
  slots->next_free[i] = 0;
  slots->live++;
  if (index) *index = i;
  return slot_handle(slots, i);
}

bool bas_slots_find(const bas_slots *slots, uint64_t handle, uint32_t *index) {
  uint32_t i = (uint32_t)handle - 1, generation = (uint32_t)(handle >> 32);
  if ((uint32_t)handle == 0 || i >= slots->used || !(generation & 1) || slots->generations[i] != generation)
    return false;
  if (index) *index = i;
  return true;
}

bool bas_slots_remove(bas_slots *slots, uint64_t handle) {
  uint32_t i;
  if (!bas_slots_find(slots, handle, &i)) return false;
  slots->live--;
  // A slot whose generation would wrap is retired, so an old handle can never come back to life.
  if (++slots->generations[i] == 0) return true;
  slots->next_free[i] = slots->first_free;
  slots->first_free = i + 1;
  return true;
}

uint64_t bas_slots_handle_at(const bas_slots *slots, uint32_t index) {
  return index < slots->used && (slots->generations[index] & 1) ? slot_handle(slots, index) : 0;
}
