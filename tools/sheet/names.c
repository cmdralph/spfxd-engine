// What a word in a sheet can mean: members of entities, libraries, components and their fields, functions of
// the schema, and the fields of other scripts.
#include "sheet/sheet.h"

#include <spfx/transform.h>

#include <stdio.h>

// ---- Lists of names ----

bool sht_name_list_has(const sht_name_list *list, const char *name) {
  for (int i = 0; i < list->count; i++)
    if (!strcmp(list->items[i], name)) return true;
  return false;
}

void sht_name_list_add(const sht_names *names, sht_name_list *list, const char *name) {
  if (!sht_name_list_has(list, name)) BAS_PUSH(names->env->allocator, list, name);
}

const char *sht_nearest(const sht_name_list *list, const char *name) {
  return sct_nearest(name, list->items, (size_t)list->count);
}

// ---- Fixed names ----

static const sht_member members[] = {
    {"name", SHT_TEXT, false, false, false},       {"alive", SHT_BOOL, false, false, true},
    {"active", SHT_BOOL, false, false, false},     {"parent", SHT_ENTITY, true, false, true},
    {"position", SHT_VECTOR, false, false, false}, {"x", SHT_NUMBER, false, false, false},
    {"y", SHT_NUMBER, false, false, false},        {"z", SHT_NUMBER, false, false, false},
    {"rotation", SHT_VECTOR, false, false, false}, {"angle", SHT_NUMBER, false, false, false},
    {"scale", SHT_VECTOR, false, false, false},    {"has", SHT_BOOL, false, true, true},
    {"get", SHT_ANY, false, true, true},           {"find", SHT_ENTITY, true, true, true},
    {"children", SHT_ANY, false, true, true},      {"world_position", SHT_VECTOR, false, true, true},
    {"set", SHT_ANY, false, true, true},           {"add", SHT_ANY, false, true, true},
    {"remove", SHT_ANY, false, true, true},        {"despawn", SHT_ANY, false, true, true},
    {"teleport", SHT_ANY, false, true, true},
};

const sht_member *sht_members(size_t *count) {
  *count = (size_t)BAS_COUNT(members);
  return members;
}

const sht_member *sht_find_member(const char *name) {
  for (int i = 0; i < BAS_COUNT(members); i++)
    if (!strcmp(members[i].name, name)) return &members[i];
  return NULL;
}

static const sht_library libraries[] = {
    {"math", SHT_NUMBER,
     " abs acos asin atan atan2 ceil clamp cos cosh deg exp floor fmod isfinite isinf isnan ldexp lerp log "
     "log10 "
     "map max min noise pow rad random round sign sin sinh sqrt tan tanh ",
     " e huge nan phi pi sqrt2 tau "},
    {"vector", SHT_VECTOR,
     " abs angle ceil clamp create cross dot floor lerp magnitude max min normalize sign ", " one zero "},
    {"color", SHT_COLOR, " hex rgb ", " black blue green red transparent white yellow "},
    {"input", SHT_BOOL, " axis held pressed released ", " "},
    {"time", SHT_NUMBER, " ", " now step tick "},
    {"string", SHT_TEXT, " byte char find format len lower match rep reverse split sub upper ", " "},
};

const sht_library *sht_find_library(const char *name) {
  for (int i = 0; i < BAS_COUNT(libraries); i++)
    if (!strcmp(libraries[i].name, name)) return &libraries[i];
  return NULL;
}

void sht_library_names(const sht_names *names, sht_name_list *out) {
  for (int i = 0; i < BAS_COUNT(libraries); i++) sht_name_list_add(names, out, libraries[i].name);
}

