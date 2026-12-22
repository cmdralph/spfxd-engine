#include "base/base.h"

#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#include <malloc.h>
#endif

_Noreturn void bas_assert_failed(const char *cond, const char *message, const char *file, int line) {
  fprintf(stderr, "%s:%d: %s\n  This check failed: %s\n", file, line, message, cond);
  fflush(stderr);
  abort();
}

static _Noreturn void out_of_memory(size_t size) {
  fprintf(stderr, "The program ran out of memory while asking for %zu bytes.\n", size);
  fflush(stderr);
  abort();
}

// The C heap already aligns to 16 bytes on every 64-bit system the engine supports. 32-bit web and Windows
// builds only promise 8, so those go through the aligned functions.
static void *heap_fn(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)user;
#if defined(_WIN32)
  (void)old_size;
  if (new_size == 0) {
    _aligned_free(ptr);
    return NULL;
  }
  return _aligned_realloc(ptr, new_size, 16);
#elif defined(__wasm32__)
  if (new_size == 0) {
    free(ptr);
    return NULL;
  }
  void *grown = aligned_alloc(16, (new_size + 15) & ~(size_t)15);
  if (grown && ptr) {
    memcpy(grown, ptr, old_size < new_size ? old_size : new_size);
    free(ptr);
  }
  return grown;
#else
  (void)old_size;
  if (new_size == 0) {
    free(ptr);
    return NULL;
  }
  return realloc(ptr, new_size);
#endif
}

spfx_allocator bas_allocator_or_default(spfx_allocator a) {
  return a.fn ? a : (spfx_allocator){heap_fn, NULL};
}

void *bas_alloc(spfx_allocator a, size_t size) {
  if (size == 0) return NULL;
  void *ptr = a.fn(a.user, NULL, 0, size);
  if (!ptr) out_of_memory(size);
  return ptr;
}

void *bas_alloc_zero(spfx_allocator a, size_t size) {
  void *ptr = bas_alloc(a, size);
  if (ptr) memset(ptr, 0, size);
  return ptr;
}

void *bas_realloc(spfx_allocator a, void *ptr, size_t old_size, size_t new_size) {
  if (!ptr) return bas_alloc(a, new_size);
  if (new_size == 0) {
    bas_free(a, ptr, old_size);
    return NULL;
  }
  void *grown = a.fn(a.user, ptr, old_size, new_size);
  if (!grown) out_of_memory(new_size);
  return grown;
}

void bas_free(spfx_allocator a, void *ptr, size_t size) {
  if (ptr) a.fn(a.user, ptr, size, 0);
}

size_t bas_mul_size(size_t a, size_t b) {
  size_t result;
  if (__builtin_mul_overflow(a, b, &result)) out_of_memory(SIZE_MAX);
  return result;
}

void *bas_array_grow(spfx_allocator a, void *items, int *capacity, int needed, size_t item_size) {
  int64_t grown = (int64_t)*capacity + *capacity / 2 + 8;
  if (grown < needed) grown = needed;
  if (grown > INT32_MAX) grown = INT32_MAX;
  if (needed > grown) out_of_memory(SIZE_MAX);
  items = bas_realloc(a, items, item_size * (size_t)*capacity, bas_mul_size(item_size, (size_t)grown));
  *capacity = (int)grown;
  return items;
}

// ---- Arena ----

struct bas_arena_block {
  struct bas_arena_block *next;
  size_t size; // Usable bytes after the header.
};
#define BLOCK_HEADER ((sizeof(struct bas_arena_block) + 15) & ~(size_t)15)

void bas_arena_init(bas_arena *arena, spfx_allocator a, size_t block_size) {
  *arena = (bas_arena){.allocator = a, .block_size = block_size ? block_size : 64 * 1024};
}

void bas_arena_free(bas_arena *arena) {
  for (struct bas_arena_block *b = arena->first, *next; b; b = next) {
    next = b->next;
    bas_free(arena->allocator, b, BLOCK_HEADER + b->size);
  }
  arena->first = arena->current = NULL;
  arena->used = 0;
}

void bas_arena_reset(bas_arena *arena) {
  arena->current = arena->first;
  arena->used = 0;
}

bas_arena_mark bas_arena_save(const bas_arena *arena) {
  return (bas_arena_mark){arena->current, arena->used};
}

void bas_arena_restore(bas_arena *arena, bas_arena_mark mark) {
  arena->current = mark.block ? mark.block : arena->first;
  arena->used = mark.block ? mark.used : 0;
}

// An allocation too large for the usual block gets one of the next power of two, so that one growing slowly
// finds room in it for many rounds.
static size_t large_block(size_t usual, size_t size) {
  if (size <= usual) return usual;
  size_t rounded = 1024;
  while (rounded < size) rounded *= 2; // No overflow: size is at most half of SIZE_MAX.
  return rounded;
}

void *bas_arena_alloc(bas_arena *arena, size_t size) {
  if (size > SIZE_MAX / 2) out_of_memory(size);
  size = (size + 15) & ~(size_t)15;
  while (!arena->current || size > arena->current->size - arena->used) {
    struct bas_arena_block **link = arena->current ? &arena->current->next : &arena->first;
    // Nothing after the current block is in use. A kept block that's too small is given back rather than kept
    // behind a new one, or a text that grows a little every frame would hold every size it has had.
    while (*link && (*link)->size < size) {
      struct bas_arena_block *small = *link;
      *link = small->next;
      bas_free(arena->allocator, small, BLOCK_HEADER + small->size);
    }
    if (!*link) {
      size_t block_size = large_block(arena->block_size, size);
      struct bas_arena_block *b = bas_alloc(arena->allocator, BLOCK_HEADER + block_size);
      *b = (struct bas_arena_block){NULL, block_size};
      *link = b;
    }
    arena->current = *link;
    arena->used = 0;
  }
  void *ptr = (char *)arena->current + BLOCK_HEADER + arena->used;
  arena->used += size;
  return ptr;
}

void *bas_arena_alloc_zero(bas_arena *arena, size_t size) {
  return memset(bas_arena_alloc(arena, size), 0, size);
}

char *bas_arena_strdup(bas_arena *arena, spfx_str text) {
  char *copy = bas_arena_alloc(arena, text.len + 1);
  if (text.len) memcpy(copy, text.ptr, text.len);
  copy[text.len] = 0;
  return copy;
}

char *bas_arena_vprintf(bas_arena *arena, const char *format, va_list args) {
  va_list again;
  va_copy(again, args);
  int len = vsnprintf(NULL, 0, format, args);
  char *text = bas_arena_alloc(arena, len > 0 ? (size_t)len + 1 : 1);
  text[0] = 0;
  if (len > 0) vsnprintf(text, (size_t)len + 1, format, again);
  va_end(again);
  return text;
}

char *bas_arena_printf(bas_arena *arena, const char *format, ...) {
  va_list args;
  va_start(args, format);
  char *text = bas_arena_vprintf(arena, format, args);
  va_end(args);
  return text;
}
