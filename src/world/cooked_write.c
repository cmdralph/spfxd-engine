// Writes a world, or a part of it, as a cooked blob: docs/modules/world.md, section 14. Equal state gives
// equal bytes, so types are sorted by name, every field is written on its own, and nothing depends on slots,
// type ids or addresses.
#include "world/wld_cooked.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct cook_type {
  spfx_type type;
  const spfx_type_info *info;
  uint32_t name, field_count; // Offset of the name; fields written.
  uint32_t rows, written;
  size_t at;            // Where its column starts in the blob.
  wld_plan *plan;       // From the layout to itself: checks values just as loading does.
  unsigned char *blank; // The defaults, with zeroes for padding and run-time-only fields.
  uint32_t lost;        // Values that could not be written as they are; `first` is about one of them.
  wld_convert_report first;
  uint32_t first_slot;
} cook_type;

typedef struct cooker {
  const spfx_world *w;
  bas_arena arena;
  BAS_ARRAY(uint32_t) slots; // Of the entities, in tree order.
  uint32_t *names;           // Offset of each entity's name.
  uint32_t *index_of;        // [slot] = index + 1, or 0 if it is not part of this.
  cook_type *types;          // Sorted by name.
  uint16_t *type_at;         // [type] = index into types.
  uint32_t type_count, field_count, value_count;
  bas_map strings; // Hash -> offset
  BAS_ARRAY(char) text;
  uint32_t text_count;
  bool text_full;
  uint32_t outside;   // References to entities that are not part of this.
  uint32_t bad_poses; // Transforms with a value that is not a number.
} cooker;

#define TOO_BIG(c, ...)                                                                                      \
  (wld_report_always((c)->w, "cook.too-big", (spfx_entity){0}, NULL, 0, "Split it into smaller scenes.",     \
                     __VA_ARGS__),                                                                           \
   false)

// ---- Text ----

// Stores each text once and returns its offset.
static uint32_t intern(cooker *c, const char *name) {
  bool cut;
  // Loading refuses a file with broken text in it, so one bad name must not get there.
  size_t len = wld_text_fit(name, strlen(name) + 1, SIZE_MAX, &cut);
  if (!len) return 0;
  for (uint64_t key = bas_hash(name, len, 0);; key++) {
    uint64_t at;
    if (!key) continue;
    if (bas_map_get(&c->strings, key, &at)) {
      const char *have = c->text.items + at;
      if (!strncmp(have, name, len) && !have[len]) return (uint32_t)at;
      continue;
    }
    if ((uint64_t)c->text.count + len + 1 > CKD_MAX_BYTES) {
      c->text_full = true;
      return 0;
    }
    at = (uint64_t)c->text.count;
    bas_map_set(&c->strings, key, at);
    BAS_RESERVE(c->arena.allocator, &c->text, c->text.count + (int)len + 1);
    memcpy(c->text.items + at, name, len);
    c->text.items[at + len] = 0;
    c->text.count += (int)len + 1;
    c->text_count++;
    return (uint32_t)at;
  }
}

static bool name_fits(const cooker *c, const char *name) {
  if (*name && strlen(name) <= CKD_MAX_NAME) return true;
  wld_report_always(c->w, "cook.name", (spfx_entity){0}, NULL, 0, "Give it a shorter name.",
                    "\"%s\" is not a name that can be saved. Names have 1 to %u bytes.",
                    wld_shorten(name).text, CKD_MAX_NAME);
  return false;
}

// ---- Collecting ----

static void collect_tree(cooker *c, uint32_t root) {
  for (uint32_t at = root; at; at = wld_walk(c->w, at, root, false)) {
    BAS_PUSH(c->arena.allocator, &c->slots, at - 1);
    c->index_of[at - 1] = (uint32_t)c->slots.count;
  }
}

static bool collect_entities(cooker *c, spfx_entity root) {
  const spfx_world *w = c->w;
  c->index_of = BAS_ARENA_ARRAY(&c->arena, uint32_t, w->slots.used);
  if (root.id) {
    uint32_t slot;
    if (!wld_find(w, root, &slot) || !(wld_record_at(w, slot)->flags & WLD_ALIVE)) {
      wld_report_always(w, "cook.dead", root, NULL, 0, "Check spfx_alive first.",
                        "The entity to cook is not there any more.");
      return false;
    }
    collect_tree(c, slot + 1);
  } else {
    for (uint32_t top = w->first_root; top; top = wld_record_at(w, top - 1)->next) collect_tree(c, top);
  }
  if ((uint32_t)c->slots.count > CKD_MAX_ENTITIES)
    return TOO_BIG(c, "There are %d entities to cook. The limit is %u.", c->slots.count, CKD_MAX_ENTITIES);
  c->names = BAS_ARENA_ARRAY(&c->arena, uint32_t, c->slots.count);
  return true;
}