const char *sht_taken_name(const char *name) {
  static const char *const words[] = {
      "and", "break", "do", "else",   "elseif", "end",  "false", "for",   "function", "if",   "in", "local",
      "nil", "not",   "or", "repeat", "return", "then", "true",  "until", "while",    "self", "dt"};
  // Every script's component has these, whatever it declares.
  static const char *const parts[] = {"entity", "run", "run_once", "stop", "source", "disabled", "started"};
  for (int i = 0; i < BAS_COUNT(words); i++)
    if (!strcmp(words[i], name)) return "is a word of the language";
  if (!strncmp(name, "spfx_", 5) || !strncmp(name, "once_", 5) || !strncmp(name, "every_", 6) ||
      !strncmp(name, "image_", 6))
    return "starts like the names the engine makes itself";
  for (int i = 0; i < BAS_COUNT(parts); i++)
    if (!strcmp(parts[i], name)) return "already means something in every sheet";
  if (sht_find_library(name)) return "is where values such as math.pi or color.red come from";
  return sht_find_member(name) ? "already means something on every entity" : NULL;
}

// ---- The schema ----

sht_type sht_type_of(spfx_kind kind) {
  static const sht_kind kinds[] = {
      [SPFX_KIND_NONE] = SHT_NIL,      [SPFX_KIND_BOOL] = SHT_BOOL,   [SPFX_KIND_I32] = SHT_NUMBER,
      [SPFX_KIND_U32] = SHT_NUMBER,    [SPFX_KIND_F32] = SHT_NUMBER,  [SPFX_KIND_F64] = SHT_NUMBER,
      [SPFX_KIND_VEC2] = SHT_VECTOR,   [SPFX_KIND_VEC3] = SHT_VECTOR, [SPFX_KIND_COLOR] = SHT_COLOR,
      [SPFX_KIND_RECT] = SHT_ANY,      [SPFX_KIND_ENUM] = SHT_TEXT,   [SPFX_KIND_STRING] = SHT_TEXT,
      [SPFX_KIND_ENTITY] = SHT_ENTITY, [SPFX_KIND_ASSET] = SHT_ASSET,
  };
  return (sht_type){.kind = (int)kind < BAS_COUNT(kinds) ? kinds[kind] : SHT_ANY,
                    .nobody = kind == SPFX_KIND_ENTITY};
}

const char *sht_component(const sht_names *names, const char *name) {
  for (size_t i = 0; i < names->component_count; i++)
    if (!strcmp(names->components[i], name)) return names->components[i];
  return NULL;
}

const spfx_function_info *sht_find_function(const spfx_registry *registry, const char *name, bool *method) {
  const spfx_function_info *function;
  for (uint32_t i = 0; (function = spfx_registry_function(registry, i)); i++)
    if (!strcmp(function->name, name)) return sct_function_offered(function, method) ? function : NULL;
  return NULL;
}

static const char *parts_of(spfx_kind kind) {
  return kind == SPFX_KIND_VEC2   ? "xy"
         : kind == SPFX_KIND_VEC3 ? "xyz"
         : kind == SPFX_KIND_RECT ? "xywh"
                                  : "";
}

// The field that name is a part of: size for size_x.
static const spfx_field_info *whole_field(const spfx_type_info *component, const char *name) {
  size_t length = strlen(name);
  if (length < 3 || name[length - 2] != '_') return NULL;
  for (uint32_t i = 0; i < component->field_count; i++) {
    const spfx_field_info *field = &component->fields[i];
    if (field->count <= 1 && strlen(field->name) == length - 2 && !strncmp(field->name, name, length - 2) &&
        strchr(parts_of(field->kind), name[length - 1]))
      return field;
  }
  return NULL;
}

static bool reachable(const spfx_field_info *field) {
  return field->count <= 1 && field->kind != SPFX_KIND_RECT && sct_good_name(field->name) &&
         !(field->flags & SPFX_FIELD_TRANSIENT);
}

bool sht_find_field(const spfx_type_info *component, const char *name, sht_type *type) {
  for (uint32_t i = 0; i < component->field_count; i++) {
    const spfx_field_info *field = &component->fields[i];
    if (strcmp(field->name, name)) continue;
    *type = sht_type_of(field->kind);
    return reachable(field);
  }
  *type = (sht_type){.kind = SHT_NUMBER};
  return whole_field(component, name) != NULL;
}

