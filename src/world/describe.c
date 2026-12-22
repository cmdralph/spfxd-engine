// Descriptions of types, events and functions: checking them, keeping a copy and telling two apart.
#include "world/wld_registry.h"

#include <math.h>
#include <stdio.h>

#define REG_MAX_FIELDS 256u // Also the most values of an enum and parameters of a function.
#define REG_MAX_NAME   255u

bool reg_fail(spfx_diag_sink diag, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  bas_report(diag, (spfx_diag){.severity = SPFX_ERROR, .code = "world.bad-type", .hint = hint}, "%s",
             message);
  return false;
}

// ---- Checking and copying descriptions ----

bool reg_name_ok(const char *name) {
  spfx_str text = bas_str(name);
  if (!text.len || text.len > REG_MAX_NAME || !bas_utf8_valid(text)) return false;
  for (size_t i = 0; i < text.len; i++)
    if ((unsigned char)text.ptr[i] < 0x20 || text.ptr[i] == 0x7f) return false;
  return true;
}

bool reg_same_text(const char *a, const char *b) {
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
static bool check_tables(spfx_diag_sink diag, const char *owner, const spfx_field_info *fields,
                         uint32_t count) {
  if (count > REG_MAX_FIELDS)
    return reg_fail(diag, NULL, "\"%s\" has more than %u fields.", owner, REG_MAX_FIELDS);
  if (count && !fields) return reg_fail(diag, NULL, "\"%s\" has a field count but no fields.", owner);
  for (uint32_t i = 0; i < count; i++) {
    const spfx_field_info *f = &fields[i];
    if (!reg_name_ok(f->name))
      return reg_fail(diag, "Names are 1 to 255 bytes of plain text.",
                      "Field %u of \"%s\" has no usable name.", i + 1, owner);
    if (f->value_count > REG_MAX_FIELDS || (f->value_count && !f->values))
      return reg_fail(diag, NULL, "The values of field \"%s\" of \"%s\" are missing or more than %u.",
                      f->name, owner, REG_MAX_FIELDS);
    for (uint32_t v = 0; v < f->value_count; v++)
      if (!reg_name_ok(f->values[v].name))
        return reg_fail(diag, "Names are 1 to 255 bytes of plain text.",
                        "Value %u of field \"%s\" of \"%s\" has no usable name.", v + 1, f->name, owner);
  }
  return true;
}

static bool check_kind(spfx_diag_sink diag, const char *owner, const spfx_field_info *f) {
  bool fits;
  if (f->kind == SPFX_KIND_ENUM)
    fits = f->size == 1 || f->size == 4;
  else if (f->kind == SPFX_KIND_STRING)
    fits = f->size >= 1 && f->size <= SPFX_MAX_COMPONENT_SIZE;
  else
    fits = kind_size(f->kind) && f->size == kind_size(f->kind);
  if (!fits)
    return reg_fail(diag, NULL, "Field \"%s\" of \"%s\" has a size its kind can't have.", f->name, owner);
  if (f->kind == SPFX_KIND_ASSET && !f->asset)
    return reg_fail(diag, NULL, "Field \"%s\" of \"%s\" doesn't say which kind of asset it holds.", f->name,
                    owner);
  if (f->kind != SPFX_KIND_ENUM) return true;
  if (!f->value_count) return reg_fail(diag, NULL, "Field \"%s\" of \"%s\" has no values.", f->name, owner);
  for (uint32_t v = 0; v < f->value_count; v++) {
    if (f->size == 1 && f->values[v].value > 255)
      return reg_fail(diag, NULL, "Value \"%s\" of field \"%s\" of \"%s\" doesn't fit in a byte.",
                      f->values[v].name, f->name, owner);
    for (uint32_t u = 0; u < v; u++)
      if (reg_same_text(f->values[u].name, f->values[v].name))
        return reg_fail(diag, "Give each value its own name.",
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

static bool check_layout(spfx_diag_sink diag, const char *owner, const spfx_field_info *fields,
                         uint32_t count, uint32_t size) {
  uint8_t used[SPFX_MAX_COMPONENT_SIZE] = {0};
  for (uint32_t i = 0; i < count; i++) {
    const spfx_field_info *f = &fields[i];
    uint64_t bytes = (uint64_t)f->size * f->count;
    if (f->offset % field_align(f) || f->offset + bytes > size)
      return reg_fail(diag, NULL, "Field \"%s\" of \"%s\" lies outside the struct or is not aligned.",
                      f->name, owner);
    for (uint64_t b = 0; b < bytes; b++)
      if (used[f->offset + b]++)
        return reg_fail(diag, NULL, "Field \"%s\" of \"%s\" overlaps another.", f->name, owner);
    for (uint32_t k = 0; k < i; k++)
      if (reg_same_text(fields[k].name, f->name))
        return reg_fail(diag, "Give each field its own name.", "\"%s\" has two fields named \"%s\".", owner,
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

static bool finish_type(spfx_diag_sink diag, reg_type *t, spfx_field_info *fields) {
  spfx_type_info *info = &t->info;
  for (uint32_t i = 0; i < info->field_count; i++)
    if (!check_kind(diag, info->name, &fields[i])) return false;
  uint32_t size = 0, align = 1;
  if (!info->size) {
    if (!lay_out(fields, info->field_count, &size, &align))
      return reg_fail(diag, "Shorten its texts or arrays, or split it into two components.",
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
    return reg_fail(diag, NULL, "\"%s\" has a size or an alignment that a component can't have.", info->name);
  if (!check_layout(diag, info->name, fields, info->field_count, info->size)) return false;
  const unsigned char *defaults = info->defaults;
  for (uint32_t i = 0; i < info->field_count; i++)
    for (uint32_t n = 0; n < fields[i].count; n++)
      if (!default_ok(&fields[i], defaults ? defaults + fields[i].offset + n * fields[i].size : NULL))
        return reg_fail(diag, NULL, "Field \"%s\" of \"%s\" has a default it can't hold.", fields[i].name,
                        info->name);
  info->defaults = NULL;
  if (defaults && !all_zero(defaults, info->size))
    info->defaults = memcpy(bas_arena_alloc(&t->memory, info->size), defaults, info->size);
  return true;
}

void reg_free_type(reg_type *t) {
  bas_arena memory = t->memory;
  bas_arena_free(&memory);
}
void reg_free_event(reg_event *e) {
  bas_arena memory = e->memory;
  bas_arena_free(&memory);
}
void reg_free_function(reg_function *f) {
  bas_arena memory = f->memory;
  bas_arena_free(&memory);
}

reg_type *reg_make_type(spfx_allocator a, spfx_diag_sink diag, const spfx_type_info *in) {
  if (!reg_name_ok(in->name)) {
    reg_fail(diag, "Names are 1 to 255 bytes of plain text.", "A component type has no usable name.");
    return NULL;
  }
  if (!check_tables(diag, in->name, in->fields, in->field_count)) return NULL;
  bas_arena memory;
  bas_arena_init(&memory, a, 256);
  reg_type *t = bas_arena_alloc_zero(&memory, sizeof(reg_type));
  spfx_field_info *fields = copy_fields(&memory, in->fields, in->field_count);
  t->info = *in;
  t->info.name = copy_text(&memory, in->name);
  t->info.was = copy_names(&memory, in->was);
  t->info.fields = in->field_count ? fields : NULL;
  t->memory = memory;
  if (finish_type(diag, t, fields)) return t;
  reg_free_type(t);
  return NULL;
}

reg_event *reg_make_event(spfx_allocator a, spfx_diag_sink diag, const spfx_event_info *in) {
  if (!reg_name_ok(in->name)) {
    reg_fail(diag, "Names are 1 to 255 bytes of plain text.", "An event has no usable name.");
    return NULL;
  }
  if (!check_tables(diag, in->name, in->fields, in->field_count)) return NULL;
  bas_arena memory;
  bas_arena_init(&memory, a, 256);
  reg_event *e = bas_arena_alloc_zero(&memory, sizeof(reg_event));
  spfx_field_info *fields = copy_fields(&memory, in->fields, in->field_count);
  e->info = *in;
  e->info.name = copy_text(&memory, in->name);
  e->info.fields = fields;
  e->memory = memory;
  bool ok = true;
  for (uint32_t i = 0; ok && i < in->field_count; i++) ok = check_kind(diag, in->name, &fields[i]);
  if (ok && (!in->id || in->id >= SPFX_MAX_TYPES || !in->field_count || fields[0].kind != SPFX_KIND_ENTITY ||
             fields[0].offset || fields[0].count != 1 || in->size > SPFX_MAX_COMPONENT_SIZE))
    ok = reg_fail(diag, NULL, "The event \"%s\" needs an id, and the entity it is about as its first field.",
                  in->name);
  if (ok) ok = check_layout(diag, in->name, fields, in->field_count, in->size);
  if (ok) return e;
  reg_free_event(e);
  return NULL;
}

reg_function *reg_make_function(spfx_allocator a, spfx_diag_sink diag, const spfx_function_info *in) {
  if (!reg_name_ok(in->name) || !in->call || in->result > SPFX_KIND_ASSET ||
      in->size > SPFX_MAX_COMPONENT_SIZE) {
    reg_fail(diag, NULL, "The function \"%s\" has no name, nothing to call or an impossible result.",
             reg_name_ok(in->name) ? in->name : "?");
    return NULL;
  }
  if (!check_tables(diag, in->name, in->params, in->param_count)) return NULL;
  bas_arena memory;
  bas_arena_init(&memory, a, 256);
  reg_function *f = bas_arena_alloc_zero(&memory, sizeof(reg_function));
  spfx_field_info *params = copy_fields(&memory, in->params, in->param_count);
  f->info = *in;
  f->info.name = copy_text(&memory, in->name);
  f->info.params = in->param_count ? params : NULL;
  f->memory = memory;
  bool ok = true;
  for (uint32_t i = 0; ok && i < in->param_count; i++) ok = check_kind(diag, in->name, &params[i]);
  if (ok && check_layout(diag, in->name, params, in->param_count, in->size)) return f;
  reg_free_function(f);
  return NULL;
}

static bool same_fields(const spfx_field_info *a, uint32_t a_count, const spfx_field_info *b,
                        uint32_t b_count) {
  if (a_count != b_count) return false;
  for (uint32_t i = 0; i < a_count; i++) {
    const spfx_field_info *x = &a[i], *y = &b[i];
    if (!reg_same_text(x->name, y->name) || x->kind != y->kind || x->offset != y->offset ||
        x->size != y->size || x->count != y->count || x->value_count != y->value_count ||
        !reg_same_text(x->asset, y->asset))
      return false;
    for (uint32_t v = 0; v < x->value_count; v++)
      if (!reg_same_text(x->values[v].name, y->values[v].name) || x->values[v].value != y->values[v].value)
        return false;
  }
  return true;
}
bool reg_same_layout(const spfx_type_info *a, const spfx_type_info *b) {
  return a->size == b->size && same_fields(a->fields, a->field_count, b->fields, b->field_count);
}
bool reg_same_payload(const spfx_event_info *a, const spfx_event_info *b) {
  return a->size == b->size && reg_same_text(a->name, b->name) &&
         same_fields(a->fields, a->field_count, b->fields, b->field_count);
}

static bool same_names(const char *const *a, const char *const *b) {
  for (; a && *a && b && *b; a++, b++)
    if (!reg_same_text(*a, *b)) return false;
  return !(a && *a) && !(b && *b);
}

bool reg_same_binding(const spfx_type_info *a, const spfx_type_info *b) {
  static const unsigned char zero[SPFX_MAX_COMPONENT_SIZE] = {0};
  const unsigned char *x = a->defaults ? a->defaults : zero, *y = b->defaults ? b->defaults : zero;
  if (!same_names(a->was, b->was)) return false;
  for (uint32_t i = 0; i < a->field_count; i++) {
    const spfx_field_info *f = &a->fields[i], *g = &b->fields[i];
    // Field by field, because what lies between them means nothing.
    if (!same_names(f->was, g->was) ||
        (f->flags & SPFX_FIELD_TRANSIENT) != (g->flags & SPFX_FIELD_TRANSIENT) ||
        memcmp(x + f->offset, y + f->offset, (size_t)f->size * f->count) != 0)
      return false;
    for (uint32_t v = 0; v < f->value_count; v++)
      if (!same_names(f->values[v].was, g->values[v].was)) return false;
  }
  return true;
}

bool reg_same_function(const spfx_function_info *a, const spfx_function_info *b) {
  return a->call == b->call && a->result == b->result && a->size == b->size &&
         same_fields(a->params, a->param_count, b->params, b->param_count);
}
