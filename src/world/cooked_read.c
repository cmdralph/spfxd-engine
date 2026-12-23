// Checks a cooked blob before anything uses it: docs/modules/world.md, section 15. The bytes may come from
// anywhere, so sizes are worked out in 64 bits and compared before memory is asked for, and values are only
// ever copied out.
#include "world/wld_cooked.h"

#include <math.h>
#include <stdio.h>

const uint32_t ckd_tags[CKD_SECTIONS] = {CKD_TAG('S', 'T', 'R', 'S'), CKD_TAG('T', 'Y', 'P', 'E'),
                                         CKD_TAG('F', 'L', 'D', 'S'), CKD_TAG('V', 'A', 'L', 'S'),
                                         CKD_TAG('E', 'N', 'T', 'S'), CKD_TAG('C', 'O', 'M', 'P')};
static const char *const section_names[CKD_SECTIONS] = {"text",   "type",   "field",
                                                        "choice", "entity", "component"};
#define TAG_TOMB CKD_TAG('T', 'O', 'M', 'B')

// ---- Messages ----

#define MAX_WARNINGS 16u

void ckd_error(ckd_log *log, const char *code, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  bas_report(log->sink, (spfx_diag){.severity = SPFX_ERROR, .code = code, .hint = hint, .asset = log->asset},
             "%s", message);
}

void ckd_warn(ckd_log *log, spfx_id object, const char *code, const char *hint, const char *format, ...) {
  if (log->warnings++ >= MAX_WARNINGS) return;
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  spfx_diag diag = {
      .severity = SPFX_WARNING, .code = code, .hint = hint, .asset = log->asset, .object = object};
  bas_report(log->sink, diag, "%s", message);
}

void ckd_log_end(ckd_log *log) {
  if (log->warnings <= MAX_WARNINGS) return;
  spfx_diag diag = {.severity = SPFX_WARNING, .code = "cooked.more", .asset = log->asset};
  bas_report(log->sink, diag, "%u more values or types in this scene could not be used as they are.",
             log->warnings - MAX_WARNINGS);
}

#define HINT_DAMAGED "Cook the scene again from its project."

#define DAMAGED(r, ...)                                                                                      \
  (ckd_error((r)->log, "cooked.damaged", HINT_DAMAGED, "This cooked scene is damaged: " __VA_ARGS__), false)
#define TOO_BIG(r, ...)                                                                                      \
  (ckd_error((r)->log, "cooked.too-big", "Split the scene into smaller ones.", __VA_ARGS__), false)

// ---- Reading ----

typedef struct section {
  const unsigned char *at;
  uint32_t offset, size, count;
  bool found;
} section;

typedef struct reader {
  const unsigned char *data;
  size_t size;
  bas_arena *arena;
  ckd_log *log;
  ckd_view *view;
  section sections[CKD_SECTIONS];
} reader;

static uint32_t read_u16(const unsigned char *p) {
  uint16_t v;
  memcpy(&v, p, sizeof(v));
  return v;
}

static uint64_t read_u64(const unsigned char *p) {
  uint64_t v;
  memcpy(&v, p, sizeof(v));
  return v;
}

static bool check_header(reader *r) {
  if (r->size < CKD_HEADER_SIZE) return DAMAGED(r, "it ends inside its header.");
  if (ckd_u32(r->data) != CKD_MAGIC) return DAMAGED(r, "it does not start like a cooked scene.");
  uint32_t format = read_u16(r->data + 4), kind = read_u16(r->data + 6);
  if (format > CKD_FORMAT) {
    ckd_error(r->log, "cooked.newer", "Update the engine, or cook the scene again with this version.",
              "This scene was made by a newer version of the engine.");
    return false;
  }
  if (format != CKD_FORMAT) return DAMAGED(r, "its format number is %u.", format);
  if (kind == CKD_KIND_SAVE) {
    ckd_error(r->log, "cooked.kind", "Load a scene or a prefab here.", "This is a saved game, not a scene.");
    return false;
  }
  if (kind != CKD_KIND_SCENE) return DAMAGED(r, "it is of the unknown kind %u.", kind);
  if (r->size > CKD_MAX_BYTES)
    return TOO_BIG(r, "This scene has %zu MiB. The limit is 256 MiB.", r->size >> 20);
  if (ckd_u32(r->data + 8) != r->size)
    return DAMAGED(r, "it should have %u bytes and has %zu.", ckd_u32(r->data + 8), r->size);
  if (read_u64(r->data + 24) != 0) return DAMAGED(r, "the unused part of its header is not empty.");
  return true;
}

