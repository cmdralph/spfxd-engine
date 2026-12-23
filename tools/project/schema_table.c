// What every kind of engine document may hold: the types, defaults and ranges of its fields. Component fields
// come from the generated descriptions, so they cannot drift from what the world holds.
#include "document/model.h"
#include "import/import.h"
#include "sheet/sheet.h"

#include <spfx/meta.h>
#include <spfx/script_component.h>

#include <math.h>
#include <stdio.h>

typedef struct known_field {
  const char *type, *kind, *key; // Document type, object kind ("": the head) and field.
  spfx_doc_field_type value;
  const char *fallback; // TOML text; NULL: no default.
  double min, max;      // Both zero: unlimited.
} known_field;

// The fields of everything that is not a component. Those of event sheets are in tools/sheet/doc_schema.c.
static const known_field FIELDS[] = {
    {"project", "", "name", SPFX_DOC_FIELD_STRING, NULL, 0, 0},
    {"project", "", "engine", SPFX_DOC_FIELD_STRING, NULL, 0, 0},
    {"project", "", "start_scene", SPFX_DOC_FIELD_ASSET, NULL, 0, 0},
    {"project", "", "window.size", SPFX_DOC_FIELD_LIST, "[1280, 720]", 0, 0},
    {"project", "", "world.tick_rate", SPFX_DOC_FIELD_INT, "60", 1, 1000},
    {"project", "", "world.pixels_per_unit", SPFX_DOC_FIELD_FLOAT, "100.0", 0.001, 100000},
    {"project", "", "export.macos.bundle_id", SPFX_DOC_FIELD_STRING, NULL, 0, 0},
    {"project", "", "export.always", SPFX_DOC_FIELD_LIST, NULL, 0, 0},
    {"project", "action", "name", SPFX_DOC_FIELD_STRING, NULL, 0, 0},
    {"project", "action", "keys", SPFX_DOC_FIELD_LIST, "[]", 0, 0},
    {"material", "", "base_color", SPFX_DOC_FIELD_COLOR, "\"#ffffff\"", 0, 0},
    {"material", "", "base_color_map", SPFX_DOC_FIELD_ASSET, NULL, 0, 0},
    {"material", "", "emissive", SPFX_DOC_FIELD_COLOR, "\"#000000\"", 0, 0},
    {"material", "", "roughness", SPFX_DOC_FIELD_FLOAT, "0.8", 0, 1},
    {"material", "", "metallic", SPFX_DOC_FIELD_FLOAT, "0.0", 0, 1},
    {"material", "", "double_sided", SPFX_DOC_FIELD_BOOL, "false", 0, 0},
    {"material", "", "cutout", SPFX_DOC_FIELD_BOOL, "false", 0, 0},
    {"asset", "", "size", SPFX_DOC_FIELD_INT, NULL, 0, 0},
    {"asset", "", "hash", SPFX_DOC_FIELD_STRING, NULL, 0, 0},
    {"asset", "", "filter", SPFX_DOC_FIELD_STRING, "\"linear\"", 0, 0},
    {"asset", "", "grid", SPFX_DOC_FIELD_LIST, NULL, 0, 0},
    {"asset", "", "scale", SPFX_DOC_FIELD_FLOAT, "1.0", 0.000001, 1000000},
    {"asset", "animation", "frames", SPFX_DOC_FIELD_LIST, "[]", 0, 0},
    {"asset", "animation", "fps", SPFX_DOC_FIELD_FLOAT, NULL, 0, 0},
};

static const struct {
  const char *type, *kind;
} KINDS[] = {
    {"scene", "entity"},   {"prefab", "entity"}, {"project", "action"}, {"asset", "animation"},
    {"sheet", "variable"}, {"sheet", "row"},     {"sheet", "if"},       {"sheet", "do"},
};

typedef struct component_field {
  const char *key; // "light.range"
  spfx_doc_field_rule rule;
} component_field;

typedef struct engine_schema {
  spfx_doc_schema schema; // First, so that the schema's address is this one's.
  spfx_allocator a;
  bas_arena arena;
  bas_map by_key; // Hash of the key -> index into fields.
  BAS_ARRAY(component_field) fields;
} engine_schema;

static uint64_t key_hash(const char *key) {
  return bas_hash_str(bas_str(key)) | 1;
}

static const char *add_field(engine_schema *s, const char *key, spfx_doc_field_rule rule) {
  component_field field = {bas_arena_strdup(&s->arena, bas_str(key)), rule};
  bas_map_set(&s->by_key, key_hash(key), (uint64_t)s->fields.count);
  BAS_PUSH(s->a, &s->fields, field);
  return field.key;
}

