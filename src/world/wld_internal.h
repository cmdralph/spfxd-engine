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

// Measured with bench/move50k.c: what every moving entity goes through is part of its loop, and what few need
// is kept out of it, so that the loop makes room for no call.
#define WLD_EVERY __attribute__((always_inline)) inline
#define WLD_RARE  __attribute__((noinline))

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
  WLD_AWAIT = 1 << 8,      // Dying, and a queued event is about it: not reclaimed or compacted this flush.
  WLD_HELD = 1 << 9,       // Stayed over a flush: its world matrix is the one it had then.
  WLD_TURNED = 1 << 10,    // `world` has to be remade as a whole, not only its place.
  WLD_SPUN = 1 << 11 // While WLD_MOVED: prev_rotation and prev_scale are noted. Without it neither changed.
};

// The component and tag types of one entity, in the order added.
typedef struct wld_types {
  uint16_t few[6];
  uint16_t count, capacity; // capacity is that of `more`.
  uint16_t *more;           // Entries from the seventh on. Kept when the slot is freed, for its next entity.
} wld_types;

typedef struct wld_record {
  uint32_t parent, first_child, last_child, prev, next; // slot + 1, or WLD_NONE
  uint32_t flags;
  uint32_t name;  // Index into the world's counted name table; 0: unnamed.
  uint32_t order; // Position in tree order; valid unless world->order_stale.
  uint32_t born_flush,
      born;       // The flush count and the number of earlier spawns since that flush, at spawning.
  uint16_t depth; // 1 for a root, at most SPFX_MAX_DEPTH.
  spfx_id stable_id;
  wld_types types;
} wld_record;

typedef struct wld_affine {
  float m[12]; // Three rows of four: rotation and scale, then translation in the last column.
} wld_affine;

// Most entities that move only change place. So the turning part of `world` (all but its last column) is kept
// until something it was made from changes, which `seen_*`, `turned` and WLD_TURNED tell. What every tick
// needs of every moving entity lies here, and the rest in arrays of its own.
typedef struct wld_pose {
  spfx_transform local;
  spfx_vec3 seen_rotation; // The angles wld_turn.rotation was made from; different angles mean: remake it.
  spfx_vec3 seen_scale;    // The scale `world` was made from.
  spfx_vec3 prev_position;
  uint32_t turned; // The world's `updates` when the turning part of `world` last changed.
  uint32_t drawn;  // The world's `syncs` when it was last drawn apart from `world`.
  wld_affine world;
} wld_pose;

// What only turning, resizing and diagnostics need.
typedef struct wld_turn {
  spfx_quat rotation, prev_rotation;
  spfx_vec3 prev_scale;
  uint32_t framed;        // Index in world->framed while WLD_FRAME_EDIT.
  const char *wrote_path; // Who last wrote the transform, for diagnostics.
  int wrote_line;
} wld_turn;

// Where a moving entity is drawn. The turning part of the matrix is that of `world` unless `turned`.
typedef struct wld_drawn {
  spfx_vec3 place;
  bool turned;
} wld_drawn;

typedef struct wld_entity_page {
  wld_record records[WLD_PAGE];
  wld_pose poses[WLD_PAGE];
  wld_turn turns[WLD_PAGE];
  wld_drawn drawn[WLD_PAGE];
  wld_affine drawn_turned[WLD_PAGE]; // The drawn matrices of those that are `turned`.
} wld_entity_page;

// ---- Component storage ----

// A removed row keeps its data and its sparse entry until the flush, so adding the type again finds it.
enum { WLD_ROW_REMOVED = 1 << 0, WLD_ROW_OFF = 1 << 1 };