static bool check_sections(reader *r) {
  uint32_t count = ckd_u32(r->data + 12);
  if (count > CKD_MAX_SECTIONS) return DAMAGED(r, "it lists %u sections.", count);
  uint64_t table_end = CKD_HEADER_SIZE + (uint64_t)count * CKD_SECTION_SIZE;
  if (table_end > r->size) return DAMAGED(r, "it ends inside its section table.");
  for (uint32_t i = 0; i < count; i++) {
    const unsigned char *entry = r->data + CKD_HEADER_SIZE + (size_t)i * CKD_SECTION_SIZE;
    uint32_t tag = ckd_u32(entry);
    section s = {.offset = ckd_u32(entry + 4), .size = ckd_u32(entry + 8), .count = ckd_u32(entry + 12)};
    int known = 0;
    while (known < CKD_SECTIONS && ckd_tags[known] != tag) known++;
    if (tag == TAG_TOMB) return DAMAGED(r, "it has a section that only saved games have.");
    if (known == CKD_SECTIONS) {
      ckd_error(r->log, "cooked.newer", "Update the engine, or cook the scene again with this version.",
                "This scene was made by a newer version of the engine: it has a section this one lacks.");
      return false;
    }
    if (r->sections[known].found) return DAMAGED(r, "it has two %s sections.", section_names[known]);
    if (s.offset < table_end || (uint64_t)s.offset + s.size > r->size)
      return DAMAGED(r, "its %s section lies outside the file.", section_names[known]);
    for (int k = 0; k < CKD_SECTIONS; k++) {
      const section *other = &r->sections[k];
      if (other->found && s.offset < (uint64_t)other->offset + other->size &&
          other->offset < (uint64_t)s.offset + s.size)
        return DAMAGED(r, "its %s and %s sections overlap.", section_names[k], section_names[known]);
    }
    s.at = r->data + s.offset;
    s.found = true;
    r->sections[known] = s;
  }
  static const uint32_t item_size[CKD_SECTIONS] = {
      0, CKD_TYPE_SIZE, CKD_FIELD_SIZE, CKD_VALUE_SIZE, CKD_ENTITY_SIZE, 0};
  for (int k = 0; k < CKD_SECTIONS; k++) {
    const section *s = &r->sections[k];
    if (!s->found) return DAMAGED(r, "its %s section is missing.", section_names[k]);
    if (item_size[k] && (uint64_t)s->count * item_size[k] != s->size)
      return DAMAGED(r, "the size of its %s section does not fit its count.", section_names[k]);
  }
  return true;
}

// Checking the whole text once makes every later string check constant time: a string is good if it starts
// where the one before it ended.
static bool check_strings(reader *r) {
  const section *s = &r->sections[CKD_STRS];
  if (!s->size || s->at[0] || s->at[s->size - 1]) return DAMAGED(r, "its texts are not terminated.");
  if (!bas_utf8_valid((spfx_str){(const char *)s->at, s->size}))
    return DAMAGED(r, "its texts are not valid UTF-8.");
  uint32_t ends = 0;
  for (uint32_t i = 0; i < s->size; i++) ends += s->at[i] == 0;
  if (ends != s->count) return DAMAGED(r, "it has %u texts and promises %u.", ends, s->count);
  return true;
}

// NULL, after reporting, if there is no string there.
static const char *read_text(reader *r, uint32_t offset) {
  const section *s = &r->sections[CKD_STRS];
  if (offset < s->size && (offset == 0 || s->at[offset - 1] == 0)) return (const char *)s->at + offset;
  (void)DAMAGED(r, "a name points at %u, where no text starts.", offset);
  return NULL;
}

