// Type descriptions: what the generator emits and what tags, scripts and C modules register at run time.
// Loading, hot reload, scripts, saves, networking and the inspector all read these. Only what a running game
// needs is here; labels, tooltips and phrases are in spfx/meta.h.
#ifndef SPFX_REFLECT_H
#define SPFX_REFLECT_H

#include <spfx/world.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum spfx_kind {
  SPFX_KIND_NONE,
  SPFX_KIND_BOOL, // One byte, 0 or 1.
  SPFX_KIND_I32,
  SPFX_KIND_U32,
  SPFX_KIND_F32,
  SPFX_KIND_F64, // Numbers declared by scripts.
  SPFX_KIND_VEC2,
  SPFX_KIND_VEC3,
  SPFX_KIND_COLOR,
  SPFX_KIND_RECT,
  SPFX_KIND_ENUM,   // Unsigned, 1 or 4 bytes; matched by value name.
  SPFX_KIND_STRING, // char[size], always NUL-terminated.
  SPFX_KIND_ENTITY, // spfx_entity
  SPFX_KIND_ASSET   // An spfx_*_ref.
} spfx_kind;

enum {
  SPFX_FIELD_NO_SAVE = 1 << 0,    // Left out of saves.
  SPFX_FIELD_NET = 1 << 1,        // Sent from server to clients.
  SPFX_FIELD_NET_SMOOTH = 1 << 2, // Clients blend between updates.
  SPFX_FIELD_TRANSIENT = 1 << 3,  // Run-time only: never written to any file.
  SPFX_FIELD_HIDDEN = 1 << 4      // Not shown in the inspector.
};

typedef struct spfx_value_info {
  const char *name;       // As written in files.
  const char *const *was; // Earlier names, ending in NULL; NULL if never renamed.
  uint32_t value;
} spfx_value_info;

typedef struct spfx_field_info {
  const char *name;
  const char *const *was;
  spfx_kind kind;
  uint32_t offset, size; // size is one element's; for strings the capacity including the NUL.
  uint32_t count;        // Fixed array length; 0 means 1.
  uint32_t flags;        // SPFX_FIELD_*
  const spfx_value_info *values;
  uint32_t value_count;
  const char *asset; // ASSET: "image", "mesh", "material", "script", "font" or "audio".
} spfx_field_info;

typedef struct spfx_type_info {
  spfx_type id; // 0: the registry picks one.
  const char *name;
  const char *const *was;
  uint32_t version; // Raised by the author when the meaning of stored data changes.
  uint32_t size, align;
  uint32_t field_count;
  const spfx_field_info *fields;
  const void *defaults; // size bytes; NULL: all zero.
} spfx_type_info;

typedef struct spfx_event_info {
  spfx_event_type id;
  const char *name;
  uint32_t size;
  uint32_t field_count; // The first field is always `entity`.
  const spfx_field_info *fields;
} spfx_event_info;

// A function sheets and scripts can call. The generator writes `call`, which unpacks args and calls C.
typedef struct spfx_function_info {
  const char *name;
  uint32_t size; // Bytes of the argument block.
  uint32_t param_count;
  const spfx_field_info *params;
  spfx_kind result; // NONE: an action. BOOL: also a condition. Else an expression.
  void (*call)(spfx_world *world, const void *args, void *result);
} spfx_function_info;

struct spfx_schema {
  const spfx_type_info *types;
  uint32_t type_count;
  const spfx_event_info *events;
  uint32_t event_count;
  const spfx_function_info *functions;
  uint32_t function_count;
};

// Adds or replaces a schema's types, events and functions as one unit, copying every string and table, so the
// code that owns them may be unloaded. Types and events are matched by name; a subscription follows its event
// to a new id and ends if only another name has its old one. False, changing nothing, if anything is invalid,
// would replace something of the engine's with something else, or would change an existing layout while a
// world using this registry is inside a tick or frame.
SPFX_API bool spfx_registry_add(spfx_registry *registry, const spfx_schema *schema);

// Adds or replaces one type made at run time. Zero offsets, size and align are computed. A name keeps its id.
// Worlds holding the type are converted by field name at once. Zero on failure, as for spfx_registry_add.
SPFX_API spfx_type spfx_registry_declare(spfx_registry *registry, const spfx_type_info *info);

// Descriptions. NULL or zero if unknown; pointers stay valid until that entry is replaced.
SPFX_API const spfx_type_info *spfx_registry_type(const spfx_registry *registry, spfx_type type);
SPFX_API spfx_type spfx_registry_find(const spfx_registry *registry, const char *name);
SPFX_API spfx_type spfx_registry_next(const spfx_registry *registry, spfx_type after);
SPFX_API const spfx_event_info *spfx_registry_event(const spfx_registry *registry, spfx_event_type type);
SPFX_API const spfx_function_info *spfx_registry_function(const spfx_registry *registry, uint32_t index);

#ifdef __cplusplus
}
#endif
#endif
