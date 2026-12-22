// Private to the world module: the contract between its source files. Each block of functions names the file
// that implements it.
#ifndef WLD_INTERNAL_H
#define WLD_INTERNAL_H

#include "base/base.h"
#include <spfx/cooked.h>
#include <spfx/entity.h> // generated: SPFX_EVENT_DESPAWNED, spfx_despawned
#include <spfx/math.h>

#define WLD_PAGE         1024u // Entities per page, and slots per sparse page.
#define WLD_SERIAL_SHIFT 24    // Handle: bits 0-23 bas_slots index + 1, 24-31 world serial, 32-63 generation.
#define WLD_SERIAL_BITS  ((uint64_t)0xff << WLD_SERIAL_SHIFT)
#define WLD_NONE         0u // Tree links are slot + 1.

// ---- Entities ----

enum {
  WLD_ALIVE = 1 << 0,
  WLD_DYING = 1 << 1,      // Despawned, not yet reclaimed.
  WLD_OFF = 1 << 2,        // Switched off itself.
  WLD_OFF_TREE = 1 << 3,   // Switched off, itself or through an ancestor.
  WLD_DIRTY = 1 << 4,      // World matrix out of date.
  WLD_MOVED = 1 << 5,      // Moved in the last tick: drawn between previous and current.
  WLD_SNAP = 1 << 6,       // Spawned or teleported: previous becomes current at the end of the tick.
  WLD_FRAME_EDIT = 1 << 7, // Its transform was saved before a write in this frame.
  WLD_AWAIT = 1 << 8       // Dying, and a queued event is about it: not reclaimed or compacted this flush.
};

// The component and tag types of one entity, in the order added.
typedef struct wld_types {
  uint16_t few[6];
  uint16_t count, capacity; // capacity is that of `more`.
  uint16_t *more;           // Entries from the seventh on.
} wld_types;

typedef struct wld_record {
  uint32_t parent, first_child, last_child, prev, next; // slot + 1, or WLD_NONE
  uint32_t flags;
  uint32_t name;  // Index into the world's counted name table; 0: unnamed.
  uint32_t order; // Position in tree order; valid unless world->order_stale.
  uint16_t depth;
  spfx_id stable_id;
  wld_types types;
} wld_record;

typedef struct wld_affine {
  float m[12]; // Three rows of four: rotation and scale, then translation in the last column.
} wld_affine;

typedef struct wld_pose {
  spfx_transform local;
  spfx_vec3 seen_rotation; // The angles `rotation` was made from; different angles mean: remake it.
  spfx_quat rotation;
  spfx_vec3 prev_position, prev_scale;
  spfx_quat prev_rotation;
  wld_affine world, render;
} wld_pose;

typedef struct wld_entity_page {
  wld_record records[WLD_PAGE];
  wld_pose poses[WLD_PAGE];
} wld_entity_page;

// ---- Component storage ----

enum { WLD_ROW_REMOVED = 1 << 0, WLD_ROW_OFF = 1 << 1 };

// Pages never move or shrink. Page k holds min(8 << k, 256) rows.
typedef struct wld_page {
  spfx_entity *entities;
  uint8_t *skip;       // WLD_ROW_*
  unsigned char *data; // rows * pool size; NULL for tags.
  uint32_t rows;
} wld_page;

typedef struct wld_pool {
  spfx_type type;
  uint32_t size;     // Bytes per row; 0 for tags.
  uint32_t used;     // Rows in use, including removed ones awaiting the flush.
  uint32_t live;     // Rows whose component exists on a living entity.
  uint32_t **sparse; // [slot / WLD_PAGE][slot % WLD_PAGE] = row + 1
  uint32_t sparse_pages;
  BAS_ARRAY(wld_page) pages;
  BAS_ARRAY(uint32_t) holes; // Rows to compact at the flush.
} wld_pool;

// ---- The world ----

typedef enum wld_phase { WLD_IDLE, WLD_TICK, WLD_DELIVER, WLD_FRAME } wld_phase;

typedef struct wld_events wld_events; // event.c
typedef struct wld_names wld_names;   // entity.c
typedef struct wld_diag wld_diag;     // diag.c

struct spfx_world {
  spfx_allocator allocator;
  spfx_registry *registry;
  bool owns_registry, order_stale;
  uint8_t serial;
  wld_phase phase;
  uint64_t tick;
  uint32_t flush_count; // Stale cursors notice a flush.
  float alpha;
  bas_slots slots;
  BAS_ARRAY(wld_entity_page *) entities;
  uint32_t first_root, last_root;
  BAS_ARRAY(uint32_t) graveyard, dirty, moved, snapped, framed; // slots
  BAS_ARRAY(spfx_transform) framed_before;                      // Parallel to `framed`.
  bas_map stable;                                               // spfx_id.value -> handle
  bas_map instances; // Blob id -> times instantiated, for derived stable ids.
  wld_names *names;
  wld_pool *pools[SPFX_MAX_TYPES];
  wld_events *events;
  wld_diag *diag;
  _Alignas(16) unsigned char scratch[SPFX_MAX_COMPONENT_SIZE];
  spfx_world *next_in_registry;
};