static spfx_doc_field_type doc_type_of(const spfx_field_info *field) {
  if (field->count > 1) return SPFX_DOC_FIELD_LIST;
  switch (field->kind) {
  case SPFX_KIND_BOOL: return SPFX_DOC_FIELD_BOOL;
  case SPFX_KIND_I32:
  case SPFX_KIND_U32: return SPFX_DOC_FIELD_INT;
  case SPFX_KIND_F32: return SPFX_DOC_FIELD_FLOAT;
  case SPFX_KIND_F64: return SPFX_DOC_FIELD_DOUBLE;
  case SPFX_KIND_VEC2: return SPFX_DOC_FIELD_VEC2;
  case SPFX_KIND_VEC3: return SPFX_DOC_FIELD_VEC3;
  case SPFX_KIND_RECT: return SPFX_DOC_FIELD_VEC4;
  case SPFX_KIND_COLOR: return SPFX_DOC_FIELD_COLOR;
  case SPFX_KIND_ENUM: return SPFX_DOC_FIELD_ENUM;
  case SPFX_KIND_STRING: return SPFX_DOC_FIELD_STRING;
  case SPFX_KIND_ENTITY: return SPFX_DOC_FIELD_OBJECT;
  case SPFX_KIND_ASSET: return SPFX_DOC_FIELD_ASSET;
  case SPFX_KIND_NONE: break;
  }
  return SPFX_DOC_FIELD_ANY;
}

static void add_color(doc_text *out, const float *channels) {
  int c[4];
  for (int i = 0; i < 4; i++) c[i] = (int)lroundf(channels[i] * 255);
  char text[12];
  if (c[3] == 255)
    snprintf(text, sizeof(text), "#%02x%02x%02x", c[0], c[1], c[2]);
  else
    snprintf(text, sizeof(text), "#%02x%02x%02x%02x", c[0], c[1], c[2], c[3]);
  doc_value_add_string(out, bas_str(text));
}

// The default of a field as a document would spell it, or NULL for one that has none.
static const char *default_text(engine_schema *s, const spfx_type_info *type, const spfx_field_info *field) {
  if (field->count > 1 || field->kind == SPFX_KIND_ASSET || field->kind == SPFX_KIND_ENTITY) return NULL;
  const unsigned char *at = type->defaults ? (const unsigned char *)type->defaults + field->offset : NULL;
  unsigned char value[16] = {0};
  if (at && field->kind != SPFX_KIND_STRING) memcpy(value, at, BAS_MIN(field->size, sizeof(value)));
  float floats[4];
  int32_t signed_value;
  uint32_t unsigned_value;
  double wide;
  memcpy(floats, value, sizeof(floats));
  memcpy(&signed_value, value, sizeof(signed_value));
  memcpy(&unsigned_value, value, sizeof(unsigned_value));
  memcpy(&wide, value, sizeof(wide));
  doc_text out = {.allocator = s->a};
  switch (field->kind) {
  case SPFX_KIND_BOOL: doc_text_add(&out, value[0] ? SPFX_STR("true") : SPFX_STR("false")); break;
  case SPFX_KIND_I32: doc_value_add_int(&out, signed_value); break;
  case SPFX_KIND_U32: doc_value_add_int(&out, unsigned_value); break;
  case SPFX_KIND_F32: (void)doc_value_add_float(&out, floats[0]); break;
  case SPFX_KIND_F64: (void)doc_value_add_double(&out, wide); break;
  case SPFX_KIND_VEC2: (void)doc_value_add_floats(&out, floats, 2); break;
  case SPFX_KIND_VEC3: (void)doc_value_add_floats(&out, floats, 3); break;
  case SPFX_KIND_RECT: (void)doc_value_add_floats(&out, floats, 4); break;
  case SPFX_KIND_COLOR: add_color(&out, floats); break;
  case SPFX_KIND_ENUM:
    for (uint32_t i = 0; i < field->value_count; i++)
      if (field->values[i].value == unsigned_value)
        doc_value_add_string(&out, bas_str(field->values[i].name));
    break;
  case SPFX_KIND_STRING: doc_value_add_string(&out, bas_str(at ? (const char *)at : "")); break;
  case SPFX_KIND_ENTITY:
  case SPFX_KIND_ASSET:
  case SPFX_KIND_NONE: break;
  }
  const char *text = out.len ? bas_arena_strdup(&s->arena, (spfx_str){out.ptr, out.len}) : NULL;
  doc_text_free(&out);
  return text;
}

static const spfx_field_meta *meta_of(const char *type, uint32_t field) {
  for (uint32_t i = 0; i < spfx_engine_meta_count; i++) {
    const spfx_meta *meta = spfx_engine_meta[i];
    for (uint32_t k = 0; k < meta->type_count; k++)
      if (!strcmp(meta->types[k].name, type) && field < meta->types[k].field_count)
        return &meta->types[k].fields[field];
  }
  return NULL;
}

