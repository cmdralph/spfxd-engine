#include "world/wld_internal.h"

#include <math.h>
#include <stdio.h>

#define REG_MAX_FIELDS    256u // Also the most values of an enum and parameters of a function.
#define REG_MAX_NAME      255u
#define REG_FIRST_PROJECT 128u
#define REG_FIRST_RUNTIME 1024u

// Every entry lives in an arena of its own, so replacing one frees exactly its strings and tables.
typedef struct reg_type {
  spfx_type_info info;
  bas_arena memory;
  spfx_type next; // The next type whose name has the same hash.
} reg_type;

typedef struct reg_event {
  spfx_event_info info;
  bas_arena memory;
} reg_event;

typedef struct reg_function {
  spfx_function_info info;
  bas_arena memory;
} reg_function;

struct spfx_registry {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  reg_type *types[SPFX_MAX_TYPES];
  bas_map names;                 // Hash of a name -> the first type of that hash.
  BAS_ARRAY(reg_event *) events; // Indexed by id.
  BAS_ARRAY(reg_function *) functions;
  spfx_world *worlds;
  uint32_t epoch;
  uint8_t last_serial;
  bool engine_ready; // From here on the engine's own types are fixed.
};

static bool reg_fail(const spfx_registry *r, const char *hint, const char *format, ...) SPFX_PRINTF(3, 4);
static bool reg_fail(const spfx_registry *r, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  bas_report(r->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "world.bad-type", .hint = hint}, "%s",
             message);
  return false;
}

// ---- Checking and copying descriptions ----

static bool name_ok(const char *name) {
  spfx_str text = bas_str(name);
  if (!text.len || text.len > REG_MAX_NAME || !bas_utf8_valid(text)) return false;
  for (size_t i = 0; i < text.len; i++)
    if ((unsigned char)text.ptr[i] < 0x20 || text.ptr[i] == 0x7f) return false;
  return true;
}

static bool same_text(const char *a, const char *b) {
  return a == b || (a && b && strcmp(a, b) == 0);
}

static uint32_t kind_size(spfx_kind kind) { // 0: the field says.
  switch (kind) {
  case SPFX_KIND_BOOL: return 1;
  case SPFX_KIND_I32:
  case SPFX_KIND_U32:
  case SPFX_KIND_F32: return 4;
  case SPFX_KIND_F64:
  case SPFX_KIND_VEC2:
  case SPFX_KIND_ENTITY:
  case SPFX_KIND_ASSET: return 8;
  case SPFX_KIND_VEC3: return 12;
  case SPFX_KIND_COLOR:
  case SPFX_KIND_RECT: return 16;
  case SPFX_KIND_NONE:
  case SPFX_KIND_ENUM:
  case SPFX_KIND_STRING: break;
  }
  return 0;
}

static uint32_t field_align(const spfx_field_info *f) {
  switch (f->kind) {
  case SPFX_KIND_BOOL:
  case SPFX_KIND_STRING: return 1;
  case SPFX_KIND_F64:
  case SPFX_KIND_ENTITY:
  case SPFX_KIND_ASSET: return 8;
  case SPFX_KIND_ENUM: return f->size;
  default: return 4;
  }
}

static const char *copy_text(bas_arena *memory, const char *text) {
  return text ? bas_arena_strdup(memory, bas_str(text)) : NULL;
}

static const char *const *copy_names(bas_arena *memory, const char *const *names) {
  uint32_t n = 0;
  if (!names) return NULL;
  while (names[n]) n++;
  const char **copy = BAS_ARENA_ARRAY(memory, const char *, n + 1);
  for (uint32_t i = 0; i < n; i++) copy[i] = copy_text(memory, names[i]);
  return copy;
}

// Copies fields and fills in what may be left zero: count, and the size of kinds that have only one.
static spfx_field_info *copy_fields(bas_arena *memory, const spfx_field_info *fields, uint32_t count) {
  spfx_field_info *copy = BAS_ARENA_ARRAY(memory, spfx_field_info, count);
  for (uint32_t i = 0; i < count; i++) {
    copy[i] = fields[i];
    copy[i].name = copy_text(memory, fields[i].name);
    copy[i].was = copy_names(memory, fields[i].was);
    copy[i].asset = copy_text(memory, fields[i].asset);
    if (!copy[i].count) copy[i].count = 1;
    if (!copy[i].size) copy[i].size = fields[i].kind == SPFX_KIND_ENUM ? 4 : kind_size(fields[i].kind);
    if (!fields[i].value_count) {
      copy[i].values = NULL;
      continue;
    }
    spfx_value_info *values = BAS_ARENA_ARRAY(memory, spfx_value_info, fields[i].value_count);
    for (uint32_t v = 0; v < fields[i].value_count; v++) {
      values[v].name = copy_text(memory, fields[i].values[v].name);
      values[v].was = copy_names(memory, fields[i].values[v].was);
      values[v].value = fields[i].values[v].value;
    }
    copy[i].values = values;
  }
  return copy;
}

