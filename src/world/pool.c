#include "world/wld_internal.h"

wld_pool *wld_pool_of(spfx_world *w, spfx_type type) {
  if (w->pools[type]) return w->pools[type];
  wld_pool *pool = BAS_NEW(w->allocator, wld_pool);
  pool->type = type;
  pool->size = wld_type_info(w->registry, type)->size;
  w->pools[type] = pool;
  return pool;
}

static uint32_t page_rows(uint32_t page) {
  return page < 5 ? 8u << page : 256u;
}

static void reserve_rows(spfx_world *w, wld_pool *pool, uint32_t rows) {
  uint32_t at;
  if (!rows) return;
  for (uint32_t last = wld_page_of(rows - 1, &at); (uint32_t)pool->pages.count <= last;) {
    uint32_t n = page_rows((uint32_t)pool->pages.count);
    wld_page page = {.rows = n,
                     .entities = BAS_NEW_ARRAY(w->allocator, spfx_entity, n),
                     .skip = BAS_NEW_ARRAY(w->allocator, uint8_t, n),
                     .data = bas_alloc_zero(w->allocator, (size_t)n * pool->size),
                     .revived = BAS_NEW_ARRAY(w->allocator, uint32_t, n)};
    BAS_PUSH(w->allocator, &pool->pages, page);
  }
}

void wld_pools_reserve(spfx_world *w, spfx_type type, uint32_t extra) {
  wld_pool *pool = wld_pool_of(w, type);
  reserve_rows(w, pool, pool->used + extra);
}

static uint32_t *sparse_at(spfx_world *w, wld_pool *pool, uint32_t slot) {
  uint32_t page = slot / WLD_PAGE;
  if (page >= pool->sparse_pages) {
    uint32_t grown = BAS_MAX(page + 1, pool->sparse_pages * 2);
    pool->sparse = bas_realloc(w->allocator, pool->sparse, sizeof(uint32_t *) * pool->sparse_pages,
                               sizeof(uint32_t *) * grown);
    memset(pool->sparse + pool->sparse_pages, 0, sizeof(uint32_t *) * (grown - pool->sparse_pages));
    pool->sparse_pages = grown;
  }
  if (!pool->sparse[page]) pool->sparse[page] = BAS_NEW_ARRAY(w->allocator, uint32_t, WLD_PAGE);
  return &pool->sparse[page][slot % WLD_PAGE];
}

uint32_t wld_row_add(spfx_world *w, wld_pool *pool, uint32_t slot) {
  uint32_t row = pool->used, at;
  reserve_rows(w, pool, row + 1);
  wld_page *page = &pool->pages.items[wld_page_of(row, &at)];
  page->entities[at] = wld_handle_at(w, slot);
  page->skip[at] = wld_record_at(w, slot)->flags & WLD_OFF_TREE ? WLD_ROW_OFF : 0;
  *sparse_at(w, pool, slot) = row + 1;
  pool->used++;
  pool->live++;
  return row;
}

void wld_row_revived(spfx_world *w, wld_pool *pool, uint32_t row) {
  uint32_t at;
  wld_page *page = &pool->pages.items[wld_page_of(row, &at)];
  if (!++w->stamp) w->stamp = 1;
  page->revived[at] = w->stamp;
}

static void push_hole(spfx_world *w, wld_pool *pool, uint32_t row) {
  if (!pool->holes.count) BAS_PUSH(w->allocator, &w->holed, pool->type);
  BAS_PUSH(w->allocator, &pool->holes, row);
}

void wld_row_remove(spfx_world *w, wld_pool *pool, uint32_t row) {
  uint32_t at;
  pool->pages.items[wld_page_of(row, &at)].skip[at] |= WLD_ROW_REMOVED;
  pool->live--;
  if ((uint32_t)pool->holes.count < pool->used * 2 + 16) {
    push_hole(w, pool, row);
    return;
  }
  // Removing and adding one type over and over before a flush lists its row each time: list each once again.
  pool->holes.count = 0;
  for (uint32_t i = 0; i < pool->used; i++)
    if (pool->pages.items[wld_page_of(i, &at)].skip[at] & WLD_ROW_REMOVED)
      BAS_PUSH(w->allocator, &pool->holes, i);
}

// ---- The flush ----

