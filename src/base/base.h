// Private building blocks for every module: memory, arrays, maps, handles, text and hashing.
#ifndef BAS_BASE_H
#define BAS_BASE_H

#include <spfx/base.h>
#include <stdarg.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#define _Noreturn [[noreturn]]
#endif

#ifdef NDEBUG
#define BAS_ASSERT(cond, message) ((void)sizeof(cond))
#else
#define BAS_ASSERT(cond, message) ((cond) ? (void)0 : bas_assert_failed(#cond, message, __FILE__, __LINE__))
#endif
_Noreturn void bas_assert_failed(const char *cond, const char *message, const char *file, int line);

#define BAS_COUNT(array) ((int)(sizeof(array) / sizeof((array)[0])))
#define BAS_MIN(a, b)    ((a) < (b) ? (a) : (b))
#define BAS_MAX(a, b)    ((a) > (b) ? (a) : (b))

// ---- Memory
// ------------------------------------------------------------------------------------------------

// The allocator to use for a descriptor field that may be zero: the C heap by default.
spfx_allocator bas_allocator_or_default(spfx_allocator a);

// These never return NULL for a non-zero size. Running out of memory ends the program with a message, because
// nothing sensible can follow. Sizes from outside data must be checked against a limit before they get here.
void *bas_alloc(spfx_allocator a, size_t size);      // Not cleared.
void *bas_alloc_zero(spfx_allocator a, size_t size); // Cleared.
void *bas_realloc(spfx_allocator a, void *ptr, size_t old_size, size_t new_size);
void bas_free(spfx_allocator a, void *ptr, size_t size);

#define BAS_NEW(a, type)          ((type *)bas_alloc_zero((a), sizeof(type)))
#define BAS_DELETE(a, ptr)        bas_free((a), (ptr), sizeof(*(ptr)))
#define BAS_NEW_ARRAY(a, type, n) ((type *)bas_alloc_zero((a), bas_mul_size(sizeof(type), (size_t)(n))))
#define BAS_FREE_ARRAY(a, ptr, n) bas_free((a), (ptr), sizeof(*(ptr)) * (size_t)(n))

// Multiplies sizes, ending the program instead of wrapping around.
size_t bas_mul_size(size_t a, size_t b);

// Memory released all at once. Blocks are kept after a reset, so a steady frame allocates nothing.
typedef struct bas_arena {
  spfx_allocator allocator;
  struct bas_arena_block *first, *current;
  size_t used; // Bytes used in the current block.
  size_t block_size;
} bas_arena;

typedef struct bas_arena_mark {
  struct bas_arena_block *block;
  size_t used;
} bas_arena_mark;

void bas_arena_init(bas_arena *arena, spfx_allocator a, size_t block_size); // block_size 0 means 64 KB.
void bas_arena_free(bas_arena *arena);
void bas_arena_reset(bas_arena *arena);
bas_arena_mark bas_arena_save(const bas_arena *arena);
void bas_arena_restore(bas_arena *arena, bas_arena_mark mark);
void *bas_arena_alloc(bas_arena *arena, size_t size);      // 16-byte aligned, not cleared.
void *bas_arena_alloc_zero(bas_arena *arena, size_t size); // 16-byte aligned, cleared.
char *bas_arena_strdup(bas_arena *arena, spfx_str text);
char *bas_arena_printf(bas_arena *arena, const char *format, ...) SPFX_PRINTF(2, 3);
char *bas_arena_vprintf(bas_arena *arena, const char *format, va_list args) SPFX_PRINTF(2, 0);

#define BAS_ARENA_ARRAY(arena, type, n)                                                                      \
  ((type *)bas_arena_alloc_zero((arena), bas_mul_size(sizeof(type), (size_t)(n))))

// ---- Growing arrays
// ----------------------------------------------------------------------------------------

// Declares a struct with items, count and capacity: BAS_ARRAY(int) numbers = {0};
#define BAS_ARRAY(type)                                                                                      \
  struct {                                                                                                   \
    type *items;                                                                                             \
    int count, capacity;                                                                                     \
  }

