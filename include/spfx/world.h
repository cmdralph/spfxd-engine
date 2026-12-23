// Entities, the tree, transforms, components, events, changes and snapshots.
//
// Rules that hold for every function here:
//  - A component pointer is valid until your callback returns. Spawning, adding and removing never move data.
//  - Write through *_edit, *_add or a helper such as spfx_move. That is how drawing, physics, networking and
//    "What changed this?" learn about the change.
//  - A zero handle is no entity. A call that writes through a zero or dead handle is reported once in plain
//    English and does nothing; despawning one, and reads that test for existence, are silent.
//  - A world belongs to the thread that created it. A steady tick or frame allocates nothing.
//  - Running out of memory ends the program with a message, as everywhere in the engine.
#ifndef SPFX_WORLD_H
#define SPFX_WORLD_H

#include <spfx/base.h>      // spfx_entity, spfx_id, spfx_allocator, spfx_diag_sink, vectors, colour, matrices
#include <spfx/transform.h> // generated: spfx_transform { position, rotation in degrees, scale }

#ifdef __cplusplus
extern "C" {
#endif

// ---- Types ----

// A component or tag type. 1-127 engine, 128-1023 project schema, 1024-4095 made at run time. 0 is none.
typedef uint16_t spfx_type;
typedef uint16_t spfx_event_type;

// Assets a component can point at. The world never loads them; the assets module does.
typedef struct spfx_image_ref {
  spfx_id id;
} spfx_image_ref;
typedef struct spfx_mesh_ref {
  spfx_id id;
} spfx_mesh_ref;
typedef struct spfx_material_ref {
  spfx_id id;
} spfx_material_ref;
typedef struct spfx_script_ref {
  spfx_id id;
} spfx_script_ref;
typedef struct spfx_font_ref {
  spfx_id id;
} spfx_font_ref;

typedef struct spfx_world spfx_world;
typedef struct spfx_registry spfx_registry; // Type descriptions, shared by any number of worlds.
typedef struct spfx_schema spfx_schema;     // spfx/reflect.h

#define SPFX_MAX_ENTITIES       0xfffffeu
#define SPFX_MAX_TYPES          4096u
#define SPFX_MAX_COMPONENT_SIZE 4096u
#define SPFX_MAX_DEPTH          256u
#define SPFX_SPAWN_TAGS         4

// The C line making a call, recorded in development builds. Every function ending in _at takes it.
#ifdef NDEBUG
#define SPFX_SITE NULL, 0
#else
#define SPFX_SITE __FILE__, __LINE__
#endif

// ---- Registry and world ----

// Makes a registry holding the engine's types. A zero allocator means the C heap.
SPFX_API spfx_registry *spfx_registry_create(spfx_allocator allocator, spfx_diag_sink diag);

// Frees a registry. Destroy every world that uses it first; while one is left it is reported and the registry
// is kept. NULL is ignored.
SPFX_API void spfx_registry_destroy(spfx_registry *registry);

typedef struct spfx_world_desc {
  spfx_allocator allocator; // Zero: the C heap.
  spfx_registry *registry;  // NULL: the world makes and owns one.
  spfx_diag_sink diag;      // No function: diagnostics go to stderr.
} spfx_world_desc;

// Makes an empty world. NULL desc means all defaults.
SPFX_API spfx_world *spfx_world_create(const spfx_world_desc *desc);

// Destroys a world and everything in it. NULL is ignored. Inside one of its event handlers it is reported and
// the world is kept.
SPFX_API void spfx_world_destroy(spfx_world *world);

// Removes every entity and queued event, sending nothing. Memory is kept for reuse. Inside a tick or a
// handler it is reported and does nothing.
SPFX_API void spfx_world_clear(spfx_world *world);

SPFX_API spfx_registry *spfx_world_registry(const spfx_world *world);

// ---- Schedule: spfx_app calls these; call them yourself only without it ----

// Starts a tick: remembers where things were, for smooth drawing between ticks.
SPFX_API void spfx_world_tick_begin(spfx_world *world);

// Ends a tick: delivers events, then frees what was removed and updates world transforms. Pointers and
// iteration cursors obtained earlier are invalid afterwards.
SPFX_API void spfx_world_tick_end(spfx_world *world);

// Starts a drawn frame. alpha (0 to 1) is how far drawing is from the previous tick towards the last one.
SPFX_API void spfx_world_frame_begin(spfx_world *world, float alpha);

// Call after the game's frame code and before drawing: makes the drawn matrices ready.
SPFX_API void spfx_world_frame_sync(spfx_world *world);

// Ends a frame and frees what was removed during it.
SPFX_API void spfx_world_frame_end(spfx_world *world);

// The number of ticks started since the world was made.
SPFX_API uint64_t spfx_world_tick(const spfx_world *world);

// ---- Entities and the tree ----

typedef struct spfx_spawn_desc {
  const char *name;                // Copied; '/' is not allowed. NULL: unnamed.
  spfx_entity parent;              // Zero: a root.
  spfx_vec3 position;              // Relative to the parent, as are rotation and scale.
  spfx_vec3 rotation;              // Degrees.
  spfx_vec3 scale;                 // All zero: (1, 1, 1).
  spfx_type tags[SPFX_SPAWN_TAGS]; // Tags to add; the list ends at the first zero.
  spfx_id stable_id;               // The permanent name used by saves and editing. Zero: none.
  bool off;                        // Starts switched off.
} spfx_spawn_desc;

// Makes an entity; NULL desc means an unnamed root at the origin. Zero only past SPFX_MAX_ENTITIES.
SPFX_API spfx_entity spfx_spawn_at(spfx_world *world, const spfx_spawn_desc *desc, const char *file,
                                   int line);
#define spfx_spawn(world, ...) spfx_spawn_at((world), __VA_ARGS__, SPFX_SITE)

// Removes an entity and its children. They stop being alive at once, so loops skip them. Inside an event
// handler their data can still be read. Despawning a dead or zero handle does nothing.
SPFX_API void spfx_despawn_at(spfx_world *world, spfx_entity entity, const char *file, int line);
#define spfx_despawn(world, entity) spfx_despawn_at((world), (entity), SPFX_SITE)

SPFX_API bool spfx_alive(const spfx_world *world, spfx_entity entity);

// The entity's name, "" if unnamed or dead. Valid until it is renamed or despawned.
SPFX_API const char *spfx_entity_name(const spfx_world *world, spfx_entity entity);

SPFX_API void spfx_set_name_at(spfx_world *world, spfx_entity entity, const char *name, const char *file,
                               int line);
#define spfx_set_name(world, entity, name) spfx_set_name_at((world), (entity), (name), SPFX_SITE)

// Finds "Player" or "Player/Hand" under root (zero: the top level); zero if there is none. It searches by
// name, so look once and keep the handle.
SPFX_API spfx_entity spfx_find(const spfx_world *world, spfx_entity root, const char *path);

// The entity with this stable id, or zero. Constant time.
SPFX_API spfx_entity spfx_find_stable(const spfx_world *world, spfx_id id);
SPFX_API spfx_id spfx_stable_id(const spfx_world *world, spfx_entity entity);

// Switches an entity and its children off or on. Switched-off entities are skipped by loops, drawing,
// physics and scripts, and keep their data.
SPFX_API void spfx_set_active_at(spfx_world *world, spfx_entity entity, bool active, const char *file,
                                 int line);
#define spfx_set_active(world, entity, active) spfx_set_active_at((world), (entity), (active), SPFX_SITE)

// True if the entity is alive and neither it nor anything above it is switched off.
SPFX_API bool spfx_active(const spfx_world *world, spfx_entity entity);

// Writes up to max of the entity's component and tag types, transform first, and returns how many it has.
SPFX_API size_t spfx_components(const spfx_world *world, spfx_entity entity, spfx_type *out, size_t max);

// The parent, the first child (of the top level when entity is zero) and the next sibling; zero if none.
SPFX_API spfx_entity spfx_parent(const spfx_world *world, spfx_entity entity);
SPFX_API spfx_entity spfx_first_child(const spfx_world *world, spfx_entity entity);
SPFX_API spfx_entity spfx_next_sibling(const spfx_world *world, spfx_entity entity);

// Moves entity under parent (zero: top level), before the sibling `before` (zero: last). keep_world keeps it
// where it is. A cycle or a tree deeper than SPFX_MAX_DEPTH is reported and returns false.
SPFX_API bool spfx_set_parent_at(spfx_world *world, spfx_entity entity, spfx_entity parent,
                                 spfx_entity before, bool keep_world, const char *file, int line);
#define spfx_set_parent(world, entity, parent)                                                               \
  spfx_set_parent_at((world), (entity), (parent), (spfx_entity){0}, true, SPFX_SITE)

// The entity's position in a walk of the whole tree, parents before children. 2D drawing order uses it to
// break ties. Recomputed on first use after the tree changes.
SPFX_API uint32_t spfx_tree_order(spfx_world *world, spfx_entity entity);

// ---- Components and tags ----
// Game code normally uses the generated wrappers (spfx_sprite_add, spfx_sprite_edit and so on).

// The tag with this name, made on first use. A tag is a component with no data. Zero if the name belongs to
// a component with data, or past SPFX_MAX_TYPES.
SPFX_API spfx_type spfx_tag(spfx_world *world, const char *name);

// The type registered under a name ("sprite", "coin"), or zero.
SPFX_API spfx_type spfx_type_named(const spfx_world *world, const char *name);

// Adds a component, or replaces the one there, with *value; zeroed fields that have a non-zero default take
// the default. NULL value: adds the defaults, or leaves an existing one alone. Never returns NULL: on a
// mistake it returns a scratch block whose writes are discarded.
SPFX_API void *spfx_add_at(spfx_world *world, spfx_entity entity, spfx_type type, const void *value,
                           const char *file, int line);
#define spfx_add(world, entity, type, ...) spfx_add_at((world), (entity), (type), __VA_ARGS__, SPFX_SITE)

// Removes a component; absent is not an error.
SPFX_API void spfx_remove_at(spfx_world *world, spfx_entity entity, spfx_type type, const char *file,
                             int line);
#define spfx_remove(world, entity, type) spfx_remove_at((world), (entity), (type), SPFX_SITE)

// True if the entity is alive and has the component or tag.
SPFX_API bool spfx_has(const spfx_world *world, spfx_entity entity, spfx_type type);

// The component for reading, or NULL if the entity lacks it or is gone. Never reports.
SPFX_API const void *spfx_get(const spfx_world *world, spfx_entity entity, spfx_type type);

// The component for writing, marked as changed. Never NULL (see spfx_add).
SPFX_API void *spfx_edit_at(spfx_world *world, spfx_entity entity, spfx_type type, const char *file,
                            int line);
#define spfx_edit(world, entity, type) spfx_edit_at((world), (entity), (type), SPFX_SITE)

// ---- Iteration ----

// Zero-initialise, then call spfx_next until it returns false. No cleanup and no allocation, so break and
// return are fine, and loops may nest.
typedef struct spfx_row {
  spfx_entity entity;
  const void *data; // NULL for tags.
  bool include_off; // Set before the first call to visit switched-off entities too.
  uint32_t at_, end_, flush_;
} spfx_row;

// The next entity with the type. Entities that gain it during the loop, or get it back, are not visited;
// entities that lose it or are despawned are skipped.
SPFX_API bool spfx_next(const spfx_world *world, spfx_type type, spfx_row *row);

// How many living entities have the type, switched off or not.
SPFX_API uint32_t spfx_count(const spfx_world *world, spfx_type type);

// One contiguous run of a type's storage, for loops over thousands.
typedef struct spfx_span {
  const spfx_entity *entities;
  const uint8_t *skip; // Non-zero: removed, despawned or switched off.
  const void *data;    // count elements of the type's size; NULL for tags.
  uint32_t count;
} spfx_span;

// Fills span with run number `page` of a type; false past the last one. Transforms are not stored in runs:
// asking for theirs is reported and returns false, so loop over them with spfx_next.
SPFX_API bool spfx_page(const spfx_world *world, spfx_type type, uint32_t page, spfx_span *span);

// ---- Transforms ----
// Every entity has one: position, rotation in degrees (around Y, then X, then Z) and scale, relative to its
// parent. What you write is what you read back.

// The transform for reading, or NULL if the entity is gone.
SPFX_API const spfx_transform *spfx_transform_get(const spfx_world *world, spfx_entity entity);

SPFX_API spfx_transform *spfx_transform_edit_at(spfx_world *world, spfx_entity entity, const char *file,
                                                int line);
#define spfx_transform_edit(world, entity) spfx_transform_edit_at((world), (entity), SPFX_SITE)

// Adds delta to the position.
SPFX_API void spfx_move_at(spfx_world *world, spfx_entity entity, spfx_vec3 delta, const char *file,
                           int line);
#define spfx_move(world, entity, ...) spfx_move_at((world), (entity), __VA_ARGS__, SPFX_SITE)

// Sets the position and shows it there at once, without sliding from the old one.
SPFX_API void spfx_teleport_at(spfx_world *world, spfx_entity entity, spfx_vec3 position, const char *file,
                               int line);
#define spfx_teleport(world, entity, ...) spfx_teleport_at((world), (entity), __VA_ARGS__, SPFX_SITE)

// Turns the entity so that its -Z points at a place in the world, keeping +Y up.
SPFX_API void spfx_face_at(spfx_world *world, spfx_entity entity, spfx_vec3 point, const char *file,
                           int line);
#define spfx_face(world, entity, ...) spfx_face_at((world), (entity), __VA_ARGS__, SPFX_SITE)

// Where the entity is in the world now, correct straight after a write. A dead entity is reported.
SPFX_API spfx_vec3 spfx_world_position(const spfx_world *world, spfx_entity entity);
SPFX_API spfx_mat4 spfx_world_matrix(const spfx_world *world, spfx_entity entity);

// The distance between two entities in the world; infinity if either is gone.
SPFX_API float spfx_distance(const spfx_world *world, spfx_entity a, spfx_entity b);

// What to draw this frame: between the last two ticks by the frame's alpha. Follow cameras use the position.
SPFX_API spfx_mat4 spfx_render_matrix(const spfx_world *world, spfx_entity entity);
SPFX_API spfx_vec3 spfx_render_position(const spfx_world *world, spfx_entity entity);

// ---- Events ----
// An event is a small struct about one entity (its first member). Sent events are delivered once, at the end
// of the tick, in the order sent. Generated X_send and X_on wrap these.

// The payload is valid only during the call.
typedef void (*spfx_event_fn)(spfx_world *world, const void *payload, void *user);

typedef struct spfx_subscription {
  uint32_t id;
} spfx_subscription;

// Queues a copy of the payload. An event nobody listens to is dropped.
SPFX_API void spfx_send(spfx_world *world, spfx_event_type type, const void *payload);

// Calls fn for events of a type about `entity` (zero: any). The subscription ends by itself when that entity
// is despawned. Asking again with the same type, entity, fn and user returns the same subscription. Returns
// zero for an unknown type or NULL fn.
SPFX_API spfx_subscription spfx_on(spfx_world *world, spfx_event_type type, spfx_entity entity,
                                   spfx_event_fn fn, void *user);

// Ends a subscription; zero and ended ones are ignored. Safe inside a handler.
SPFX_API void spfx_off(spfx_world *world, spfx_subscription subscription);

// Ends every subscription. The app calls this before it unloads code that handlers point into.
SPFX_API void spfx_off_all(spfx_world *world);

// ---- Authors ----

typedef enum spfx_author_kind {
  SPFX_AUTHOR_NONE,
  SPFX_AUTHOR_C,
  SPFX_AUTHOR_SCRIPT,
  SPFX_AUTHOR_SHEET,
  SPFX_AUTHOR_BEHAVIOR,
  SPFX_AUTHOR_PHYSICS,
  SPFX_AUTHOR_ANIMATION,
  SPFX_AUTHOR_LOAD,
  SPFX_AUTHOR_NETWORK,
  SPFX_AUTHOR_EDITOR
} spfx_author_kind;

typedef struct spfx_author {
  spfx_author_kind kind;
  const char *path; // Script, sheet or source file, or behaviour name. Copied by the world.
  int line;         // Script line or sheet row; 0 if unknown.
  spfx_id object;   // The document object to jump to, or none.
} spfx_author;

// Attributes writes and diagnostics to `author`, over C sites, until spfx_author_end. Returns the previous
// author, which must be handed back.
SPFX_API spfx_author spfx_author_begin(spfx_world *world, spfx_author author);
SPFX_API void spfx_author_end(spfx_world *world, spfx_author previous);

#ifdef __cplusplus
}
#endif
#endif