// What must hold before a table can be copied at all.
static bool check_tables(const spfx_registry *r, const char *owner, const spfx_field_info *fields,
                         uint32_t count) {
  if (count > REG_MAX_FIELDS)
    return reg_fail(r, NULL, "\"%s\" has more than %u fields.", owner, REG_MAX_FIELDS);
  if (count && !fields) return reg_fail(r, NULL, "\"%s\" has a field count but no fields.", owner);
  for (uint32_t i = 0; i < count; i++) {
    const spfx_field_info *f = &fields[i];
    if (!name_ok(f->name))
      return reg_fail(r, "Names are 1 to 255 bytes of plain text.", "Field %u of \"%s\" has no usable name.",
                      i + 1, owner);
    if (f->value_count > REG_MAX_FIELDS || (f->value_count && !f->values))
      return reg_fail(r, NULL, "The values of field \"%s\" of \"%s\" are missing or more than %u.", f->name,
                      owner, REG_MAX_FIELDS);
    for (uint32_t v = 0; v < f->value_count; v++)
      if (!name_ok(f->values[v].name))
        return reg_fail(r, "Names are 1 to 255 bytes of plain text.",
                        "Value %u of field \"%s\" of \"%s\" has no usable name.", v + 1, f->name, owner);
  }
  return true;
}

static bool check_kind(const spfx_registry *r, const char *owner, const spfx_field_info *f) {
  bool fits;
  if (f->kind == SPFX_KIND_ENUM)
    fits = f->size == 1 || f->size == 4;
  else if (f->kind == SPFX_KIND_STRING)
    fits = f->size >= 1 && f->size <= SPFX_MAX_COMPONENT_SIZE;
  else
    fits = kind_size(f->kind) && f->size == kind_size(f->kind);
  if (!fits)
    return reg_fail(r, NULL, "Field \"%s\" of \"%s\" has a size its kind can't have.", f->name, owner);
  if (f->kind == SPFX_KIND_ASSET && !f->asset)
    return reg_fail(r, NULL, "Field \"%s\" of \"%s\" doesn't say which kind of asset it holds.", f->name,
                    owner);
  if (f->kind != SPFX_KIND_ENUM) return true;
  if (!f->value_count) return reg_fail(r, NULL, "Field \"%s\" of \"%s\" has no values.", f->name, owner);
  for (uint32_t v = 0; v < f->value_count; v++) {
    if (f->size == 1 && f->values[v].value > 255)
      return reg_fail(r, NULL, "Value \"%s\" of field \"%s\" of \"%s\" doesn't fit in a byte.",
                      f->values[v].name, f->name, owner);
    for (uint32_t u = 0; u < v; u++)
      if (same_text(f->values[u].name, f->values[v].name))
        return reg_fail(r, "Give each value its own name.",
                        "Field \"%s\" of \"%s\" has two values named \"%s\".", f->name, owner,
                        f->values[v].name);
  }
  return true;
}

// Places fields one after the other as a C struct would. False if that takes more than a component may have.
static bool lay_out(spfx_field_info *fields, uint32_t count, uint32_t *size, uint32_t *align) {
  uint64_t end = 0;
  *align = 1;
  for (uint32_t i = 0; i < count; i++) {
    uint32_t a = field_align(&fields[i]);
    end = (end + a - 1) / a * a;
    fields[i].offset = (uint32_t)end;
    end += (uint64_t)fields[i].size * fields[i].count;
    if (end > SPFX_MAX_COMPONENT_SIZE) return false;
    *align = BAS_MAX(*align, a);
  }
  end = (end + *align - 1) / *align * *align;
  *size = (uint32_t)end;
  return end <= SPFX_MAX_COMPONENT_SIZE;
}