// A removed row stays while a queued event is about its entity, unless it was gone before the entity was.
static bool reclaimable(const spfx_world *w, const wld_pool *pool, uint32_t row) {
  uint32_t at;
  const wld_page *page = &pool->pages.items[wld_page_of(row, &at)];
  if (!(page->skip[at] & WLD_ROW_REMOVED)) return false;
  const wld_record *r = wld_record_at(w, wld_slot_of(page->entities[at]));
  return !(r->flags & WLD_AWAIT) || !wld_types_have(&r->types, pool->type);
}

static void drop_sparse(wld_pool *pool, uint32_t row) {
  uint32_t at;
  const wld_page *page = &pool->pages.items[wld_page_of(row, &at)];
  uint32_t slot = wld_slot_of(page->entities[at]);
  pool->sparse[slot / WLD_PAGE][slot % WLD_PAGE] = 0;
}

static void move_row(wld_pool *pool, uint32_t from, uint32_t to) {
  uint32_t from_at, to_at;
  const wld_page *a = &pool->pages.items[wld_page_of(from, &from_at)];
  wld_page *b = &pool->pages.items[wld_page_of(to, &to_at)];
  b->entities[to_at] = a->entities[from_at];
  b->skip[to_at] = a->skip[from_at];
  if (pool->size)
    memcpy(b->data + (size_t)to_at * pool->size, a->data + (size_t)from_at * pool->size, pool->size);
  uint32_t slot = wld_slot_of(b->entities[to_at]);
  pool->sparse[slot / WLD_PAGE][slot % WLD_PAGE] = to + 1;
}

static void compact(const spfx_world *w, wld_pool *pool) {
  for (int i = 0; i < pool->holes.count; i++) {
    uint32_t hole = pool->holes.items[i];
    while (pool->used && reclaimable(w, pool, pool->used - 1)) drop_sparse(pool, --pool->used);
    if (hole >= pool->used || !reclaimable(w, pool, hole)) continue;
    drop_sparse(pool, hole);
    move_row(pool, --pool->used, hole);
  }
  pool->holes.count = 0;
}

void wld_pools_compact(spfx_world *w) {
  for (int i = 0; i < w->holed.count; i++) compact(w, w->pools[w->holed.items[i]]);
  w->holed.count = 0;
  // Rows that had to stay may have moved, so list them again for the next flush.
  for (int i = 0; i < w->graveyard.count; i++) {
    uint32_t slot = w->graveyard.items[i];
    const wld_record *r = wld_record_at(w, slot);
    if (!(r->flags & WLD_AWAIT)) continue;
    for (uint32_t t = 0; t < r->types.count; t++) {
      wld_pool *pool = w->pools[wld_types_at(&r->types, t)];
      push_hole(w, pool, wld_row_of(pool, slot) - 1);
    }
  }
}

// ---- Everything at once ----

void wld_pools_clear(spfx_world *w) {
  for (uint32_t t = 0; t < SPFX_MAX_TYPES; t++) {
    wld_pool *pool = w->pools[t];
    if (!pool) continue;
    for (uint32_t row = 0; row < pool->used; row++) drop_sparse(pool, row);
    pool->used = pool->live = 0;
    pool->holes.count = 0;
  }
  w->holed.count = 0;
}

void wld_pools_rekey(spfx_world *w, const spfx_type *remap) {
  size_t bytes = sizeof(w->pools);
  wld_pool **old = memcpy(bas_alloc(w->allocator, bytes), w->pools, bytes);
  memset(w->pools, 0, bytes);
  for (uint32_t t = 0; t < SPFX_MAX_TYPES; t++) {
    if (!old[t]) continue;
    old[t]->type = remap[t];
    w->pools[remap[t]] = old[t];
  }
  bas_free(w->allocator, old, bytes);
  for (int i = 0; i < w->holed.count; i++) w->holed.items[i] = remap[w->holed.items[i]];
  for (uint32_t slot = 0; slot < w->slots.used; slot++) {
    wld_types *types = &wld_record_at(w, slot)->types;
    for (uint32_t i = 0; i < types->count; i++) {
      spfx_type *at = i < 6 ? &types->few[i] : &types->more[i - 6];
      *at = remap[*at];
    }
  }
}

