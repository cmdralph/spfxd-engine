#include "world/wld_internal.h"

// ---- Life ----

spfx_world *spfx_world_create(const spfx_world_desc *desc) {
  static const spfx_world_desc none = {0};
  if (!desc) desc = &none;
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  spfx_world *w = BAS_NEW(a, spfx_world);
  w->allocator = a;
  w->flush_count = w->stamp = w->flushed = 1;
  bas_slots_init(&w->slots, a);
  bas_map_init(&w->stable, a);
  bas_map_init(&w->instances, a);
  wld_diag_create(w, desc->diag);
  wld_names_create(w);
  w->owns_registry = !desc->registry;
  wld_registry_attach(desc->registry ? desc->registry : spfx_registry_create(a, desc->diag), w);
  wld_events_create(w);
  return w;
}

void spfx_world_destroy(spfx_world *w) {
  if (!w) return;
  BAS_ASSERT(w->phase != WLD_DELIVER, "An event handler can't destroy its world.");
  if (w->phase == WLD_DELIVER) { // The delivery under way goes on reading the world.
    wld_report(w, "world.destroy-in-handler", (spfx_entity){0}, NULL, 0,
               "Destroy it after the tick has ended.", "A handler tried to destroy its world. It was kept.");
    return;
  }
  spfx_allocator a = w->allocator;
  wld_events_destroy(w);
  wld_pools_destroy(w);
  wld_names_destroy(w);
  for (int p = 0; p < w->entities.count; p++) {
    wld_entity_page *page = w->entities.items[p];
    for (uint32_t i = 0; i < WLD_PAGE; i++)
      BAS_FREE_ARRAY(a, page->records[i].types.more, page->records[i].types.capacity);
    BAS_DELETE(a, page);
  }
  BAS_ARRAY_FREE(a, &w->entities);
  BAS_ARRAY_FREE(a, &w->graveyard);
  BAS_ARRAY_FREE(a, &w->dirty);
  BAS_ARRAY_FREE(a, &w->moved);
  BAS_ARRAY_FREE(a, &w->snapped);
  BAS_ARRAY_FREE(a, &w->framed);
  BAS_ARRAY_FREE(a, &w->framed_before);
  bas_map_free(&w->stable);
  bas_map_free(&w->instances);
  bas_slots_free(&w->slots);
  wld_registry_detach(w->registry, w);
  if (w->owns_registry) spfx_registry_destroy(w->registry);
  wld_diag_destroy(w);
  BAS_DELETE(a, w);
}

spfx_registry *spfx_world_registry(const spfx_world *w) {
  return w->registry;
}

static void next_flush(spfx_world *w) {
  if (!++w->flush_count) w->flush_count = 1;
  if (!++w->stamp) w->stamp = 1; // Zero marks a loop that has not started.
  w->flushed = w->stamp;
  w->born = 0;
}

void spfx_world_clear(spfx_world *w) {
  if (w->phase == WLD_TICK || w->phase == WLD_DELIVER) {
    wld_report(w, "world.clear-in-tick", (spfx_entity){0}, NULL, 0, "Clear it after the tick has ended.",
               "%s tried to clear the world inside a tick. Nothing was removed.",
               wld_site_text(w, NULL, 0).text);
    return;
  }
  wld_events_clear(w);
  wld_pools_clear(w);
  // Everything goes at once, so there are no links or world positions to keep.
  w->graveyard.count = 0;
  for (uint32_t slot = 0; slot < w->slots.used; slot++) {
    wld_record *r = wld_record_at(w, slot);
    if (!(r->flags & (WLD_ALIVE | WLD_DYING))) continue;
    r->flags = WLD_DYING;
    BAS_PUSH(w->allocator, &w->graveyard, slot);
  }
  wld_reclaim(w);
  bas_map_clear(&w->stable);
  bas_map_clear(&w->instances);
  w->first_root = w->last_root = WLD_NONE;
  w->dirty.count = w->moved.count = w->snapped.count = w->framed.count = w->framed_before.count = 0;
  w->order_stale = true;
  next_flush(w);
}

// ---- Schedule ----

// The one moment when memory moves.
static void flush(spfx_world *w) {
  wld_events_hold(w);
  wld_pools_compact(w);
  wld_reclaim(w);
  wld_transforms_update(w);
  next_flush(w);
}

// Checks that a boundary comes in its place. Out of place it is a mistake in the caller's loop.
static bool in_phase(const spfx_world *w, wld_phase phase) {
  bool ok = w->phase == phase;
  BAS_ASSERT(ok, "Ticks and frames can't overlap, and each end needs its begin.");
  return ok;
}

void spfx_world_tick_begin(spfx_world *w) {
  if (!in_phase(w, WLD_IDLE)) return;
  w->phase = WLD_TICK;
  w->tick++;
  wld_transforms_tick_begin(w);
}

void spfx_world_tick_end(spfx_world *w) {
  if (!in_phase(w, WLD_TICK)) return;
  w->phase = WLD_DELIVER;
  wld_events_deliver(w);
  w->phase = WLD_TICK;
  flush(w);
  wld_transforms_tick_end(w);
  w->phase = WLD_IDLE;
}

void spfx_world_frame_begin(spfx_world *w, float alpha) {
  if (!in_phase(w, WLD_IDLE)) return;
  w->phase = WLD_FRAME;
  w->alpha = alpha >= 0 ? BAS_MIN(alpha, 1.0f) : 0; // Not a number becomes 0.
}

void spfx_world_frame_sync(spfx_world *w) {
  if (in_phase(w, WLD_FRAME)) wld_transforms_frame_sync(w);
}

void spfx_world_frame_end(spfx_world *w) {
  if (!in_phase(w, WLD_FRAME)) return;
  flush(w);
  w->phase = WLD_IDLE;
}

uint64_t spfx_world_tick(const spfx_world *w) {
  return w->tick;
}