static bool check_layout(const spfx_registry *r, const char *owner, const spfx_field_info *fields,
                         uint32_t count, uint32_t size) {
  uint8_t used[SPFX_MAX_COMPONENT_SIZE] = {0};
  for (uint32_t i = 0; i < count; i++) {
    const spfx_field_info *f = &fields[i];
    uint64_t bytes = (uint64_t)f->size * f->count;
    if (f->offset % field_align(f) || f->offset + bytes > size)
      return reg_fail(r, NULL, "Field \"%s\" of \"%s\" lies outside the struct or is not aligned.", f->name,
                      owner);
    for (uint64_t b = 0; b < bytes; b++)
      if (used[f->offset + b]++)
        return reg_fail(r, NULL, "Field \"%s\" of \"%s\" overlaps another.", f->name, owner);
    for (uint32_t k = 0; k < i; k++)
      if (same_text(fields[k].name, f->name))
        return reg_fail(r, "Give each field its own name.", "\"%s\" has two fields named \"%s\".", owner,
                        f->name);
  }
  return true;
}

static bool default_ok(const spfx_field_info *f, const unsigned char *at) {
  static const unsigned char zero[SPFX_MAX_COMPONENT_SIZE] = {0};
  if (!at) at = zero;
  switch (f->kind) {
  case SPFX_KIND_BOOL: return *at <= 1;
  case SPFX_KIND_STRING: return memchr(at, 0, f->size) != NULL;
  case SPFX_KIND_ENUM: {
    uint32_t value = *at;
    if (f->size == 4) memcpy(&value, at, 4);
    for (uint32_t v = 0; v < f->value_count; v++)
      if (f->values[v].value == value) return true;
    return false;
  }
  case SPFX_KIND_F64: {
    double value;
    memcpy(&value, at, 8);
    return isfinite(value);
  }
  case SPFX_KIND_F32:
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3:
  case SPFX_KIND_COLOR:
  case SPFX_KIND_RECT:
    for (uint32_t i = 0; i < f->size; i += 4) {
      float value;
      memcpy(&value, at + i, 4);
      if (!isfinite(value)) return false;
    }
    return true;
  default: return true;
  }
}

static bool all_zero(const unsigned char *bytes, size_t size) {
  for (size_t i = 0; i < size; i++)
    if (bytes[i]) return false;
  return true;
}

static bool finish_type(const spfx_registry *r, reg_type *t, spfx_field_info *fields) {
  spfx_type_info *info = &t->info;
  for (uint32_t i = 0; i < info->field_count; i++)
    if (!check_kind(r, info->name, &fields[i])) return false;
  uint32_t size = 0, align = 1;
  if (!info->size) {
    if (!lay_out(fields, info->field_count, &size, &align))
      return reg_fail(r, "Shorten its texts or arrays, or split it into two components.",
                      "\"%s\" needs more than %u bytes.", info->name, SPFX_MAX_COMPONENT_SIZE);
    info->size = size;
    info->align = align;
  }
  if (!info->align) {
    info->align = 1;
    for (uint32_t i = 0; i < info->field_count; i++)
      info->align = BAS_MAX(info->align, field_align(&fields[i]));
  }
  if (info->size > SPFX_MAX_COMPONENT_SIZE || info->align > 16 || (info->align & (info->align - 1)) ||
      info->size % info->align)
    return reg_fail(r, NULL, "\"%s\" has a size or an alignment that a component can't have.", info->name);
  if (!check_layout(r, info->name, fields, info->field_count, info->size)) return false;
  const unsigned char *defaults = info->defaults;
  for (uint32_t i = 0; i < info->field_count; i++)
    for (uint32_t n = 0; n < fields[i].count; n++)
      if (!default_ok(&fields[i], defaults ? defaults + fields[i].offset + n * fields[i].size : NULL))
        return reg_fail(r, NULL, "Field \"%s\" of \"%s\" has a default it can't hold.", fields[i].name,
                        info->name);
  info->defaults = NULL;
  if (defaults && !all_zero(defaults, info->size))
    info->defaults = memcpy(bas_arena_alloc(&t->memory, info->size), defaults, info->size);
  return true;
}

static void free_type(reg_type *t) {
  bas_arena memory = t->memory;
  bas_arena_free(&memory);
}
static void free_event(reg_event *e) {
  bas_arena memory = e->memory;
  bas_arena_free(&memory);
}
static void free_function(reg_function *f) {
  bas_arena memory = f->memory;
  bas_arena_free(&memory);
}