// Pages never move or shrink. Page k holds min(8 << k, 256) rows. The three blocks are separate allocations.
typedef struct wld_page {
  spfx_entity *entities;
  uint8_t *skip;       // WLD_ROW_*
  unsigned char *data; // rows * pool size; NULL for tags.
  uint32_t *revived;   // The world's stamp when a removed row was last given back.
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
  BAS_ARRAY(uint32_t) holes; // Rows that were removed. Some may be in use again, or listed twice.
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
  uint32_t flush_count; // Never zero. Tells whether an entity was spawned since the last flush.
  // Rises at every flush and whenever a removed row comes back, and `flushed` is its value at the last flush.
  // A loop keeps the value it started at: older rows are its own, and it is stale after a flush.
  uint32_t stamp, flushed;
  uint32_t born; // Entities spawned since the last flush.
  float alpha;
  bool render_ready; // transform.c: the drawn matrices match this frame.
  uint32_t updates;  // transform.c: rises when world matrices are brought up to date, and
  uint32_t syncs;    // when the drawn ones are. Never zero then.
  bas_slots slots;   // Entities, the dying included.
  BAS_ARRAY(wld_entity_page *) entities;
  uint32_t first_root, last_root;
  BAS_ARRAY(uint32_t) graveyard, dirty, moved, snapped, framed; // slots
  BAS_ARRAY(spfx_transform) framed_before;                      // Parallel to `framed`.
  bas_map stable;                                               // spfx_id.value -> handle
  bas_map instances; // Blob id -> times instantiated, for derived stable ids.
  wld_names *names;
  wld_pool *pools[SPFX_MAX_TYPES]; // NULL until the type is first used. Never one for the transform.
  BAS_ARRAY(spfx_type) holed;      // Pools with holes.
  wld_events *events;
  wld_diag *diag;
  spfx_author author; // Who is writing, unless its kind is none. Its path is kept by `diag`.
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
static inline wld_turn *wld_turn_at(const spfx_world *w, uint32_t slot) {
  return &w->entities.items[slot / WLD_PAGE]->turns[slot % WLD_PAGE];
}
static inline wld_drawn *wld_drawn_at(const spfx_world *w, uint32_t slot) {
  return &w->entities.items[slot / WLD_PAGE]->drawn[slot % WLD_PAGE];
}
static inline wld_affine *wld_drawn_turned_at(const spfx_world *w, uint32_t slot) {
  return &w->entities.items[slot / WLD_PAGE]->drawn_turned[slot % WLD_PAGE];
}

// ---- entity.c, tree.c ----
//
// Reclaiming a slot sets its record's flags to zero and spawning starts them afresh, so a list of slots may
// hold stale ones: go by the flags. Links between entities are slot + 1, and so are the arguments of
// wld_walk.

// The next link in a walk of the subtree under `root`, parents first; WLD_NONE at its end. `skip` passes over
// the children of `at`.
static inline uint32_t wld_walk(const spfx_world *w, uint32_t at, uint32_t root, bool skip) {
  const wld_record *r = wld_record_at(w, at - 1);
  if (r->first_child && !skip) return r->first_child;
  while (at != root && !r->next) {
    at = r->parent;
    r = wld_record_at(w, at - 1);
  }
  return at == root ? WLD_NONE : r->next;
}

spfx_entity wld_handle_at(const spfx_world *w, uint32_t slot); // Zero for a free slot.
// diag.c: reports a write to an entity that is gone.
void wld_dead_write(const spfx_world *w, spfx_entity e, const char *file, int line, const char *doing);
// True for a living entity, and for a dying one while events are being delivered. Silent. Inline with the
// check of bas_slots_find, because every read and write of an entity begins here.
static inline bool wld_find(const spfx_world *w, spfx_entity e, uint32_t *slot) {
  uint32_t at = wld_slot_of(e), generation = (uint32_t)(e.id >> 32); // The zero handle has no slot in use.
  if ((uint8_t)(e.id >> WLD_SERIAL_SHIFT) != w->serial || at >= w->slots.used || !(generation & 1) ||
      w->slots.generations[at] != generation)
    return false;
  *slot = at;
  return wld_record_at(w, at)->flags & WLD_ALIVE || w->phase == WLD_DELIVER;
}
// True only for a living entity; otherwise reports who is writing and, if known, who despawned it. `doing`
// comes before the entity's name in the message: "wrote to the transform of", "moved".
static inline bool wld_find_write(spfx_world *w, spfx_entity e, uint32_t *slot, const char *file, int line,
                                  const char *doing) {
  if (wld_find(w, e, slot) && wld_record_at(w, *slot)->flags & WLD_ALIVE) return true;
  wld_dead_write(w, e, file, line, doing);
  return false;
}
// True if `extra` more entities can be spawned before SPFX_MAX_ENTITIES is reached. Silent.
bool wld_entities_fit(const spfx_world *w, uint32_t extra);
void wld_link(spfx_world *w, uint32_t slot, uint32_t parent, uint32_t before); // Links; no checks.
void wld_unlink(spfx_world *w, uint32_t slot);                                 // Keeps the parent link.
void wld_names_create(spfx_world *w);
void wld_names_destroy(spfx_world *w);
const char *wld_name_at(const spfx_world *w, uint32_t slot); // "" if unnamed.
void wld_reclaim(spfx_world *w); // Frees dying slots not marked WLD_AWAIT, then clears the mark.

// ---- diag.c ----

void wld_diag_create(spfx_world *w, spfx_diag_sink sink);
void wld_diag_destroy(spfx_world *w);
// Delivers each (code, file, line) once, or each (code, message) where no line is known. The current author,
// if there is one, replaces file and line. Only
// for the world's own thread. The sink may call back into the world.
void wld_report(const spfx_world *w, const char *code, spfx_entity entity, const char *file, int line,
                const char *hint, const char *format, ...) SPFX_PRINTF(7, 8);
// The same, every time. For what happens once per request, such as a reload or a load.
void wld_report_always(const spfx_world *w, const char *code, spfx_entity entity, const char *file, int line,
                       const char *hint, const char *format, ...) SPFX_PRINTF(7, 8);
// Replaces a C site with the current author's, if there is one. The path stays valid as long as the world,
// even when the code that made the call is unloaded. Every write asks, and in release builds, which pass no
// site, there is mostly nobody to name: hence the short way.
void wld_site_known(const spfx_world *w, const char **file, int *line);
static inline void wld_site(const spfx_world *w, const char **file, int *line) {
  if (*file || w->author.kind != SPFX_AUTHOR_NONE) wld_site_known(w, file, line);
}
// Who is acting, to begin a message with: "coins.c:31", "player.luau:12" or "Something".
typedef struct wld_site_label {
  char text[64];
} wld_site_label;
wld_site_label wld_entity_text(const spfx_world *w, uint32_t slot); // "\"Coin\"" or "an unnamed entity".
wld_site_label wld_site_text(const spfx_world *w, const char *file, int line);
void wld_despawn_note(spfx_world *w, uint32_t slot, const char *file, int line); // For later messages.

// ---- registry.c ----

extern const spfx_schema *const wld_engine_schemas[]; // gen/engine_schemas.c
extern const uint32_t wld_engine_schema_count;
const spfx_type_info *wld_type_info(const spfx_registry *r, spfx_type type); // NULL if unknown
void wld_registry_attach(spfx_registry *r, spfx_world *w);                   // Also gives the world a serial.
void wld_registry_detach(spfx_registry *r, spfx_world *w);
// Rises whenever a prefab bound earlier could be bound differently: an existing type gets another layout,
// name, id, default or earlier name, or a new type brings earlier names or takes one.
uint32_t wld_registry_layout_epoch(const spfx_registry *r);
// The type that was called `name` before it was renamed, or zero.
spfx_type wld_type_renamed_from(const spfx_registry *r, const char *name);
spfx_allocator wld_registry_allocator(const spfx_registry *r);

// ---- pool.c, component.c ----

// Adds a row holding the type's defaults, or returns the existing one. NULL for tags (the public add and
// edit give the scratch block instead).
void *wld_component_put(spfx_world *w, uint32_t slot, spfx_type type);
void wld_components_despawn(spfx_world *w, uint32_t slot); // Marks rows removed; data stays readable.
void wld_components_set_off(spfx_world *w, uint32_t slot, bool off);
void wld_pools_compact(spfx_world *w); // Before wld_reclaim.
void wld_pools_clear(spfx_world *w);   // Drops every row and keeps the memory.
// Gives types other ids: remap[old] is the new one. `remap` has SPFX_MAX_TYPES entries, no two in use the
// same.
void wld_pools_rekey(spfx_world *w, const spfx_type *remap);
// The page a row is on, and its place there.
static inline uint32_t wld_page_of(uint32_t row, uint32_t *at) {
  if (row >= 248) { // 8 + 16 + 32 + 64 + 128
    *at = (row - 248) % 256;
    return 5 + (row - 248) / 256;
  }
  uint32_t page = 31u - (uint32_t)__builtin_clz(row / 8 + 1);
  *at = row - 8 * ((1u << page) - 1);
  return page;
}
// The row of an entity plus one, or zero. It may be a removed one.
static inline uint32_t wld_row_of(const wld_pool *pool, uint32_t slot) {
  uint32_t page = slot / WLD_PAGE;
  return pool && page < pool->sparse_pages && pool->sparse[page] ? pool->sparse[page][slot % WLD_PAGE] : 0;
}
// Appends a row without setting its data. The entity must not have one.
uint32_t wld_row_add(spfx_world *w, wld_pool *pool, uint32_t slot);
void wld_row_remove(spfx_world *w, wld_pool *pool, uint32_t row);
void wld_row_revived(spfx_world *w, wld_pool *pool, uint32_t row); // Loops under way pass over it.
wld_pool *wld_pool_of(spfx_world *w, spfx_type type);              // Makes it on first use.
bool wld_types_have(const wld_types *types, spfx_type type);
static inline spfx_type wld_types_at(const wld_types *types, uint32_t i) {
  return i < 6 ? types->few[i] : types->more[i - 6];
}
void wld_pools_reserve(spfx_world *w, spfx_type type, uint32_t extra);
void wld_pools_destroy(spfx_world *w);

// ---- transform.c ----

void wld_transform_spawn(spfx_world *w, uint32_t slot, const spfx_spawn_desc *desc, const char *file,
                         int line);
void wld_transform_mark(spfx_world *w, uint32_t slot);
void wld_transforms_update(spfx_world *w); // Dirty subtrees, parents first, without recursion.
// Called before a flush unlinks anything: gives the dying that stay readable their last world matrix, which
// nothing above them changes afterwards.
void wld_transforms_hold(spfx_world *w);
void wld_transforms_tick_begin(spfx_world *w);
void wld_transforms_tick_end(spfx_world *w);
void wld_transforms_frame_sync(spfx_world *w);
// Called by tree.c after relinking: shows the entity under its new parent at once.
void wld_transform_reparented(spfx_world *w, uint32_t slot);
// Called by tree.c after relinking: rewrites the local transform so that the world matrix stays `world`.
void wld_transform_keep(spfx_world *w, uint32_t slot, const wld_affine *world);
wld_affine wld_transform_current(const spfx_world *w, uint32_t slot); // Composes up a dirty chain.

// ---- event.c ----

void wld_events_create(spfx_world *w);
void wld_events_destroy(spfx_world *w);
void wld_events_despawned(spfx_world *w, spfx_entity e); // Queues `despawned` if anyone listens.
void wld_events_deliver(spfx_world *w);                  // Up to 8 waves.
void wld_events_hold(spfx_world *w); // Marks WLD_AWAIT on dying entities that queued events are about.
void wld_events_forget(spfx_world *w, spfx_entity e);      // Ends subscriptions on a reclaimed entity.
void wld_events_clear(spfx_world *w);                      // Drops queued events and keeps subscriptions.
void wld_events_drop(spfx_world *w, spfx_event_type type); // Drops queued events of a type that changed.
// Gives events other ids: to[old] is the new one, 0 ending its subscriptions. Queued events of an ended type
// must have been dropped. Never during delivery.
void wld_events_rekey(spfx_world *w, const spfx_event_type *to);

// ---- convert.c ----

// How to turn one layout into another, matched by field and value names.
typedef struct wld_plan wld_plan;
typedef struct wld_convert_report {
  uint32_t lost;           // Values not carried over whole: reset to the default, clamped or cut short.
  const char *first_field; // The first such field, for the message.
  const char *first_fate;  // What happened to it, such as "went back to its default".
  char first_value[48];    // Its old value as text.
} wld_convert_report;

// The plan points into both descriptions: free it before either of them.
wld_plan *wld_plan_make(spfx_allocator a, const spfx_type_info *from, const spfx_type_info *to);
// `to` starts as the new defaults. `from` is valid memory of from->size bytes; values may be hostile.
void wld_plan_apply(const wld_plan *plan, const void *from, void *to, wld_convert_report *report);
void wld_plan_free(wld_plan *plan);
bool wld_plan_is_copy(const wld_plan *plan); // True when a memcpy does it.
// Converts one type's rows in one world, the removed ones included: row numbers stay. Pointers into the pool
// become invalid.
void wld_pool_convert(spfx_world *w, spfx_type type, const wld_plan *plan, const spfx_type_info *to);

#endif