static int by_name(const void *a, const void *b) {
  return strcmp(((const cook_type *)a)->info->name, ((const cook_type *)b)->info->name);
}

static void collect_types(cooker *c) {
  uint32_t *rows = BAS_ARENA_ARRAY(&c->arena, uint32_t, SPFX_MAX_TYPES);
  for (int i = 0; i < c->slots.count; i++) {
    const wld_types *types = &wld_record_at(c->w, c->slots.items[i])->types;
    for (uint32_t k = 0; k < types->count; k++) rows[wld_types_at(types, k)]++;
  }
  for (uint32_t t = 0; t < SPFX_MAX_TYPES; t++) c->type_count += rows[t] > 0;
  c->types = BAS_ARENA_ARRAY(&c->arena, cook_type, c->type_count);
  c->type_at = BAS_ARENA_ARRAY(&c->arena, uint16_t, SPFX_MAX_TYPES);
  uint32_t n = 0;
  for (uint32_t t = 0; t < SPFX_MAX_TYPES; t++) {
    if (!rows[t]) continue;
    const spfx_type_info *info = wld_type_info(c->w->registry, (spfx_type)t);
    c->types[n++] = (cook_type){.type = (spfx_type)t, .info = info, .rows = rows[t]};
  }
  if (n) qsort(c->types, n, sizeof(c->types[0]), by_name);
  for (uint32_t i = 0; i < n; i++) c->type_at[c->types[i].type] = (uint16_t)i;
}

static bool is_written(const spfx_field_info *field) {
  return !(field->flags & SPFX_FIELD_TRANSIENT);
}

// Checks the names and limits of a type and prepares writing its rows.
static bool prepare_type(cooker *c, cook_type *type) {
  const spfx_type_info *info = type->info;
  if (!name_fits(c, info->name)) return false;
  type->name = intern(c, info->name);
  type->blank = bas_arena_alloc_zero(&c->arena, info->size);
  for (uint32_t f = 0; f < info->field_count; f++) {
    const spfx_field_info *field = &info->fields[f];
    if (!is_written(field)) continue;
    if (!name_fits(c, field->name)) return false;
    intern(c, field->name);
    for (uint32_t v = 0; v < field->value_count; v++) {
      if (!name_fits(c, field->values[v].name)) return false;
      intern(c, field->values[v].name);
    }
    if (field->value_count > CKD_MAX_VALUES || wld_field_count(field) > UINT16_MAX)
      return TOO_BIG(c, "The field \"%s\" of \"%s\" has too many choices or elements.", field->name,
                     info->name);
    if (info->defaults)
      memcpy(type->blank + field->offset, (const char *)info->defaults + field->offset,
             (size_t)field->size * wld_field_count(field));
    type->field_count++;
    c->value_count += field->value_count;
  }
  if (type->field_count > CKD_MAX_FIELDS)
    return TOO_BIG(c, "The type \"%s\" has %u fields. The limit is %u.", info->name, type->field_count,
                   CKD_MAX_FIELDS);
  c->field_count += type->field_count;
  type->plan = wld_plan_make_without(c->arena.allocator, info, info, SPFX_FIELD_TRANSIENT);
  return true;
}

static bool prepare_text(cooker *c) {
  uint64_t name_bytes = 0;
  for (int i = 0; i < c->slots.count; i++) {
    const char *name = wld_name_at(c->w, c->slots.items[i]);
    name_bytes += strlen(name);
    c->names[i] = intern(c, name);
  }
  if (c->text_full || name_bytes > CKD_MAX_TEXT)
    return TOO_BIG(c, "The names in this scene add up to more than 256 MiB.");
  return true;
}

// ---- Writing ----

static size_t put_u16(unsigned char *p, uint32_t value) {
  uint16_t v = (uint16_t)value;
  memcpy(p, &v, sizeof(v));
  return sizeof(v);
}
static size_t put_u32(unsigned char *p, uint32_t value) {
  memcpy(p, &value, sizeof(value));
  return sizeof(value);
}
static size_t put_u64(unsigned char *p, uint64_t value) {
  memcpy(p, &value, sizeof(value));
  return sizeof(value);
}
static size_t put_vec3(cooker *c, unsigned char *p, spfx_vec3 value, float fallback) {
  float v[3] = {value.x, value.y, value.z};
  for (int i = 0; i < 3; i++) {
    if (isfinite(v[i])) continue;
    v[i] = fallback;
    c->bad_poses++;
  }
  memcpy(p, v, sizeof(v));
  return sizeof(v);
}

static uint64_t pad4(uint64_t size) {
  return (size + 3) & ~(uint64_t)3;
}