// The name of a type, field or value. These are compared with each other, so their length has a limit. A name
// the registry would refuse can't come from the writer.
static const char *read_name(reader *r, uint32_t offset) {
  const char *name = read_text(r, offset);
  if (!name) return NULL;
  size_t len = 0;
  while (len <= CKD_MAX_NAME && (unsigned char)name[len] >= 0x20 && name[len] != 0x7f) len++;
  if (len && len <= CKD_MAX_NAME && !name[len]) return name;
  (void)DAMAGED(r, "the name of a type, field or choice is empty, too long or not plain text.");
  return NULL;
}

// ---- Types ----

static bool kind_fits(uint32_t kind, uint32_t size) {
  switch (kind) {
  case SPFX_KIND_BOOL: return size == 1;
  case SPFX_KIND_I32:
  case SPFX_KIND_U32:
  case SPFX_KIND_F32: return size == 4;
  case SPFX_KIND_F64:
  case SPFX_KIND_VEC2:
  case SPFX_KIND_ENTITY:
  case SPFX_KIND_ASSET: return size == 8;
  case SPFX_KIND_VEC3: return size == 12;
  case SPFX_KIND_COLOR:
  case SPFX_KIND_RECT: return size == 16;
  case SPFX_KIND_ENUM: return size == 1 || size == 4;
  case SPFX_KIND_STRING: return size >= 1;
  default: return false;
  }
}

// Reads one field. *next_value is the first value no earlier field owns: sharing would let a small file
// describe far more than it holds.
static bool read_field(reader *r, const spfx_type_info *type, const unsigned char *p, spfx_field_info *out,
                       uint32_t *next_value) {
  const char *name = read_name(r, ckd_u32(p));
  if (!name) return false;
  uint32_t kind = p[4], count = read_u16(p + 6);
  uint32_t offset = ckd_u32(p + 8), size = ckd_u32(p + 12);
  uint32_t first = ckd_u32(p + 16), values = ckd_u32(p + 20);
  if (kind == SPFX_KIND_NONE || kind > SPFX_KIND_ASSET)
    return DAMAGED(r, "the field \"%s\" is of the unknown kind %u.", name, kind);
  if (!kind_fits(kind, size)) return DAMAGED(r, "the field \"%s\" has the wrong size, %u.", name, size);
  if (p[5] || !count) return DAMAGED(r, "the description of the field \"%s\" is broken.", name);
  if ((uint64_t)offset + (uint64_t)size * count > type->size)
    return DAMAGED(r, "the field \"%s\" lies outside \"%s\".", name, type->name);
  if (values > CKD_MAX_VALUES)
    return TOO_BIG(r, "The field \"%s\" has %u choices. The limit is %u.", name, values, CKD_MAX_VALUES);
  if (kind != SPFX_KIND_ENUM && values)
    return DAMAGED(r, "the field \"%s\" has choices but is not one.", name);
  const section *vals = &r->sections[CKD_VALS];
  if (first != *next_value || values > vals->count - first)
    return DAMAGED(r, "the choices of the field \"%s\" are not where they should be.", name);
  *next_value += values;

  spfx_value_info *list = BAS_ARENA_ARRAY(r->arena, spfx_value_info, values);
  for (uint32_t i = 0; i < values; i++) {
    const unsigned char *v = vals->at + (size_t)(first + i) * CKD_VALUE_SIZE;
    list[i] = (spfx_value_info){.name = read_name(r, ckd_u32(v)), .value = ckd_u32(v + 4)};
    if (!list[i].name) return false;
  }
  *out = (spfx_field_info){.name = name,
                           .kind = (spfx_kind)kind,
                           .offset = offset,
                           .size = size,
                           .count = count,
                           .values = list,
                           .value_count = values};
  return true;
}