static reg_type *make_type(const spfx_registry *r, const spfx_type_info *in) {
  if (!name_ok(in->name)) {
    reg_fail(r, "Names are 1 to 255 bytes of plain text.", "A component type has no usable name.");
    return NULL;
  }
  if (!check_tables(r, in->name, in->fields, in->field_count)) return NULL;
  bas_arena memory;
  bas_arena_init(&memory, r->allocator, 256);
  reg_type *t = bas_arena_alloc_zero(&memory, sizeof(reg_type));
  spfx_field_info *fields = copy_fields(&memory, in->fields, in->field_count);
  t->info = *in;
  t->info.name = copy_text(&memory, in->name);
  t->info.was = copy_names(&memory, in->was);
  t->info.fields = in->field_count ? fields : NULL;
  t->memory = memory;
  if (finish_type(r, t, fields)) return t;
  free_type(t);
  return NULL;
}

static reg_event *make_event(const spfx_registry *r, const spfx_event_info *in) {
  if (!name_ok(in->name)) {
    reg_fail(r, "Names are 1 to 255 bytes of plain text.", "An event has no usable name.");
    return NULL;
  }
  if (!check_tables(r, in->name, in->fields, in->field_count)) return NULL;
  bas_arena memory;
  bas_arena_init(&memory, r->allocator, 256);
  reg_event *e = bas_arena_alloc_zero(&memory, sizeof(reg_event));
  spfx_field_info *fields = copy_fields(&memory, in->fields, in->field_count);
  e->info = *in;
  e->info.name = copy_text(&memory, in->name);
  e->info.fields = fields;
  e->memory = memory;
  bool ok = true;
  for (uint32_t i = 0; ok && i < in->field_count; i++) ok = check_kind(r, in->name, &fields[i]);
  if (ok && (!in->id || in->id >= SPFX_MAX_TYPES || !in->field_count || fields[0].kind != SPFX_KIND_ENTITY ||
             fields[0].offset || fields[0].count != 1 || in->size > SPFX_MAX_COMPONENT_SIZE))
    ok = reg_fail(r, NULL, "The event \"%s\" needs an id, and the entity it is about as its first field.",
                  in->name);
  if (ok) ok = check_layout(r, in->name, fields, in->field_count, in->size);
  if (ok) return e;
  free_event(e);
  return NULL;
}

static reg_function *make_function(const spfx_registry *r, const spfx_function_info *in) {
  if (!name_ok(in->name) || !in->call || in->result > SPFX_KIND_ASSET || in->size > SPFX_MAX_COMPONENT_SIZE) {
    reg_fail(r, NULL, "The function \"%s\" has no name, nothing to call or an impossible result.",
             name_ok(in->name) ? in->name : "?");
    return NULL;
  }
  if (!check_tables(r, in->name, in->params, in->param_count)) return NULL;
  bas_arena memory;
  bas_arena_init(&memory, r->allocator, 256);
  reg_function *f = bas_arena_alloc_zero(&memory, sizeof(reg_function));
  spfx_field_info *params = copy_fields(&memory, in->params, in->param_count);
  f->info = *in;
  f->info.name = copy_text(&memory, in->name);
  f->info.params = in->param_count ? params : NULL;
  f->memory = memory;
  bool ok = true;
  for (uint32_t i = 0; ok && i < in->param_count; i++) ok = check_kind(r, in->name, &params[i]);
  if (ok && check_layout(r, in->name, params, in->param_count, in->size)) return f;
  free_function(f);
  return NULL;
}

static bool same_fields(const spfx_field_info *a, uint32_t a_count, const spfx_field_info *b,
                        uint32_t b_count) {
  if (a_count != b_count) return false;
  for (uint32_t i = 0; i < a_count; i++) {
    const spfx_field_info *x = &a[i], *y = &b[i];
    if (!same_text(x->name, y->name) || x->kind != y->kind || x->offset != y->offset || x->size != y->size ||
        x->count != y->count || x->value_count != y->value_count || !same_text(x->asset, y->asset))
      return false;
    for (uint32_t v = 0; v < x->value_count; v++)
      if (!same_text(x->values[v].name, y->values[v].name) || x->values[v].value != y->values[v].value)
        return false;
  }
  return true;
}
static bool same_layout(const spfx_type_info *a, const spfx_type_info *b) {
  return a->size == b->size && same_fields(a->fields, a->field_count, b->fields, b->field_count);
}
static bool same_event(const spfx_event_info *a, const spfx_event_info *b) {
  return a->id == b->id && a->size == b->size && same_text(a->name, b->name) &&
         same_fields(a->fields, a->field_count, b->fields, b->field_count);
}

// ---- Names ----