static void write_types(cooker *c, unsigned char *type_at, unsigned char *field_at, unsigned char *value_at) {
  uint32_t next_field = 0, next_value = 0;
  for (uint32_t t = 0; t < c->type_count; t++) {
    const cook_type *type = &c->types[t];
    type_at += put_u32(type_at, type->name);
    type_at += put_u32(type_at, type->info->version);
    type_at += put_u32(type_at, type->info->size);
    type_at += put_u32(type_at, next_field);
    type_at += put_u32(type_at, type->field_count);
    type_at += put_u32(type_at, 0);
    next_field += type->field_count;
    for (uint32_t f = 0; f < type->info->field_count; f++) {
      const spfx_field_info *field = &type->info->fields[f];
      if (!is_written(field)) continue;
      field_at += put_u32(field_at, intern(c, field->name));
      field_at += put_u16(field_at, (uint32_t)field->kind); // The kind, then an unused zero.
      field_at += put_u16(field_at, wld_field_count(field));
      field_at += put_u32(field_at, field->offset);
      field_at += put_u32(field_at, field->size);
      field_at += put_u32(field_at, next_value);
      field_at += put_u32(field_at, field->value_count);
      next_value += field->value_count;
      for (uint32_t v = 0; v < field->value_count; v++) {
        value_at += put_u32(value_at, intern(c, field->values[v].name));
        value_at += put_u32(value_at, field->values[v].value);
      }
    }
  }
}

static void write_entities(cooker *c, unsigned char *p) {
  for (int i = 0; i < c->slots.count; i++) {
    uint32_t slot = c->slots.items[i];
    const wld_record *record = wld_record_at(c->w, slot);
    const spfx_transform *local = &wld_pose_at(c->w, slot)->local;
    // The first entity is the root even when it has a parent outside.
    p += put_u32(p, i && record->parent ? c->index_of[record->parent - 1] : 0);
    p += put_u32(p, c->names[i]);
    p += put_u64(p, record->stable_id.value);
    p += put_vec3(c, p, local->position, 0);
    p += put_vec3(c, p, local->rotation, 0);
    p += put_vec3(c, p, local->scale, 1);
    p += put_u32(p, record->flags & WLD_OFF ? CKD_ENTITY_OFF : 0);
  }
}

// Turns the handles in a written row into indices.
static void write_links(cooker *c, const spfx_type_info *info, unsigned char *row) {
  for (uint32_t f = 0; f < info->field_count; f++) {
    const spfx_field_info *field = &info->fields[f];
    if (field->kind != SPFX_KIND_ENTITY || !is_written(field)) continue;
    for (uint32_t i = 0; i < wld_field_count(field); i++) {
      unsigned char *at = row + field->offset + (size_t)i * 8;
      spfx_entity target;
      uint32_t slot, index = 0;
      memcpy(&target, at, 8);
      if (!target.id) continue;
      if (wld_find(c->w, target, &slot)) index = c->index_of[slot];
      if (!index) c->outside++;
      put_u64(at, index);
    }
  }
}

static void write_columns(cooker *c, unsigned char *blob) {
  for (uint32_t t = 0; t < c->type_count; t++) {
    put_u32(blob + c->types[t].at, t);
    put_u32(blob + c->types[t].at + 4, c->types[t].rows);
  }
  for (int i = 0; i < c->slots.count; i++) {
    uint32_t slot = c->slots.items[i];
    const wld_types *types = &wld_record_at(c->w, slot)->types;
    for (uint32_t k = 0; k < types->count; k++) {
      cook_type *type = &c->types[c->type_at[wld_types_at(types, k)]];
      uint32_t size = type->info->size, row = type->written++;
      unsigned char *entities = blob + type->at + CKD_COLUMN_SIZE;
      put_u32(entities + (size_t)row * 4, (uint32_t)i);
      if (!size) continue;
      unsigned char *out = entities + (size_t)type->rows * 4 + (size_t)row * size;
      wld_convert_report report = {0};
      memcpy(out, type->blank, size);
      wld_plan_apply(type->plan, spfx_get(c->w, wld_handle_at(c->w, slot), type->type), out, &report);
      if (report.lost && !type->lost) type->first = report, type->first_slot = slot;
      type->lost += report.lost;
      write_links(c, type->info, out);
    }
  }
}