static bool read_type(reader *r, const unsigned char *p, spfx_type_info *out, uint32_t *next_field,
                      uint32_t *next_value) {
  *out = (spfx_type_info){.name = read_name(r, ckd_u32(p)), .version = ckd_u32(p + 4)};
  if (!out->name) return false;
  uint32_t size = ckd_u32(p + 8), first = ckd_u32(p + 12), count = ckd_u32(p + 16);
  if (size > SPFX_MAX_COMPONENT_SIZE)
    return TOO_BIG(r, "The type \"%s\" has %u bytes. The limit is %u.", out->name, size,
                   SPFX_MAX_COMPONENT_SIZE);
  if (count > CKD_MAX_FIELDS)
    return TOO_BIG(r, "The type \"%s\" has %u fields. The limit is %u.", out->name, count, CKD_MAX_FIELDS);
  if (ckd_u32(p + 20)) return DAMAGED(r, "the description of the type \"%s\" is broken.", out->name);
  const section *flds = &r->sections[CKD_FLDS];
  if (first != *next_field || count > flds->count - first)
    return DAMAGED(r, "the fields of the type \"%s\" are not where they should be.", out->name);
  *next_field += count;
  out->size = size;
  out->align = 1;
  spfx_field_info *fields = BAS_ARENA_ARRAY(r->arena, spfx_field_info, count);
  for (uint32_t i = 0; i < count; i++) {
    if (!read_field(r, out, flds->at + (size_t)(first + i) * CKD_FIELD_SIZE, &fields[i], next_value))
      return false;
    for (uint32_t k = 0; k < i; k++) {
      if (!strcmp(fields[k].name, fields[i].name))
        return DAMAGED(r, "the type \"%s\" has two fields called \"%s\".", out->name, fields[i].name);
    }
  }
  out->fields = fields;
  out->field_count = count;
  return true;
}

static bool read_types(reader *r) {
  const section *s = &r->sections[CKD_TYPE];
  if (s->count > SPFX_MAX_TYPES)
    return TOO_BIG(r, "This scene uses %u types. The limit is %u.", s->count, SPFX_MAX_TYPES);
  ckd_type *types = BAS_ARENA_ARRAY(r->arena, ckd_type, s->count);
  uint32_t next_field = 0, next_value = 0;
  for (uint32_t i = 0; i < s->count; i++) {
    if (!read_type(r, s->at + (size_t)i * CKD_TYPE_SIZE, &types[i].info, &next_field, &next_value))
      return false;
    for (uint32_t k = 0; k < i; k++) {
      if (!strcmp(types[k].info.name, types[i].info.name))
        return DAMAGED(r, "the type \"%s\" is there twice.", types[i].info.name);
    }
  }
  if (next_field != r->sections[CKD_FLDS].count || next_value != r->sections[CKD_VALS].count)
    return DAMAGED(r, "it has fields or choices that belong to no type.");
  r->view->types = types;
  r->view->type_count = s->count;
  return true;
}

// ---- Entities ----

static spfx_vec3 read_vec3(reader *r, const unsigned char *p, float fallback, const ckd_entity *entity,
                           const char *what) {
  float v[3];
  bool bad = false;
  memcpy(v, p, sizeof(v));
  for (int i = 0; i < 3; i++) {
    if (isfinite(v[i])) continue;
    v[i] = fallback;
    bad = true;
  }
  if (bad)
    ckd_warn(r->log, entity->id, "cooked.value", "Set it again in the scene and save.",
             "The %s of \"%s\" was not a number and went back to its default.", what,
             wld_shorten(entity->name).text);
  return (spfx_vec3){v[0], v[1], v[2]};
}

