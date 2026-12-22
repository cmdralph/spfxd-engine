// Script memory: pools the two page sizes Luau asks for most, and refuses to go past the limit. A refusal is
// an ordinary error inside the script; nothing here ends the program.
#include "script/script.h"

// Luau's page sizes, less the room it leaves for an allocator's own header.
static const size_t page_sizes[2] = {(16 << 10) - 24, (32 << 10) - 24};
#define HEAP_MAX_FREE 64u // Pages of each size kept for reuse.

static int page_class(size_t size) {
  return size == page_sizes[0] ? 0 : size == page_sizes[1] ? 1 : -1;
}

void scr_heap_init(scr_heap *heap, spfx_allocator base, size_t limit, uint64_t *next_check) {
  *heap = (scr_heap){
      .base = base, .limit = limit, .burst = limit, .next_check = next_check, .reserve = SCR_RESERVE};
}

void scr_heap_free(scr_heap *heap) {
  for (int c = 0; c < 2; c++) {
    while (heap->free_pages[c]) {
      void *page = heap->free_pages[c];
      memcpy(&heap->free_pages[c], page, sizeof(void *));
      heap->base.fn(heap->base.user, page, page_sizes[c], 0);
    }
    heap->free_count[c] = 0;
  }
}

static void *take(scr_heap *heap, size_t size) {
  int c = page_class(size);
  if (c < 0 || !heap->free_pages[c]) return heap->base.fn(heap->base.user, NULL, 0, size);
  void *page = heap->free_pages[c];
  memcpy(&heap->free_pages[c], page, sizeof(void *)); // A free page starts with the address of the next.
  heap->free_count[c]--;
  return page;
}

static void give(scr_heap *heap, void *ptr, size_t size) {
  int c = page_class(size);
  if (c < 0 || heap->free_count[c] >= HEAP_MAX_FREE) {
    heap->base.fn(heap->base.user, ptr, size, 0);
    return;
  }
  memcpy(ptr, &heap->free_pages[c], sizeof(void *));
  heap->free_pages[c] = ptr;
  heap->free_count[c]++;
}

// Whether this many more bytes may be taken. Nothing can be collected here, inside an allocation, so going
// over the limit is allowed for as long as it takes to reach a place where it can.
static bool may_grow(scr_heap *heap, size_t by) {
  size_t limit = heap->limit + (heap->reserve_open ? heap->reserve : 0);
  if (heap->used <= limit && by <= limit - heap->used) return true;
  size_t beyond = heap->used > limit ? heap->used - limit : 0,
         room = heap->used > limit ? 0 : limit - heap->used;
  if (beyond > heap->burst || by - room > heap->burst - beyond) return false;
  heap->over = true;
  *heap->next_check = 0;
  return true;
}

void *scr_heap_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  scr_heap *heap = user;
  if (!ptr) old_size = 0;
  if (!new_size) {
    if (ptr) give(heap, ptr, old_size);
    heap->used -= old_size;
    return NULL;
  }
  if (new_size > old_size && !may_grow(heap, new_size - old_size)) return NULL;
  void *out;
  if (ptr && page_class(old_size) < 0 && page_class(new_size) < 0) {
    out = heap->base.fn(heap->base.user, ptr, old_size, new_size);
  } else {
    out = take(heap, new_size);
    if (out && ptr) {
      memcpy(out, ptr, BAS_MIN(old_size, new_size));
      give(heap, ptr, old_size);
    }
  }
  if (!out) return NULL;
  heap->used = heap->used - old_size + new_size;
  heap->peak = BAS_MAX(heap->peak, heap->used);
  return out;
}