void wld_pools_destroy(spfx_world *w) {
  for (uint32_t t = 0; t < SPFX_MAX_TYPES; t++) {
    wld_pool *pool = w->pools[t];
    if (!pool) continue;
    for (int i = 0; i < pool->pages.count; i++) {
      wld_page *page = &pool->pages.items[i];
      BAS_FREE_ARRAY(w->allocator, page->entities, page->rows);
      BAS_FREE_ARRAY(w->allocator, page->skip, page->rows);
      BAS_FREE_ARRAY(w->allocator, page->revived, page->rows);
      bas_free(w->allocator, page->data, (size_t)page->rows * pool->size);
    }
    for (uint32_t i = 0; i < pool->sparse_pages; i++) BAS_FREE_ARRAY(w->allocator, pool->sparse[i], WLD_PAGE);
    BAS_FREE_ARRAY(w->allocator, pool->sparse, pool->sparse_pages);
    BAS_ARRAY_FREE(w->allocator, &pool->pages);
    BAS_ARRAY_FREE(w->allocator, &pool->holes);
    BAS_DELETE(w->allocator, pool);
    w->pools[t] = NULL;
  }
  BAS_ARRAY_FREE(w->allocator, &w->holed);
}

// ---- Iteration ----

// Transforms have no pool: they are the entities themselves. A freed slot can be used again during the loop,
// so new entities are told by when they were spawned, not by where they are.
static bool next_entity(const spfx_world *w, spfx_row *row) {
  while (row->at_ < w->slots.used) {
    uint32_t slot = row->at_++;
    const wld_record *r = wld_record_at(w, slot);
    if (!(r->flags & WLD_ALIVE) || (!row->include_off && r->flags & WLD_OFF_TREE)) continue;
    if (r->born_flush == w->flush_count && r->born >= row->end_) continue;
    row->entity = wld_handle_at(w, slot);
    row->data = &wld_pose_at(w, slot)->local;
    return true;
  }
  return false;
}

static bool next_row(const spfx_world *w, const wld_pool *pool, spfx_row *row) {
  uint8_t skipped = row->include_off ? WLD_ROW_REMOVED : WLD_ROW_REMOVED | WLD_ROW_OFF;
  while (row->at_ < row->end_) {
    uint32_t at;
    const wld_page *page = &pool->pages.items[wld_page_of(row->at_++, &at)];
    uint32_t after = page->revived[at] - row->flush_; // Wraps far past `since` for an earlier one.
    uint32_t since = w->stamp - row->flush_;
    if (page->skip[at] & skipped || (after && after <= since)) continue;
    row->entity = page->entities[at];
    row->data = pool->size ? page->data + (size_t)at * pool->size : NULL;
    return true;
  }
  return false;
}

bool spfx_next(const spfx_world *w, spfx_type type, spfx_row *row) {
  const wld_pool *pool = type < SPFX_MAX_TYPES ? w->pools[type] : NULL;
  if (!row->flush_) {
    row->flush_ = w->stamp;
    row->end_ = type == SPFX_TYPE_TRANSFORM ? w->born : pool ? pool->used : 0;
  }
  bool same_flush = w->stamp - row->flush_ <= w->stamp - w->flushed;
  BAS_ASSERT(same_flush, "A tick or a frame ended inside a loop over entities.");
  if (same_flush && (type == SPFX_TYPE_TRANSFORM ? next_entity(w, row) : next_row(w, pool, row))) return true;
  row->entity = (spfx_entity){0};
  row->data = NULL;
  return false;
}

uint32_t spfx_count(const spfx_world *w, spfx_type type) {
  if (type == SPFX_TYPE_TRANSFORM) return w->slots.live - (uint32_t)w->graveyard.count;
  return type < SPFX_MAX_TYPES && w->pools[type] ? w->pools[type]->live : 0;
}

bool spfx_page(const spfx_world *w, spfx_type type, uint32_t index, spfx_span *span) {
  const wld_pool *pool = type < SPFX_MAX_TYPES ? w->pools[type] : NULL;
  if (type == SPFX_TYPE_TRANSFORM)
    wld_report(w, "world.no-pages", (spfx_entity){0}, NULL, 0, "Loop over transforms with spfx_next.",
               "%s asked for the pages of the transforms, which are not stored in runs.",
               wld_site_text(w, NULL, 0).text);
  if (!pool || index >= (uint32_t)pool->pages.count) return false;
  uint32_t before = index < 5 ? 8 * ((1u << index) - 1) : 248 + (index - 5) * 256;
  if (before >= pool->used) return false;
  const wld_page *page = &pool->pages.items[index];
  *span = (spfx_span){page->entities, page->skip, page->data, BAS_MIN(page->rows, pool->used - before)};
  return true;
}