void sht_field_names(const sht_names *names, const spfx_type_info *component, sht_name_list *out) {
  for (uint32_t i = 0; i < component->field_count; i++) {
    const spfx_field_info *field = &component->fields[i];
    if (field->count > 1) continue;
    if (reachable(field)) sht_name_list_add(names, out, field->name);
    for (const char *part = parts_of(field->kind); *part; part++)
      sht_name_list_add(names, out, bas_arena_printf(names->arena, "%s_%c", field->name, *part));
  }
}

const spfx_item_meta *sht_item_meta(const spfx_script_env *env, const char *name, bool function) {
  for (size_t m = 0; m < env->meta_count; m++) {
    const spfx_item_meta *items = function ? env->metas[m]->functions : env->metas[m]->types;
    uint32_t count = function ? env->metas[m]->function_count : env->metas[m]->type_count;
    for (uint32_t i = 0; i < count; i++)
      if (!strcmp(items[i].name, name)) return &items[i];
  }
  return NULL;
}

const char *sht_field_phrase(const sht_names *names, const char *component, const char *field) {
  const spfx_registry *registry = names->env->registry;
  const spfx_type_info *info = spfx_registry_type(registry, spfx_registry_find(registry, component));
  const spfx_item_meta *meta = sht_item_meta(names->env, component, false);
  if (!info || !meta) return NULL;
  const spfx_field_info *whole = whole_field(info, field);
  for (uint32_t i = 0; i < info->field_count && i < meta->field_count; i++) {
    const char *phrase = meta->fields[i].sheet;
    if (!phrase) continue;
    if (!strcmp(info->fields[i].name, field)) return phrase;
    if (whole == &info->fields[i])
      return bas_arena_printf(names->arena, "%s %c", phrase, field[strlen(field) - 1]);
  }
  return NULL;
}

// ---- Fields of scripts and sheets ----

void sht_fields_free(sht_fields *fields, spfx_allocator a) {
  BAS_ARRAY_FREE(a, &fields->items);
  bas_map_free(&fields->by_name);
  bas_arena_free(&fields->arena);
}

static void fields_clear(sht_fields *fields, spfx_allocator a) {
  sht_fields_free(fields, a);
  bas_map_init(&fields->by_name, a);
  bas_arena_init(&fields->arena, a, 4096);
}

// The place of a name in the map: where it is, or the free one where it belongs.
static uint64_t slot_of(const sht_fields *fields, const char *name, sht_field **found) {
  uint64_t key = bas_hash_str(bas_str(name)) | 1, at;
  for (*found = NULL; bas_map_get(&fields->by_name, key, &at); key += 2)
    if (!strcmp(fields->items.items[at].name, name)) {
      *found = &fields->items.items[at];
      break;
    }
  return key;
}

static void add_field(sht_fields *fields, spfx_allocator a, const char *name, sht_kind kind, uint64_t file) {
  sht_field *known;
  uint64_t key = slot_of(fields, name, &known);
  if (known) {
    if (known->kind != kind) known->kind = SHT_ANY;
    if (known->only != file) known->only = 0;
    return;
  }
  bas_map_set(&fields->by_name, key, (uint64_t)fields->items.count);
  BAS_PUSH(a, &fields->items, ((sht_field){bas_arena_strdup(&fields->arena, bas_str(name)), kind, file}));
}

// Made anew only when a file has declared something else since the last time.
static const sht_fields *environment_fields(const spfx_script_env *env) {
  sht_fields *fields = sht_env_fields((spfx_script_env *)env); // A cache, so the environment stays the same.
  uint64_t key = 1;
  for (int i = 0; i < env->files.count; i++) {
    const sct_file *file = env->files.items[i];
    key = bas_hash(&file->source.id.value, sizeof(file->source.id.value), key);
    for (size_t k = 0; k < file->declaration.field_count; k++) {
      const spfx_script_declared_field *field = &file->declaration.fields[k];
      key = bas_hash(field->name, strlen(field->name) + 1, key ^ (uint64_t)field->kind);
    }
  }
  if (fields->built && fields->key == key) return fields;
  fields_clear(fields, env->allocator);
  for (int i = 0; i < env->files.count; i++) {
    const sct_file *file = env->files.items[i];
    for (size_t k = 0; k < file->declaration.field_count; k++) {
      const spfx_script_declared_field *field = &file->declaration.fields[k];
      add_field(fields, env->allocator, field->name, sht_type_of(field->kind).kind, file->source.id.value);
    }
  }
  fields->key = key;
  fields->built++;
  return fields;
}