static uint64_t name_key(const char *name) {
  uint64_t hash = bas_hash_str(bas_str(name));
  return hash ? hash : 1;
}

static void names_insert(spfx_registry *r, reg_type *t) {
  uint64_t key = name_key(t->info.name), first = 0;
  bas_map_get(&r->names, key, &first);
  t->next = (spfx_type)first;
  bas_map_set(&r->names, key, t->info.id);
}

static void names_rebuild(spfx_registry *r) {
  bas_map_clear(&r->names);
  for (uint32_t i = 1; i < SPFX_MAX_TYPES; i++)
    if (r->types[i]) names_insert(r, r->types[i]);
}

spfx_type spfx_registry_find(const spfx_registry *r, const char *name) {
  uint64_t id = 0;
  if (!name || !bas_map_get(&r->names, name_key(name), &id)) return 0;
  while (id && strcmp(r->types[id]->info.name, name) != 0) id = r->types[id]->next;
  return (spfx_type)id;
}

// ---- Adding a schema: check everything, then change everything ----

typedef struct reg_batch {
  bas_arena arena;
  reg_type **types;
  spfx_type *old; // The registered type each one replaces, or 0.
  uint32_t type_count;
  reg_event **events;
  uint32_t event_count;
  reg_function **functions;
  uint32_t function_count;
  uint8_t *matched, *claimed; // By type id: replaced by this batch; wanted by this batch.
  spfx_type *remap;           // The new id of every registered type.
  bool moves, changes;        // Ids move. A layout, name or id of something registered changes.
} reg_batch;

static bool batch_make(const spfx_registry *r, const spfx_schema *s, reg_batch *b) {
  if (s->type_count > SPFX_MAX_TYPES || s->event_count > SPFX_MAX_TYPES || s->function_count > SPFX_MAX_TYPES)
    return reg_fail(r, NULL, "A schema has more than %u types, events or functions.", SPFX_MAX_TYPES);
  b->types = BAS_ARENA_ARRAY(&b->arena, reg_type *, s->type_count);
  b->old = BAS_ARENA_ARRAY(&b->arena, spfx_type, s->type_count);
  b->events = BAS_ARENA_ARRAY(&b->arena, reg_event *, s->event_count);
  b->functions = BAS_ARENA_ARRAY(&b->arena, reg_function *, s->function_count);
  b->matched = BAS_ARENA_ARRAY(&b->arena, uint8_t, SPFX_MAX_TYPES);
  b->claimed = BAS_ARENA_ARRAY(&b->arena, uint8_t, SPFX_MAX_TYPES);
  b->remap = BAS_ARENA_ARRAY(&b->arena, spfx_type, SPFX_MAX_TYPES);
  for (uint32_t i = 0; i < SPFX_MAX_TYPES; i++) b->remap[i] = (spfx_type)i;
  for (; b->type_count < s->type_count; b->type_count++)
    if (!(b->types[b->type_count] = make_type(r, &s->types[b->type_count]))) return false;
  for (; b->event_count < s->event_count; b->event_count++)
    if (!(b->events[b->event_count] = make_event(r, &s->events[b->event_count]))) return false;
  for (; b->function_count < s->function_count; b->function_count++)
    if (!(b->functions[b->function_count] = make_function(r, &s->functions[b->function_count]))) return false;
  for (uint32_t i = 0; i < b->type_count; i++)
    for (uint32_t k = 0; k < i; k++)
      if (same_text(b->types[i]->info.name, b->types[k]->info.name))
        return reg_fail(r, NULL, "A schema has two types named \"%s\".", b->types[i]->info.name);
  for (uint32_t i = 0; i < b->event_count; i++)
    for (uint32_t k = 0; k < i; k++)
      if (same_text(b->events[i]->info.name, b->events[k]->info.name) ||
          b->events[i]->info.id == b->events[k]->info.id)
        return reg_fail(r, NULL, "The events \"%s\" and \"%s\" share a name or an id.",
                        b->events[k]->info.name, b->events[i]->info.name);
  return true;
}

// Finds what each type replaces: the one of the same name or, failing that, of an earlier name.
static void batch_match(const spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->type_count; i++) {
    b->old[i] = spfx_registry_find(r, b->types[i]->info.name);
    b->matched[b->old[i]] = 1;
  }
  for (uint32_t i = 0; i < b->type_count; i++) {
    const char *const *was = b->types[i]->info.was;
    for (; !b->old[i] && was && *was; was++) {
      spfx_type found = spfx_registry_find(r, *was);
      if (!found || found < REG_FIRST_PROJECT || b->matched[found]) continue;
      b->old[i] = found;
      b->matched[found] = 1;
    }
  }
}

