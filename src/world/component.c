#include "world/wld_internal.h"

#include <stdio.h>

// ---- The list of types on an entity ----

bool wld_types_have(const wld_types *types, spfx_type type) {
  for (uint32_t i = 0; i < types->count; i++)
    if (wld_types_at(types, i) == type) return true;
  return false;
}

static void types_push(spfx_world *w, wld_types *types, spfx_type type) {
  if (types->count >= 6 && types->count - 6u == types->capacity) {
    uint16_t grown = types->capacity ? (uint16_t)(types->capacity * 2) : 8;
    types->more =
        bas_realloc(w->allocator, types->more, sizeof(uint16_t) * types->capacity, sizeof(uint16_t) * grown);
    types->capacity = grown;
  }
  if (types->count < 6)
    types->few[types->count] = type;
  else
    types->more[types->count - 6] = type;
  types->count++;
}

static void types_remove(wld_types *types, spfx_type type) {
  uint32_t kept = 0;
  for (uint32_t i = 0; i < types->count; i++) {
    spfx_type t = wld_types_at(types, i);
    if (t == type) continue;
    if (kept < 6)
      types->few[kept] = t;
    else
      types->more[kept - 6] = t;
    kept++;
  }
  types->count = (uint16_t)kept;
}

// ---- Rows ----

static unsigned char *row_data(const wld_pool *pool, uint32_t row) {
  uint32_t at;
  const wld_page *page = &pool->pages.items[wld_page_of(row, &at)];
  return pool->size ? page->data + (size_t)at * pool->size : NULL;
}

static uint8_t *row_skip(const wld_pool *pool, uint32_t row) {
  uint32_t at;
  const wld_page *page = &pool->pages.items[wld_page_of(row, &at)];
  return &page->skip[at];
}

// The row, made if missing, and whether it was. The data of a new row is whatever was there before.
static unsigned char *put_row(spfx_world *w, uint32_t slot, spfx_type type, bool *made) {
  wld_pool *pool = wld_pool_of(w, type);
  uint32_t row = wld_row_of(pool, slot);
  *made = true;
  if (!row) {
    row = wld_row_add(w, pool, slot) + 1;
  } else if (*row_skip(pool, row - 1) & WLD_ROW_REMOVED) {
    *row_skip(pool, row - 1) = wld_record_at(w, slot)->flags & WLD_OFF_TREE ? WLD_ROW_OFF : 0;
    pool->live++;
    wld_row_revived(w, pool, row - 1);
  } else {
    *made = false;
  }
  if (*made) types_push(w, &wld_record_at(w, slot)->types, type);
  return row_data(pool, row - 1);
}

static void write_defaults(const spfx_type_info *info, unsigned char *data) {
  if (!info->size) return;
  if (info->defaults)
    memcpy(data, info->defaults, info->size);
  else
    memset(data, 0, info->size);
}

void *wld_component_put(spfx_world *w, uint32_t slot, spfx_type type) {
  bool made;
  unsigned char *data = put_row(w, slot, type, &made);
  if (made) write_defaults(wld_type_info(w->registry, type), data);
  return data;
}

void wld_components_despawn(spfx_world *w, uint32_t slot) {
  const wld_types *types = &wld_record_at(w, slot)->types;
  for (uint32_t i = 0; i < types->count; i++) {
    wld_pool *pool = w->pools[wld_types_at(types, i)];
    wld_row_remove(w, pool, wld_row_of(pool, slot) - 1);
  }
}

void wld_components_set_off(spfx_world *w, uint32_t slot, bool off) {
  const wld_types *types = &wld_record_at(w, slot)->types;
  for (uint32_t i = 0; i < types->count; i++) {
    const wld_pool *pool = w->pools[wld_types_at(types, i)];
    uint8_t *skip = row_skip(pool, wld_row_of(pool, slot) - 1);
    *skip = (uint8_t)(off ? *skip | WLD_ROW_OFF : *skip & ~WLD_ROW_OFF);
  }
}

// The row of a component that can be read: on a living entity or, inside a handler, on a despawned one.
static bool find_row(const spfx_world *w, spfx_entity e, spfx_type type, uint32_t *row) {
  uint32_t slot;
  if (type >= SPFX_MAX_TYPES || !w->pools[type] || !wld_find(w, e, &slot)) return false;
  *row = wld_row_of(w->pools[type], slot);
  if (!*row) return false;
  if (!(*row_skip(w->pools[type], --*row) & WLD_ROW_REMOVED)) return true;
  const wld_record *r = wld_record_at(w, slot);
  return r->flags & WLD_DYING && wld_types_have(&r->types, type);
}

// ---- Public ----

static void *scratch(spfx_world *w) {
  return memset(w->scratch, 0, sizeof(w->scratch));
}

