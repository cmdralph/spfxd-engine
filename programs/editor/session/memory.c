// Growing lists, and text that lives until the next update.
#include "internal.h"

#include <stdarg.h>
#include <stdlib.h>

#define BLOCK_SIZE ((size_t)16 * 1024)
// Of a block's header, so that what follows is aligned.
#define HEADER ((sizeof(ses_block) + 15) & ~(size_t)15)

static void *resize(spfx_allocator a, void *ptr, size_t old_size, size_t new_size) {
  void *out = a.fn(a.user, ptr, old_size, new_size);
  if (out) return out;
  fputs("The editor ran out of memory.\n", stderr);
  abort();
}

void *ses_resize(spfx_allocator a, void *items, size_t *capacity, size_t needed, size_t item_size) {
  if (needed <= *capacity) return items;
  size_t grown = *capacity ? *capacity * 2 : 8;
  if (grown < needed) grown = needed;
  if (grown > SIZE_MAX / item_size) {
    fputs("The editor was asked for an impossible amount of memory.\n", stderr);
    abort();
  }
  items = resize(a, items, *capacity * item_size, grown * item_size);
  *capacity = grown;
  return items;
}

void *ses_make(spfx_allocator a, size_t size) {
  return memset(resize(a, NULL, 0, size), 0, size);
}

void ses_release(spfx_allocator a, void *items, size_t bytes) {
  if (items) a.fn(a.user, items, bytes, 0);
}

void *ses_arena_alloc(ses_arena *arena, size_t size) {
  size = (size + 15) & ~(size_t)15;
  // Blocks that are left over from a busier update are used again before a new one is made.
  while (arena->now && arena->now->size - arena->now->used < size && arena->now->next) {
    arena->now = arena->now->next;
    arena->now->used = 0;
  }
  if (!arena->now || arena->now->size - arena->now->used < size) {
    size_t room = size > BLOCK_SIZE ? size : BLOCK_SIZE;
    ses_block *block = resize(arena->a, NULL, 0, HEADER + room);
    *block = (ses_block){.size = room};
    if (arena->now)
      arena->now->next = block;
    else
      arena->first = block;
    arena->now = block;
  }
  void *out = (char *)arena->now + HEADER + arena->now->used;
  arena->now->used += size;
  return size ? memset(out, 0, size) : out;
}

void ses_arena_reset(ses_arena *arena) {
  arena->now = arena->first;
  if (arena->now) arena->now->used = 0;
}

void ses_arena_free(ses_arena *arena) {
  for (ses_block *block = arena->first; block;) {
    ses_block *next = block->next;
    ses_release(arena->a, block, HEADER + block->size);
    block = next;
  }
  arena->first = arena->now = NULL;
}

char *ses_text(ses_arena *arena, const char *format, ...) {
  va_list args, again;
  va_start(args, format);
  va_copy(again, args);
  int length = vsnprintf(NULL, 0, format, args);
  va_end(args);
  char *out = ses_arena_alloc(arena, length > 0 ? (size_t)length + 1 : 1);
  if (length > 0) vsnprintf(out, (size_t)length + 1, format, again);
  va_end(again);
  return out;
}

char *ses_copy(spfx_allocator a, const char *text) {
  if (!text) return NULL;
  size_t size = strlen(text) + 1;
  return memcpy(resize(a, NULL, 0, size), text, size);
}

void ses_copy_free(spfx_allocator a, char *text) {
  if (text) ses_release(a, text, strlen(text) + 1);
}