static spfx_type free_runtime_id(const spfx_registry *r, const uint8_t *claimed) {
  for (uint32_t id = REG_FIRST_RUNTIME; id < SPFX_MAX_TYPES; id++)
    if (!r->types[id] && !(claimed && claimed[id])) return (spfx_type)id;
  return 0;
}

static bool check_id(const spfx_registry *r, const reg_batch *b, uint32_t i) {
  const spfx_type_info *info = &b->types[i]->info, *old = wld_type_info(r, b->old[i]);
  uint32_t id = info->id;
  if (!r->engine_ready)
    return (id && id < REG_FIRST_PROJECT) ||
           reg_fail(r, NULL, "The engine type \"%s\" needs an id.", info->name);
  if ((id && id < REG_FIRST_PROJECT) || (old && old->id < REG_FIRST_PROJECT)) {
    if (old && (!id || id == old->id) && same_text(old->name, info->name) && same_layout(old, info))
      return true;
    return reg_fail(r, "Choose another name.",
                    "\"%s\" can't be registered: its name or id belongs to the engine.", info->name);
  }
  if (id >= SPFX_MAX_TYPES || (id >= REG_FIRST_RUNTIME && !(old && old->id == id)))
    return reg_fail(r, "Leave the id zero.", "\"%s\" asks for an id that only the registry gives out.",
                    info->name);
  return true;
}

// Settles every id. Project ids follow the order of names, so between two builds of a module they move.
static bool batch_place(const spfx_registry *r, reg_batch *b) {
  const char *full = "\"%s\" can't be registered: there are already %u types.";
  batch_match(r, b);
  for (uint32_t i = 0; i < b->type_count; i++) {
    if (!check_id(r, b, i)) return false;
    spfx_type id = b->types[i]->info.id;
    if (id && b->claimed[id]) return reg_fail(r, NULL, "Two types of a schema have the id %u.", id);
    b->claimed[id] = 1;
  }
  for (uint32_t i = 0; i < b->type_count; i++) {
    spfx_type_info *info = &b->types[i]->info;
    if (!info->id) {
      info->id = b->old[i] && !b->claimed[b->old[i]] ? b->old[i] : free_runtime_id(r, b->claimed);
      if (!info->id) return reg_fail(r, "Use fewer tags.", full, info->name, SPFX_MAX_TYPES);
      b->claimed[info->id] = 1;
    }
    const spfx_type_info *old = wld_type_info(r, b->old[i]);
    if (!old) continue;
    b->remap[old->id] = info->id;
    b->moves |= old->id != info->id;
    b->changes |= old->id != info->id || !same_text(old->name, info->name) || !same_layout(old, info);
  }
  // A type that left the project may still hold an id the new build uses. It keeps its data under another.
  for (uint32_t id = REG_FIRST_PROJECT; id < SPFX_MAX_TYPES; id++) {
    if (!b->claimed[id] || !r->types[id] || b->matched[id]) continue;
    b->remap[id] = free_runtime_id(r, b->claimed);
    if (!b->remap[id]) return reg_fail(r, "Use fewer tags.", full, r->types[id]->info.name, SPFX_MAX_TYPES);
    b->claimed[b->remap[id]] = 2; // Not wanted by a type of the batch, but no longer free.
    b->moves = b->changes = true;
  }
  return true;
}

static bool batch_check_events(const spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->event_count; i++) {
    const spfx_event_info *info = &b->events[i]->info;
    for (int k = 0; k < r->events.count; k++) {
      const reg_event *old = r->events.items[k];
      if (!old || (old->info.id != info->id && !same_text(old->info.name, info->name))) continue;
      if (same_event(&old->info, info)) continue;
      if (r->engine_ready && old->info.id < REG_FIRST_PROJECT)
        return reg_fail(r, "Choose another name.",
                        "The event \"%s\" can't be registered: its name or id belongs to the engine.",
                        info->name);
      b->changes = true;
    }
  }
  return true;
}

static void convert_worlds(spfx_registry *r, const spfx_type_info *from, const spfx_type_info *to) {
  if (same_layout(from, to)) return;
  wld_plan *plan = wld_plan_make(r->allocator, from, to);
  if (from->size != to->size || !wld_plan_is_copy(plan))
    for (spfx_world *w = r->worlds; w; w = w->next_in_registry)
      if (w->pools[from->id]) wld_pool_convert(w, from->id, plan, to);
  wld_plan_free(plan);
}