static void add_component(engine_schema *s, const spfx_type_info *type) {
  // The bare name is the line that only says the component is there, and how an unknown one is told apart.
  spfx_doc_field_rule marker = {.type = SPFX_DOC_FIELD_ANY, .order = 1 + type->id * 64u};
  marker.current_key = add_field(s, type->name, marker);
  for (const char *const *was = type->was; was && *was; was++) add_field(s, *was, marker);
  for (uint32_t f = 0; f < type->field_count; f++) {
    const spfx_field_info *field = &type->fields[f];
    if (field->flags & SPFX_FIELD_TRANSIENT) continue;
    const spfx_field_meta *meta = meta_of(type->name, f);
    spfx_doc_field_rule rule = {.type = doc_type_of(field),
                                .default_value = default_text(s, type, field),
                                .order = 1 + type->id * 64u + f,
                                .min = meta ? meta->min : 0,
                                .max = meta ? meta->max : 0};
    char key[160], old[160];
    snprintf(key, sizeof(key), "%s.%s", type->name, field->name);
    // A field under an earlier name of its own or of its component is read as the current one.
    rule.current_key = NULL;
    const char *current = add_field(s, key, rule);
    rule.current_key = current;
    for (const char *const *was = field->was; was && *was; was++) {
      snprintf(old, sizeof(old), "%s.%s", type->name, *was);
      add_field(s, old, rule);
    }
    for (const char *const *was = type->was; was && *was; was++) {
      snprintf(old, sizeof(old), "%s.%s", *was, field->name);
      add_field(s, old, rule);
    }
  }
}

// "script.<slot>", which any name may be, and its "source" and "disabled". The fields a script declares
// itself are not known here.
static bool script_field(const char *key, spfx_doc_field_rule *out) {
  if (strncmp(key, "script.", 7) || !key[7]) return false;
  const char *field = strrchr(key, '.') + 1;
  if (field == key + 7) {
    *out = (spfx_doc_field_rule){.type = SPFX_DOC_FIELD_ANY, .order = 1 + SPFX_TYPE_SCRIPT * 64u};
    return true;
  }
  if (!strcmp(field, "source")) {
    *out = (spfx_doc_field_rule){.type = SPFX_DOC_FIELD_ASSET, .order = 1 + SPFX_TYPE_SCRIPT * 64u};
    return true;
  }
  if (strcmp(field, "disabled")) return false;
  *out = (spfx_doc_field_rule){
      .type = SPFX_DOC_FIELD_BOOL, .default_value = "false", .order = 2 + SPFX_TYPE_SCRIPT * 64u};
  return true;
}

static bool object_kind(void *user, const char *doc_type, const char *kind) {
  (void)user;
  for (int i = 0; i < BAS_COUNT(KINDS); i++)
    if (!strcmp(KINDS[i].type, doc_type) && !strcmp(KINDS[i].kind, kind)) return true;
  return false;
}

static bool field_rule(void *user, const char *doc_type, const char *kind, const char *key,
                       spfx_doc_field_rule *out) {
  const engine_schema *s = user;
  if (!strcmp(kind, "entity") && object_kind(user, doc_type, kind)) {
    // Written right after the reserved keys, and before the tags.
    if (!strcmp(key, "active")) {
      *out = (spfx_doc_field_rule){.type = SPFX_DOC_FIELD_BOOL, .default_value = "true"};
      return true;
    }
    if (!strcmp(key, "tags")) {
      *out = (spfx_doc_field_rule){.type = SPFX_DOC_FIELD_LIST, .default_value = "[]", .order = 1};
      return true;
    }
    uint64_t at;
    if (bas_map_get(&s->by_key, key_hash(key), &at) && !strcmp(s->fields.items[at].key, key)) {
      *out = s->fields.items[at].rule;
      return true;
    }
    return script_field(key, out);
  }
  if (!strcmp(doc_type, "sheet")) return sht_doc_field(kind, key, out);
  for (int i = 0; i < BAS_COUNT(FIELDS); i++) {
    const known_field *f = &FIELDS[i];
    if (strcmp(f->type, doc_type) || strcmp(f->kind, kind) || strcmp(f->key, key)) continue;
    *out = (spfx_doc_field_rule){
        .type = f->value, .default_value = f->fallback, .order = (uint32_t)i, .min = f->min, .max = f->max};
    return true;
  }
  return false;
}

const spfx_doc_schema *prj_engine_schema_create(spfx_allocator a) {
  a = bas_allocator_or_default(a);
  spfx_registry *registry = spfx_registry_create(a, (spfx_diag_sink){0});
  if (!registry) return NULL;
  engine_schema *s = BAS_NEW(a, engine_schema);
  s->a = a;
  s->schema = (spfx_doc_schema){s, object_kind, field_rule};
  bas_arena_init(&s->arena, a, 0);
  bas_map_init(&s->by_key, a);
  for (spfx_type t = spfx_registry_next(registry, 0); t; t = spfx_registry_next(registry, t))
    if (t != SPFX_TYPE_SCRIPT) add_component(s, spfx_registry_type(registry, t));
  spfx_registry_destroy(registry);
  return &s->schema;
}

void prj_engine_schema_destroy(const spfx_doc_schema *schema) {
  if (!schema) return;
  engine_schema *s = schema->user;
  BAS_ARRAY_FREE(s->a, &s->fields);
  bas_map_free(&s->by_key);
  bas_arena_free(&s->arena);
  BAS_DELETE(s->a, s);
}
