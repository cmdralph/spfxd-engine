// Shared by convert.c, cooked_read.c, cooked_write.c and prefab.c: the cooked format and its checked view.
#ifndef WLD_COOKED_H
#define WLD_COOKED_H

#include "world/wld_internal.h"

// ---- The format: docs/modules/world.md, section 14 ----

#define CKD_TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define CKD_MAGIC           CKD_TAG('S', 'P', 'F', 'C')
#define CKD_FORMAT          1u
#define CKD_KIND_SCENE      1u
#define CKD_KIND_SAVE       2u
#define CKD_ENTITY_OFF      1u

enum {
  CKD_HEADER_SIZE = 32,
  CKD_SECTION_SIZE = 16,
  CKD_TYPE_SIZE = 24,
  CKD_FIELD_SIZE = 24,
  CKD_VALUE_SIZE = 8,
  CKD_ENTITY_SIZE = 56,
  CKD_COLUMN_SIZE = 8 // Before the entity list.
};

// The sections of a scene, in the order they are written.
enum { CKD_STRS, CKD_TYPE, CKD_FLDS, CKD_VALS, CKD_ENTS, CKD_COMP, CKD_SECTIONS };
extern const uint32_t ckd_tags[CKD_SECTIONS];

#define CKD_MAX_BYTES    ((uint64_t)256 << 20)
#define CKD_MAX_DATA     ((uint64_t)512 << 20) // Component data after conversion.
#define CKD_MAX_TEXT     ((uint64_t)256 << 20) // Entity names added up, since many entities can share one.
#define CKD_MAX_ENTITIES 1048576u
#define CKD_MAX_SECTIONS 8u
#define CKD_MAX_FIELDS   256u
#define CKD_MAX_VALUES   256u
#define CKD_MAX_NAME     255u // Bytes in the name of a type, field or value.

// ---- cooked_read.c ----

// Delivers what loading has to say. Damaged data can hold millions of bad values, so warnings stop after a
// few and ckd_log_end counts the rest.
typedef struct ckd_log {
  spfx_diag_sink sink;
  spfx_id asset;
  uint32_t warnings;
} ckd_log;

void ckd_error(ckd_log *log, const char *code, const char *hint, const char *format, ...) SPFX_PRINTF(4, 5);
void ckd_warn(ckd_log *log, spfx_id object, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(5, 6);
void ckd_log_end(ckd_log *log);

typedef struct ckd_entity {
  const char *name;
  spfx_id id;
  spfx_transform local;
  uint32_t parent; // Index + 1; 0 for a root.
  uint16_t depth;  // A root's is 1.
  bool off;
} ckd_entity;

// A type as the blob describes it, and its column. The rows are still in the blob, at any alignment.
typedef struct ckd_type {
  spfx_type_info info;
  uint32_t rows;
  const unsigned char *entities, *data;
} ckd_type;

typedef struct ckd_view {
  spfx_id asset;
  ckd_entity *entities;
  ckd_type *types;
  uint32_t entity_count, type_count, depth;
} ckd_view;

// Checks everything that does not depend on the registry. The view points into data and the arena. False,
// with one error, if the structure is damaged or over a limit.
bool ckd_check(spfx_bytes data, bas_arena *arena, ckd_log *log, ckd_view *view);

static inline uint32_t ckd_u32(const unsigned char *p) {
  uint32_t v;
  memcpy(&v, p, sizeof(v));
  return v;
}

// ---- convert.c ----

// Like wld_plan_make, but fields of `to` with any of these SPFX_FIELD_* flags keep their default.
wld_plan *wld_plan_make_without(spfx_allocator a, const spfx_type_info *from, const spfx_type_info *to,
                                uint32_t flags);
// The next field of `from` at or after *index that nothing in `to` takes, or NULL. *index moves past it.
const spfx_field_info *wld_plan_dropped(const wld_plan *plan, uint32_t *index);

// The bytes of the longest text in p that is valid UTF-8, ends before a NUL and fits a capacity that includes
// the NUL. *cut tells whether anything was left out or the NUL was missing.
size_t wld_text_fit(const char *p, size_t size, size_t capacity, bool *cut);

// A name short enough for a message.
typedef struct wld_short_name {
  char text[80];
} wld_short_name;
wld_short_name wld_shorten(const char *name);
// What to do about values that a changed type can't hold. Those of scripts and event sheets have no "was"
// list.
const char *wld_renamed_hint(const spfx_type_info *type);

static inline uint32_t wld_field_count(const spfx_field_info *f) {
  return f->count ? f->count : 1;
}

#endif