static void commit_types(spfx_registry *r, reg_batch *b) {
  bool replaces = false;
  for (uint32_t i = 0; i < b->type_count; i++) {
    if (!b->old[i]) continue;
    replaces = true;
    convert_worlds(r, &r->types[b->old[i]]->info, &b->types[i]->info);
  }
  if (b->moves)
    for (spfx_world *w = r->worlds; w; w = w->next_in_registry) wld_pools_rekey(w, b->remap);
  for (uint32_t i = 0; i < b->type_count; i++) {
    if (!b->old[i]) continue;
    free_type(r->types[b->old[i]]);
    r->types[b->old[i]] = NULL;
  }
  // Only types that were pushed aside are left at a remapped id. Their new ids are free ones.
  for (uint32_t id = REG_FIRST_PROJECT; b->moves && id < SPFX_MAX_TYPES; id++) {
    reg_type *t = r->types[id];
    if (!t || b->remap[id] == id || t->info.id != id) continue;
    r->types[id] = NULL;
    t->info.id = b->remap[id];
    r->types[t->info.id] = t;
  }
  for (uint32_t i = 0; i < b->type_count; i++) {
    r->types[b->types[i]->info.id] = b->types[i];
    if (!replaces && !b->moves) names_insert(r, b->types[i]);
  }
  if (replaces || b->moves) names_rebuild(r);
}

static void drop_events(spfx_registry *r, spfx_event_type type) {
  for (spfx_world *w = r->worlds; w; w = w->next_in_registry) wld_events_drop(w, type);
}

static void commit_events(spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->event_count; i++) {
    reg_event *made = b->events[i];
    for (int k = 0; k < r->events.count; k++) {
      reg_event *old = r->events.items[k];
      if (!old || (old->info.id != made->info.id && !same_text(old->info.name, made->info.name))) continue;
      if (!same_event(&old->info, &made->info)) drop_events(r, old->info.id);
      free_event(old);
      r->events.items[k] = NULL;
    }
  }
  for (uint32_t i = 0; i < b->event_count; i++) {
    while (r->events.count <= b->events[i]->info.id) BAS_PUSH(r->allocator, &r->events, NULL);
    r->events.items[b->events[i]->info.id] = b->events[i];
  }
}

static void commit_functions(spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->function_count; i++) {
    int k = 0;
    while (k < r->functions.count && !same_text(r->functions.items[k]->info.name, b->functions[i]->info.name))
      k++;
    if (k == r->functions.count) {
      BAS_PUSH(r->allocator, &r->functions, b->functions[i]);
    } else {
      free_function(r->functions.items[k]);
      r->functions.items[k] = b->functions[i];
    }
  }
}

bool spfx_registry_add(spfx_registry *r, const spfx_schema *schema) {
  reg_batch b = {0};
  bas_arena_init(&b.arena, r->allocator, 0);
  bool ok = batch_make(r, schema, &b) && batch_place(r, &b) && batch_check_events(r, &b);
  if (ok && b.changes)
    for (const spfx_world *w = r->worlds; ok && w; w = w->next_in_registry)
      if (w->phase != WLD_IDLE)
        ok = reg_fail(r, "Register it between ticks and frames.",
                      "\"%s\" can't change while a world is inside a tick or a frame.",
                      b.type_count ? b.types[0]->info.name : b.events[0]->info.name);
  if (ok) {
    commit_types(r, &b);
    commit_events(r, &b);
    commit_functions(r, &b);
    r->epoch += b.changes;
  } else {
    for (uint32_t i = 0; i < b.type_count; i++) free_type(b.types[i]);
    for (uint32_t i = 0; i < b.event_count; i++) free_event(b.events[i]);
    for (uint32_t i = 0; i < b.function_count; i++) free_function(b.functions[i]);
  }
  bas_arena_free(&b.arena);
  return ok;
}

spfx_type spfx_registry_declare(spfx_registry *r, const spfx_type_info *info) {
  if (!spfx_registry_add(r, &(spfx_schema){.types = info, .type_count = 1})) return 0;
  return spfx_registry_find(r, info->name);
}

// ---- Reading ----