#define BAS_PUSH(a, array, ...)                                                                              \
  (BAS_RESERVE(a, array, (array)->count + 1), (array)->items[(array)->count++] = (__VA_ARGS__))
#define BAS_RESERVE(a, array, n)                                                                             \
  ((n) > (array)->capacity ? (void)((array)->items = bas_array_grow((a), (array)->items, &(array)->capacity, \
                                                                    (n), sizeof((array)->items[0])))         \
                           : (void)0)
#define BAS_ARRAY_FREE(a, array)                                                                             \
  (bas_free((a), (array)->items, sizeof((array)->items[0]) * (size_t)(array)->capacity),                     \
   (array)->items = NULL, (array)->count = (array)->capacity = 0)
// C++ has no implicit conversion from void *, so shims reserve with this one.
#define BAS_RESERVE_CXX(a, array, n)                                                                         \
  ((n) > (array)->capacity                                                                                   \
       ? (void)((array)->items = static_cast<decltype((array)->items)>(bas_array_grow(                       \
                    (a), (array)->items, &(array)->capacity, (n), sizeof((array)->items[0]))))               \
       : (void)0)
void *bas_array_grow(spfx_allocator a, void *items, int *capacity, int needed, size_t item_size);

// ---- Hash map from a non-zero 64-bit key to a 64-bit value
// -------------------------------------------------

typedef struct bas_map {
  spfx_allocator allocator;
  uint64_t *keys, *values;
  uint32_t count, capacity; // Capacity is zero or a power of two.
} bas_map;

void bas_map_init(bas_map *map, spfx_allocator a);
void bas_map_free(bas_map *map);
void bas_map_clear(bas_map *map);
void bas_map_set(bas_map *map, uint64_t key, uint64_t value);
bool bas_map_get(const bas_map *map, uint64_t key, uint64_t *value); // value may be NULL.
bool bas_map_remove(bas_map *map, uint64_t key);

// ---- Slots with generational handles
// -----------------------------------------------------------------------

// Hands out indexes for arrays kept elsewhere. A handle is the generation in the high half and index + 1 in
// the low half, so zero is never valid and a freed handle stays dead when its index is used again.
typedef struct bas_slots {
  spfx_allocator allocator;
  uint32_t *generations; // Odd while the slot is in use.
  uint32_t *next_free;
  uint32_t first_free; // Index + 1, or zero.
  uint32_t used, capacity, live;
} bas_slots;

void bas_slots_init(bas_slots *slots, spfx_allocator a);
void bas_slots_free(bas_slots *slots);
uint64_t bas_slots_add(bas_slots *slots, uint32_t *index);
bool bas_slots_remove(bas_slots *slots, uint64_t handle);
bool bas_slots_find(const bas_slots *slots, uint64_t handle, uint32_t *index); // index may be NULL.
uint64_t bas_slots_handle_at(const bas_slots *slots, uint32_t index);          // Zero if the slot is free.

// ---- Text and hashing
// --------------------------------------------------------------------------------------

spfx_str bas_str(const char *text); // NULL gives an empty string.
bool bas_str_eq(spfx_str a, spfx_str b);

// Reads one code point and moves past it. Broken bytes read as U+FFFD, one byte at a time, so any input ends.
// Returns 0 at the end of the text.
uint32_t bas_utf8_next(spfx_str text, size_t *offset);
int bas_utf8_encode(uint32_t code_point, char out[4]); // Bytes written.
bool bas_utf8_valid(spfx_str text);

// Fast, well-mixed and the same on every platform. Not safe against someone crafting collisions.
uint64_t bas_hash(const void *data, size_t size, uint64_t seed);
static inline uint64_t bas_hash_str(spfx_str s) {
  return bas_hash(s.ptr, s.len, 0);
}
uint64_t bas_hash_u64(uint64_t value);

// ---- Diagnostics
// -------------------------------------------------------------------------------------------

// Fills in the message from a format and delivers the diagnostic. A sink without a function prints to stderr.
void bas_report(spfx_diag_sink sink, spfx_diag diag, const char *format, ...) SPFX_PRINTF(3, 4);

#ifdef __cplusplus
}
#endif
#endif