static bool read_entity(reader *r, uint32_t index, uint64_t *text, bas_map *ids) {
  const unsigned char *p = r->sections[CKD_ENTS].at + (size_t)index * CKD_ENTITY_SIZE;
  ckd_entity *e = &r->view->entities[index];
  uint32_t parent = ckd_u32(p);
  // Only earlier entities can be parents, so there are no cycles.
  if (parent > index) return DAMAGED(r, "entity %u comes before its parent.", index);
  uint32_t depth = parent ? r->view->entities[parent - 1].depth + 1u : 1u;
  if (depth > SPFX_MAX_DEPTH)
    return TOO_BIG(r, "Entity %u is more than %u levels deep.", index, SPFX_MAX_DEPTH);
  r->view->depth = BAS_MAX(r->view->depth, depth);
  const char *name = read_text(r, ckd_u32(p + 4));
  if (!name) return false;
  *text += strlen(name);
  if (*text > CKD_MAX_TEXT) return TOO_BIG(r, "The names in this scene add up to more than 256 MiB.");

  *e = (ckd_entity){.name = name, .id = {read_u64(p + 8)}, .parent = parent, .depth = (uint16_t)depth};
  if (e->id.value) {
    if (bas_map_get(ids, e->id.value, NULL))
      return DAMAGED(r, "two entities have the id %016llx.", (unsigned long long)e->id.value);
    bas_map_set(ids, e->id.value, 1);
  }
  if (strchr(name, '/')) {
    ckd_warn(r->log, e->id, "cooked.name", "Give the entity a name without \"/\".",
             "The name \"%s\" has a \"/\", which separates names in a path. The entity stays unnamed.",
             wld_shorten(name).text);
    e->name = "";
  }
  e->local.position = read_vec3(r, p + 16, 0, e, "position");
  e->local.rotation = read_vec3(r, p + 28, 0, e, "rotation");
  e->local.scale = read_vec3(r, p + 40, 1, e, "scale");
  e->off = (ckd_u32(p + 52) & CKD_ENTITY_OFF) != 0;
  return true;
}

static bool read_entities(reader *r) {
  uint32_t count = r->sections[CKD_ENTS].count;
  if (count > CKD_MAX_ENTITIES)
    return TOO_BIG(r, "This scene has %u entities. The limit is %u.", count, CKD_MAX_ENTITIES);
  r->view->entities = BAS_ARENA_ARRAY(r->arena, ckd_entity, count);
  r->view->entity_count = count;
  bas_map ids;
  bas_map_init(&ids, r->arena->allocator);
  uint64_t text = 0;
  bool good = true;
  for (uint32_t i = 0; good && i < count; i++) good = read_entity(r, i, &text, &ids);
  bas_map_free(&ids);
  return good;
}

// ---- Columns ----

static bool read_columns(reader *r) {
  const section *s = &r->sections[CKD_COMP];
  uint64_t at = 0;
  uint32_t next_type = 0;
  for (uint32_t c = 0; c < s->count; c++) {
    if (s->size - at < CKD_COLUMN_SIZE) return DAMAGED(r, "it ends inside a component list.");
    uint32_t type = ckd_u32(s->at + at), rows = ckd_u32(s->at + at + 4);
    at += CKD_COLUMN_SIZE;
    if (type >= r->view->type_count) return DAMAGED(r, "a component list is of the unknown type %u.", type);
    if (type < next_type) return DAMAGED(r, "its component lists are out of order.");
    next_type = type + 1;
    ckd_type *column = &r->view->types[type];
    uint64_t bytes = ((uint64_t)rows * column->info.size + 3) & ~(uint64_t)3;
    if ((uint64_t)rows * 4 + bytes > s->size - at)
      return DAMAGED(r, "the list of \"%s\" is longer than the file.", column->info.name);
    column->rows = rows;
    column->entities = s->at + at;
    column->data = column->entities + (size_t)rows * 4;
    uint32_t lowest = 0;
    for (uint32_t i = 0; i < rows; i++) {
      uint32_t entity = ckd_u32(column->entities + (size_t)i * 4);
      if (entity >= r->view->entity_count)
        return DAMAGED(r, "a \"%s\" belongs to entity %u, which is not there.", column->info.name, entity);
      if (entity < lowest)
        return DAMAGED(r, "the entities with a \"%s\" are out of order.", column->info.name);
      lowest = entity + 1;
    }
    at += (uint64_t)rows * 4 + bytes;
  }
  if (at != s->size) return DAMAGED(r, "there is something after its last component list.");
  return true;
}

bool ckd_check(spfx_bytes data, bas_arena *arena, ckd_log *log, ckd_view *view) {
  reader r = {.data = data.ptr, .size = data.len, .arena = arena, .log = log, .view = view};
  *view = (ckd_view){0};
  // The id comes first, so that even a refusal names the asset.
  if (r.size >= CKD_HEADER_SIZE && ckd_u32(r.data) == CKD_MAGIC) log->asset.value = read_u64(r.data + 16);
  view->asset = log->asset;
  return check_header(&r) && check_sections(&r) && check_strings(&r) && read_types(&r) && read_entities(&r) &&
         read_columns(&r);
}