static inline uint32_t wld_slot_of(spfx_entity e) {
  return (uint32_t)(e.id & 0xffffffu) - 1u;
}
static inline wld_record *wld_record_at(const spfx_world *w, uint32_t slot) {
  return &w->entities.items[slot / WLD_PAGE]->records[slot % WLD_PAGE];
}
static inline wld_pose *wld_pose_at(const spfx_world *w, uint32_t slot) {
  return &w->entities.items[slot / WLD_PAGE]->poses[slot % WLD_PAGE];
}

// ---- entity.c, tree.c ----

spfx_entity wld_handle_at(const spfx_world *w, uint32_t slot);
// True for a living entity, and for a dying one while events are being delivered. Silent.
bool wld_find(const spfx_world *w, spfx_entity e, uint32_t *slot);
// True only for a living entity; otherwise reports who is writing and, if known, who despawned it.
bool wld_find_write(spfx_world *w, spfx_entity e, uint32_t *slot, const char *file, int line,
                    const char *doing);
void wld_reclaim(spfx_world *w); // Frees dying slots not marked WLD_AWAIT, then clears the mark.

// ---- diag.c ----

// Delivers each (code, file, line) once. file NULL: the current author supplies path and line.
void wld_report(spfx_world *w, const char *code, spfx_entity entity, const char *file, int line,
                const char *hint, const char *format, ...) SPFX_PRINTF(7, 8);

// ---- registry.c ----

const spfx_type_info *wld_type_info(const spfx_registry *r, spfx_type type); // NULL if unknown
void wld_registry_attach(spfx_registry *r, spfx_world *w);                   // Also gives the world a serial.
void wld_registry_detach(spfx_registry *r, spfx_world *w);
uint32_t wld_registry_layout_epoch(const spfx_registry *r); // Rises whenever an existing layout changes.

// ---- pool.c, component.c ----

// Adds a row holding the type's defaults, or returns the existing one. NULL for tags (the public add and
// edit give the scratch block instead).
void *wld_component_put(spfx_world *w, uint32_t slot, spfx_type type);
void wld_components_despawn(spfx_world *w, uint32_t slot); // Marks rows removed; data stays readable.
void wld_components_set_off(spfx_world *w, uint32_t slot, bool off);
void wld_pools_compact(spfx_world *w); // Before wld_reclaim.
void wld_pools_reserve(spfx_world *w, spfx_type type, uint32_t extra);
void wld_pools_destroy(spfx_world *w);

// ---- transform.c ----

void wld_transform_spawn(spfx_world *w, uint32_t slot, const spfx_spawn_desc *desc);
void wld_transform_mark(spfx_world *w, uint32_t slot);
void wld_transforms_update(spfx_world *w); // Dirty subtrees, parents first, without recursion.
void wld_transforms_tick_begin(spfx_world *w);
void wld_transforms_tick_end(spfx_world *w);
void wld_transforms_frame_sync(spfx_world *w);
// Called by tree.c after relinking: rewrites the local transform so that the world matrix stays `world`.
void wld_transform_keep(spfx_world *w, uint32_t slot, const wld_affine *world);
wld_affine wld_transform_current(const spfx_world *w, uint32_t slot); // Composes up a dirty chain.

// ---- event.c ----

void wld_events_create(spfx_world *w);
void wld_events_destroy(spfx_world *w);
void wld_events_despawned(spfx_world *w, spfx_entity e); // Queues `despawned` if anyone listens.
void wld_events_deliver(spfx_world *w);                  // Up to 8 waves.
void wld_events_hold(spfx_world *w); // Marks WLD_AWAIT on dying entities that queued events are about.
void wld_events_forget(spfx_world *w, spfx_entity e); // Ends subscriptions on a reclaimed entity.
void wld_events_clear(spfx_world *w);

// ---- convert.c ----

// How to turn one layout into another, matched by field and value names.
typedef struct wld_plan wld_plan;
typedef struct wld_convert_report {
  uint32_t lost;           // Values that took the default because they could not be carried over.
  const char *first_field; // The first such field, for the message.
} wld_convert_report;

wld_plan *wld_plan_make(spfx_allocator a, const spfx_type_info *from, const spfx_type_info *to);
// `to` starts as the new defaults. `from` is valid memory of from->size bytes; values may be hostile.
void wld_plan_apply(const wld_plan *plan, const void *from, void *to, wld_convert_report *report);
void wld_plan_free(wld_plan *plan);
bool wld_plan_is_copy(const wld_plan *plan); // True when a memcpy does it.
// Converts one type's rows in one world. Pointers into the pool become invalid.
void wld_pool_convert(spfx_world *w, spfx_type type, const wld_plan *plan, const spfx_type_info *to);

#endif