// Finds what a write is about; otherwise reports it as "<verb> the <type> <link> <entity>".
static const spfx_type_info *find_target(spfx_world *w, spfx_entity e, spfx_type type, const char *file,
                                         int line, const char *verb, const char *link, uint32_t *slot) {
  const spfx_type_info *info = wld_type_info(w->registry, type);
  if (!info) {
    wld_report(w, "world.unknown-type", e, file, line,
               "Register the type, or make the tag with spfx_tag, first.",
               "%s used component type %u, which doesn't exist.", wld_site_text(w, file, line).text, type);
    return NULL;
  }
  if (spfx_alive(w, e) && wld_find(w, e, slot)) return info;
  char doing[320];
  snprintf(doing, sizeof(doing), "%s the %s %s", verb, info->name, link);
  wld_dead_write(w, e, file, line, doing);
  return NULL;
}

// Zero means default: a field left all zero takes its default, if that is something else.
static void fill_defaults(const spfx_type_info *info, unsigned char *data) {
  static const unsigned char zero[SPFX_MAX_COMPONENT_SIZE] = {0};
  const unsigned char *defaults = info->defaults;
  for (uint32_t i = 0; defaults && i < info->field_count; i++) {
    const spfx_field_info *f = &info->fields[i];
    size_t bytes = (size_t)f->size * f->count;
    if (memcmp(data + f->offset, zero, bytes) == 0) memcpy(data + f->offset, defaults + f->offset, bytes);
  }
}

void *spfx_add_at(spfx_world *w, spfx_entity e, spfx_type type, const void *value, const char *file,
                  int line) {
  uint32_t slot;
  const spfx_type_info *info = find_target(w, e, type, file, line, "added", "to", &slot);
  if (!info) return scratch(w);
  bool made = false;
  // A transform is always there, and its own module has to learn of the write.
  unsigned char *data = type == SPFX_TYPE_TRANSFORM
                            ? (unsigned char *)spfx_transform_edit_at(w, e, file, line)
                            : put_row(w, slot, type, &made);
  if (!info->size) return scratch(w);
  if (value) {
    memmove(data, value, info->size); // The value may be this very component.
    fill_defaults(info, data);
  } else if (made) {
    write_defaults(info, data);
  }
  return data;
}

void spfx_remove_at(spfx_world *w, spfx_entity e, spfx_type type, const char *file, int line) {
  uint32_t slot, row;
  if (!find_target(w, e, type, file, line, "removed", "from", &slot)) return;
  if (type == SPFX_TYPE_TRANSFORM) {
    wld_report(w, "world.remove-transform", e, file, line, "Despawn the entity, or switch it off.",
               "%s tried to remove a transform, but every entity has one.",
               wld_site_text(w, file, line).text);
    return;
  }
  if (!find_row(w, e, type, &row)) return;
  wld_row_remove(w, w->pools[type], row);
  types_remove(&wld_record_at(w, slot)->types, type);
}

bool spfx_has(const spfx_world *w, spfx_entity e, spfx_type type) {
  uint32_t row;
  if (!spfx_alive(w, e)) return false;
  return type == SPFX_TYPE_TRANSFORM || find_row(w, e, type, &row);
}

const void *spfx_get(const spfx_world *w, spfx_entity e, spfx_type type) {
  static const uint64_t tag = 0; // A tag has nothing to read, but NULL would mean that it is missing.
  uint32_t row;
  if (type == SPFX_TYPE_TRANSFORM) return spfx_transform_get(w, e);
  if (!find_row(w, e, type, &row)) return NULL;
  return w->pools[type]->size ? (const void *)row_data(w->pools[type], row) : &tag;
}

void *spfx_edit_at(spfx_world *w, spfx_entity e, spfx_type type, const char *file, int line) {
  uint32_t slot, row;
  if (type == SPFX_TYPE_TRANSFORM) return spfx_transform_edit_at(w, e, file, line);
  const spfx_type_info *info = find_target(w, e, type, file, line, "wrote to", "of", &slot);
  if (!info) return scratch(w);
  if (!find_row(w, e, type, &row)) {
    wld_report(w, "world.missing-component", e, file, line, "Add it first, or check that the entity has it.",
               "%s wrote to the %s of %s, which has none.", wld_site_text(w, file, line).text, info->name,
               wld_entity_text(w, slot).text);
    return scratch(w);
  }
  return info->size ? (void *)row_data(w->pools[type], row) : scratch(w);
}

size_t spfx_components(const spfx_world *w, spfx_entity e, spfx_type *out, size_t max) {
  uint32_t slot;
  if (!wld_find(w, e, &slot)) return 0;
  const wld_types *types = &wld_record_at(w, slot)->types;
  if (max) out[0] = SPFX_TYPE_TRANSFORM;
  for (uint32_t i = 0; i < types->count && i + 1u < max; i++) out[i + 1] = wld_types_at(types, i);
  return types->count + 1u;
}