static spfx_bytes write_blob(cooker *c, spfx_id asset, spfx_allocator allocator) {
  uint64_t sizes[CKD_SECTIONS] = {[CKD_STRS] = (uint64_t)c->text.count,
                                  [CKD_TYPE] = (uint64_t)c->type_count * CKD_TYPE_SIZE,
                                  [CKD_FLDS] = (uint64_t)c->field_count * CKD_FIELD_SIZE,
                                  [CKD_VALS] = (uint64_t)c->value_count * CKD_VALUE_SIZE,
                                  [CKD_ENTS] = (uint64_t)c->slots.count * CKD_ENTITY_SIZE};
  const uint32_t counts[CKD_SECTIONS] = {
      c->text_count, c->type_count, c->field_count, c->value_count, (uint32_t)c->slots.count, c->type_count};
  uint64_t offsets[CKD_SECTIONS], total = CKD_HEADER_SIZE + CKD_SECTIONS * CKD_SECTION_SIZE;
  for (int s = 0; s < CKD_SECTIONS; s++) {
    offsets[s] = total;
    for (uint32_t t = 0; s == CKD_COMP && t < c->type_count; t++) {
      cook_type *type = &c->types[t];
      type->at = (size_t)(total + sizes[s]);
      sizes[s] += CKD_COLUMN_SIZE + (uint64_t)type->rows * 4 + pad4((uint64_t)type->rows * type->info->size);
    }
    total += pad4(sizes[s]);
  }
  if (total > CKD_MAX_BYTES) {
    (void)TOO_BIG(c, "The cooked scene would have %llu MiB. The limit is 256 MiB.",
                  (unsigned long long)(total >> 20));
    return (spfx_bytes){0};
  }
  unsigned char *blob = bas_alloc_zero(allocator, (size_t)total), *p = blob;
  p += put_u32(p, CKD_MAGIC);
  p += put_u16(p, CKD_FORMAT);
  p += put_u16(p, CKD_KIND_SCENE);
  p += put_u32(p, (uint32_t)total);
  p += put_u32(p, CKD_SECTIONS);
  p += put_u64(p, asset.value);
  p += put_u64(p, 0);
  for (int s = 0; s < CKD_SECTIONS; s++) {
    p += put_u32(p, ckd_tags[s]);
    p += put_u32(p, (uint32_t)offsets[s]);
    p += put_u32(p, (uint32_t)sizes[s]);
    p += put_u32(p, counts[s]);
  }
  memcpy(blob + offsets[CKD_STRS], c->text.items, (size_t)c->text.count);
  write_types(c, blob + offsets[CKD_TYPE], blob + offsets[CKD_FLDS], blob + offsets[CKD_VALS]);
  write_entities(c, blob + offsets[CKD_ENTS]);
  write_columns(c, blob);
  return (spfx_bytes){blob, (size_t)total};
}

// Said at the end, because whoever listens may change the world.
static void report_losses(const cooker *c) {
  const spfx_entity none = {0};
  for (uint32_t t = 0; t < c->type_count; t++) {
    const cook_type *type = &c->types[t];
    if (!type->lost) continue;
    spfx_entity e = wld_handle_at(c->w, type->first_slot);
    wld_report_always(c->w, "cook.value", e, NULL, 0, "Correct the value and save again.",
                      "\"%s\" of \"%s\" on \"%s\" holds %s, which cannot be saved. In the file it %s.",
                      type->first.first_field, type->info->name, wld_shorten(spfx_entity_name(c->w, e)).text,
                      type->first.first_value, type->first.first_fate);
  }
  if (c->bad_poses)
    wld_report_always(
        c->w, "cook.transform", none, NULL, 0, "Look for a division by zero in what moves them.",
        "%u positions, rotations or scales are not numbers. The file has the default instead.", c->bad_poses);
  if (c->outside)
    wld_report_always(
        c->w, "cook.reference", none, NULL, 0, "Point them at entities inside the scene.",
        "%u references lead to entities that are gone or not part of this scene. They were left "
        "empty in the file.",
        c->outside);
}

spfx_bytes spfx_cook(const spfx_world *w, spfx_entity root, spfx_id asset, spfx_allocator allocator) {
  cooker c = {.w = w};
  bas_arena_init(&c.arena, w->allocator, 0);
  bas_map_init(&c.strings, w->allocator);
  BAS_PUSH(w->allocator, &c.text, 0); // Offset 0 is the empty text.
  c.text_count = 1;
  spfx_bytes blob = {0};
  bool good = collect_entities(&c, root);
  if (good) collect_types(&c);
  for (uint32_t t = 0; good && t < c.type_count; t++) good = prepare_type(&c, &c.types[t]);
  if (good && prepare_text(&c)) blob = write_blob(&c, asset, bas_allocator_or_default(allocator));
  if (blob.ptr) report_losses(&c);
  for (uint32_t t = 0; t < c.type_count; t++) wld_plan_free(c.types[t].plan);
  BAS_ARRAY_FREE(w->allocator, &c.slots);
  BAS_ARRAY_FREE(w->allocator, &c.text);
  bas_map_free(&c.strings);
  bas_arena_free(&c.arena);
  return blob;
}

void spfx_cooked_free(spfx_allocator allocator, spfx_bytes data) {
  bas_free(bas_allocator_or_default(allocator), (void *)(uintptr_t)data.ptr, data.len);
}
