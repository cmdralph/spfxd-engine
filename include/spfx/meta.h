// What people see: labels, tooltips, units, ranges and event-sheet phrases. Generated into libspfx_tools
// only, so games carry none of it. Matched to spfx/reflect.h entries by name.
#ifndef SPFX_META_H
#define SPFX_META_H

#include <spfx/reflect.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_field_meta {
  const char *label;     // NULL: made from the name.
  const char *doc;       // Tooltip and reference text.
  const char *unit;      // "m", "m/s", "deg", "deg/s", "s", "px", "%" or NULL.
  const char *says;      // A sentence with the value in it: "Jumps {} high". NULL: none.
  const char *sheet;     // Phrase such as "{entity} color": set, add, compare and changed blocks. NULL: none.
  double min, max, step; // All zero: unbounded.
  const char *const *value_labels; // ENUM: one per value.
} spfx_field_meta;

typedef struct spfx_item_meta {
  const char *name; // Component, event or function name.
  const char *label, *doc, *sheet;
  uint32_t field_count;
  const spfx_field_meta *fields; // In the order of the matching info's fields or params.
} spfx_item_meta;

typedef struct spfx_meta {
  const spfx_item_meta *types;
  uint32_t type_count;
  const spfx_item_meta *events;
  uint32_t event_count;
  const spfx_item_meta *functions;
  uint32_t function_count;
} spfx_meta;

// The metadata of every engine schema, one entry per schema file, for the inspector, the sheet editor and
// reference docs.
SPFX_API extern const spfx_meta *const spfx_engine_meta[];
SPFX_API extern const uint32_t spfx_engine_meta_count;

#ifdef __cplusplus
}
#endif
#endif