const spfx_type_info *wld_type_info(const spfx_registry *r, spfx_type type) {
  return type < SPFX_MAX_TYPES && r->types[type] ? &r->types[type]->info : NULL;
}
const spfx_type_info *spfx_registry_type(const spfx_registry *r, spfx_type type) {
  return wld_type_info(r, type);
}
spfx_type spfx_registry_next(const spfx_registry *r, spfx_type after) {
  for (uint32_t id = after + 1u; id < SPFX_MAX_TYPES; id++)
    if (r->types[id]) return (spfx_type)id;
  return 0;
}
const spfx_event_info *spfx_registry_event(const spfx_registry *r, spfx_event_type type) {
  return type < r->events.count && r->events.items[type] ? &r->events.items[type]->info : NULL;
}
const spfx_function_info *spfx_registry_function(const spfx_registry *r, uint32_t index) {
  return index < (uint32_t)r->functions.count ? &r->functions.items[index]->info : NULL;
}
uint32_t wld_registry_layout_epoch(const spfx_registry *r) {
  return r->epoch;
}
spfx_allocator wld_registry_allocator(const spfx_registry *r) {
  return r->allocator;
}

spfx_type spfx_type_named(const spfx_world *w, const char *name) {
  return spfx_registry_find(w->registry, name);
}

spfx_type spfx_tag(spfx_world *w, const char *name) {
  spfx_type type = spfx_registry_find(w->registry, name);
  if (type) {
    if (!wld_type_info(w->registry, type)->size) return type;
    wld_report(w, "world.not-a-tag", (spfx_entity){0}, NULL, 0, "Choose another name for the tag.",
               "\"%s\" can't be a tag: a component with data has that name.", name);
  } else if (!name_ok(name)) {
    wld_report(w, "world.bad-name", (spfx_entity){0}, NULL, 0, "Names are 1 to 255 bytes of plain text.",
               "%s asked for a tag without a usable name.", wld_site_text(w, NULL, 0).text);
  } else if (!free_runtime_id(w->registry, NULL)) {
    wld_report(w, "world.too-many-types", (spfx_entity){0}, NULL, 0,
               "Tags are for groups. Use a component field for text and numbers.",
               "The tag \"%s\" can't be made: there are already %u types.", name, SPFX_MAX_TYPES);
  } else {
    return spfx_registry_declare(w->registry, &(spfx_type_info){.name = name});
  }
  return 0;
}

// ---- Life ----

spfx_registry *spfx_registry_create(spfx_allocator allocator, spfx_diag_sink diag) {
  allocator = bas_allocator_or_default(allocator);
  spfx_registry *r = BAS_NEW(allocator, spfx_registry);
  r->allocator = allocator;
  r->diag = diag;
  r->epoch = 1;
  bas_map_init(&r->names, allocator);
  for (uint32_t i = 0; i < wld_engine_schema_count; i++) {
    bool ok = spfx_registry_add(r, wld_engine_schemas[i]);
    BAS_ASSERT(ok, "One of the engine's own schemas is broken.");
    (void)ok;
  }
  r->engine_ready = true;
  return r;
}

void spfx_registry_destroy(spfx_registry *r) {
  if (!r) return;
  BAS_ASSERT(!r->worlds, "Destroy the worlds that use a registry before the registry.");
  for (uint32_t i = 0; i < SPFX_MAX_TYPES; i++)
    if (r->types[i]) free_type(r->types[i]);
  for (int i = 0; i < r->events.count; i++)
    if (r->events.items[i]) free_event(r->events.items[i]);
  for (int i = 0; i < r->functions.count; i++) free_function(r->functions.items[i]);
  BAS_ARRAY_FREE(r->allocator, &r->events);
  BAS_ARRAY_FREE(r->allocator, &r->functions);
  bas_map_free(&r->names);
  BAS_DELETE(r->allocator, r);
}

static bool serial_taken(const spfx_registry *r, uint8_t serial) {
  for (const spfx_world *w = r->worlds; w; w = w->next_in_registry)
    if (w->serial == serial) return true;
  return false;
}

void wld_registry_attach(spfx_registry *r, spfx_world *w) {
  // With more than 255 worlds at once, serials repeat.
  for (int tries = 0; tries < 255; tries++) {
    r->last_serial = r->last_serial == 255 ? 1 : (uint8_t)(r->last_serial + 1);
    if (!serial_taken(r, r->last_serial)) break;
  }
  w->serial = r->last_serial;
  w->registry = r;
  w->next_in_registry = r->worlds;
  r->worlds = w;
}

void wld_registry_detach(spfx_registry *r, spfx_world *w) {
  spfx_world **at = &r->worlds;
  while (*at != w) at = &(*at)->next_in_registry;
  *at = w->next_in_registry;
}