// This sheet's own fields are what the document says now, not what it said when it was last compiled.
static bool declared_elsewhere(const sht_names *names, const sht_field *field) {
  return field && field->only != names->sheet.value;
}

bool sht_other(const sht_names *names, const char *name, sht_kind *kind) {
  sht_field *env, *sheet;
  slot_of(names->fields, name, &env);
  slot_of(&names->sheets, name, &sheet);
  if (!declared_elsewhere(names, env)) env = NULL;
  *kind = !env && !sheet                             ? SHT_ANY
          : env && sheet && env->kind != sheet->kind ? SHT_ANY
          : sheet                                    ? sheet->kind
                                                     : env->kind;
  return env || sheet;
}

// Some twice, which the search for the nearest doesn't mind. Looking for them would take the square of the
// number of names.
void sht_other_names(const sht_names *names, sht_name_list *out) {
  spfx_allocator a = names->env->allocator;
  for (int i = 0; i < names->fields->items.count; i++)
    if (declared_elsewhere(names, &names->fields->items.items[i]))
      BAS_PUSH(a, out, names->fields->items.items[i].name);
  for (int i = 0; i < names->sheets.items.count; i++) BAS_PUSH(a, out, names->sheets.items.items[i].name);
}

// ---- Opening ----

static void add_variables_of(sht_names *names, const spfx_store *store, spfx_id sheet) {
  spfx_at head = {.doc = sheet};
  size_t count = spfx_doc_children(store, head, NULL, 0);
  spfx_id *children = BAS_ARENA_ARRAY(names->arena, spfx_id, count);
  spfx_doc_children(store, head, children, count);
  for (size_t i = 0; i < count; i++) {
    spfx_at at = {sheet, children[i]};
    const char *kind = spfx_doc_kind(store, at);
    if (!kind || strcmp(kind, "variable")) continue;
    const char *name = sht_field_text(names, store, at, "name"), *code;
    if (!name) continue;
    sht_variable variable;
    bool good = sht_read_variable(names, store, at, &variable, &code);
    add_field(&names->sheets, names->env->allocator, name, good ? variable.type.kind : SHT_ANY, sheet.value);
  }
  names->problem = names->hint = NULL; // Said when that sheet is compiled.
}

void sht_names_open(sht_names *names, const spfx_script_env *env, const spfx_store *store, spfx_id sheet,
                    bas_arena *arena) {
  *names = (sht_names){.arena = arena, .env = env, .sheet = sheet};
  names->components = sct_components(env->registry, arena, &names->component_count);
  names->fields = environment_fields(env);
  fields_clear(&names->sheets, env->allocator);
  size_t count = store ? spfx_store_documents(store, NULL, 0) : 0;
  spfx_id *documents = BAS_ARENA_ARRAY(arena, spfx_id, count);
  if (count) spfx_store_documents(store, documents, count);
  for (size_t i = 0; i < count; i++) {
    const char *type = spfx_store_type(store, documents[i]);
    if (type && !strcmp(type, "sheet")) add_variables_of(names, store, documents[i]);
  }
}

void sht_names_free(sht_names *names) {
  if (!names->env) return;
  spfx_allocator a = names->env->allocator;
  BAS_ARRAY_FREE(a, &names->row_variables);
  sht_fields_free(&names->sheets, a);
  BAS_ARRAY_FREE(a, &names->needs);
  BAS_ARRAY_FREE(a, &names->images);
}
