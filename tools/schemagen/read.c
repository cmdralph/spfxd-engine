// Turns schema files into the generator's model, and moves files in and out.
#include "schemagen/schemagen.h"

#include <stdio.h>
#include <stdlib.h>
#include <tomlc17.h>

// ---- Diagnostics ----

void gen_error(gen_context *g, const char *code, const char *path, gen_pos pos, const char *hint,
               const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = code,
                    .hint = hint,
                    .path = path,
                    .line = pos.line,
                    .column = pos.column};
  bas_report(g->diag, diag, "%s", message);
  g->errors++;
}

// Edits needed to turn a into b, for short words.
static int distance(const char *a, const char *b) {
  int row[64];
  size_t n = strlen(a), m = strlen(b);
  if (n >= 64 || m >= 64) return 64;
  for (size_t j = 0; j <= m; j++) row[j] = (int)j;
  for (size_t i = 1; i <= n; i++) {
    int diagonal = row[0];
    row[0] = (int)i;
    for (size_t j = 1; j <= m; j++) {
      int above = row[j];
      int change = diagonal + (a[i - 1] != b[j - 1]);
      row[j] = BAS_MIN(change, BAS_MIN(above, row[j - 1]) + 1);
      diagonal = above;
    }
  }
  return row[m];
}

const char *gen_suggest(gen_context *g, const char *word, const char *const *choices) {
  const char *best = NULL;
  int least = 3;
  for (; *choices; choices++) {
    int d = distance(word, *choices);
    if (d < least && d < (int)strlen(*choices)) least = d, best = *choices;
  }
  return best ? gen_printf(g->arena, "Did you mean '%s'?", best) : NULL;
}

// ---- Reading values ----

typedef struct reader {
  gen_context *g;
  gen_schema *s;
} reader;

static gen_pos pos_of(toml_datum_t d) {
  return (gen_pos){d.lineno, d.colno};
}

static bool is_word(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

// The parser places values, not keys, so look for the key on the value's line: before an inline value, or
// inside a [table.header].
static gen_pos key_pos(const reader *r, toml_datum_t value, const char *key) {
  gen_pos pos = pos_of(value);
  size_t length = strlen(key), start = 0;
  for (int line = 1; line < value.lineno && start < r->s->size; start++) line += r->s->text[start] == '\n';
  const char *line = r->s->text + start;
  size_t end = 0;
  while (start + end < r->s->size && line[end] != '\n') end++;
  int before = 0, after = 0;
  for (size_t i = 0; length && i + length <= end; i++) {
    if (memcmp(line + i, key, length) != 0 || (i > 0 && is_word(line[i - 1])) ||
        (i + length < end && is_word(line[i + length])))
      continue;
    if ((int)i + 1 < value.colno)
      before = (int)i + 1;
    else if (!after)
      after = (int)i + 1;
  }
  if (before || after) pos.column = before ? before : after;
  return pos;
}

static void error_at(reader *r, const char *code, gen_pos pos, const char *hint, const char *format, ...)
    SPFX_PRINTF(5, 6);
static void error_at(reader *r, const char *code, gen_pos pos, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  gen_error(r->g, code, r->s->path, pos, hint, "%s", message);
}

static bool expect_table(reader *r, toml_datum_t d, const char *what) {
  if (d.type == TOML_TABLE) return true;
  error_at(r, "schema.type", pos_of(d), NULL, "%s must be a table.", what);
  return false;
}

// Reports every key of a table that isn't in the NULL-terminated list.
static void check_keys(reader *r, toml_datum_t table, const char *const *known, const char *what) {
  for (int i = 0; i < table.u.tab.size; i++) {
    const char *key = table.u.tab.key[i];
    bool found = false;
    for (const char *const *k = known; *k; k++) found |= strcmp(*k, key) == 0;
    if (!found)
      error_at(r, "schema.unknown-key", key_pos(r, table.u.tab.value[i], key), gen_suggest(r->g, key, known),
               "%s has no key '%s'.", what, key);
  }
}

static const char *copy_string(reader *r, toml_datum_t d, const char *what) {
  if (d.type != TOML_STRING) {
    error_at(r, "schema.type", pos_of(d), NULL, "%s must be text in quotes.", what);
    return NULL;
  }
  size_t length = (size_t)d.u.str.len;
  if (strlen(d.u.str.ptr) != length) {
    error_at(r, "schema.text", pos_of(d), NULL, "%s contains a NUL character.", what);
    return NULL;
  }
  if (length > GEN_MAX_TEXT) {
    error_at(r, "schema.text", pos_of(d), "Shorten it.", "%s is longer than %u bytes.", what, GEN_MAX_TEXT);
    return NULL;
  }
  return bas_arena_strdup(r->g->arena, (spfx_str){d.u.str.ptr, length});
}

static const char *get_string(reader *r, toml_datum_t table, const char *key) {
  toml_datum_t d = toml_get(table, key);
  return d.type == TOML_UNKNOWN ? NULL : copy_string(r, d, key);
}

static bool get_bool(reader *r, toml_datum_t table, const char *key, bool fallback) {
  toml_datum_t d = toml_get(table, key);
  if (d.type == TOML_UNKNOWN) return fallback;
  if (d.type != TOML_BOOLEAN) {
    error_at(r, "schema.type", pos_of(d), NULL, "%s must be true or false.", key);
    return fallback;
  }
  return d.u.boolean;
}

static bool get_int(reader *r, toml_datum_t table, const char *key, int64_t *out) {
  toml_datum_t d = toml_get(table, key);
  if (d.type == TOML_UNKNOWN) return false;
  if (d.type != TOML_INT64) {
    error_at(r, "schema.type", pos_of(d), NULL, "%s must be a whole number.", key);
    return false;
  }
  *out = d.u.int64;
  return true;
}

// A whole number between lowest and highest, or zero when absent or wrong.
static int get_size(reader *r, toml_datum_t table, const char *key, int lowest, int highest) {
  int64_t value = 0;
  if (!get_int(r, table, key, &value)) return 0;
  if (value < lowest || value > highest) {
    error_at(r, "schema.range", pos_of(toml_get(table, key)), NULL, "%s must be from %d to %d.", key, lowest,
             highest);
    return 0;
  }
  return (int)value;
}

static bool get_number(toml_datum_t d, double *out) {
  if (d.type == TOML_INT64)
    *out = (double)d.u.int64;
  else if (d.type == TOML_FP64)
    *out = d.u.fp64;
  else
    return false;
  return true;
}

static gen_names get_was(reader *r, toml_datum_t table) {
  gen_names was = {0};
  toml_datum_t d = toml_get(table, "was");
  if (d.type == TOML_UNKNOWN) return was;
  was.pos = pos_of(d);
  if (d.type != TOML_ARRAY) {
    error_at(r, "schema.type", was.pos, "Write was = [\"old_name\"].", "was must be a list of names.");
    return was;
  }
  was.items = BAS_ARENA_ARRAY(r->g->arena, const char *, d.u.arr.size);
  for (int i = 0; i < d.u.arr.size; i++) {
    const char *name = copy_string(r, d.u.arr.elem[i], "An old name");
    if (name) was.items[was.count++] = name;
  }
  return was;
}

// ---- Fields ----

typedef enum field_of { OF_COMPONENT, OF_EVENT, OF_PARAM } field_of;

static const struct {
  const char *name;
  gen_kind kind;
} types[] = {{"bool", GEN_BOOL},
             {"i32", GEN_I32},
             {"u32", GEN_U32},
             {"f32", GEN_F32},
             {"f64", GEN_F64},
             {"vec2", GEN_VEC2},
             {"vec3", GEN_VEC3},
             {"color", GEN_COLOR},
             {"rect", GEN_RECT},
             {"string", GEN_STRING},
             {"entity", GEN_ENTITY},
             {"asset<image>", GEN_ASSET},
             {"asset<mesh>", GEN_ASSET},
             {"asset<material>", GEN_ASSET},
             {"asset<script>", GEN_ASSET},
             {"asset<font>", GEN_ASSET}};

static bool read_type(reader *r, toml_datum_t d, gen_field *f) {
  f->type_pos = pos_of(d);
  const char *type = copy_string(r, d, "type");
  if (!type) return false;
  for (int i = 0; i < BAS_COUNT(types); i++) {
    if (strcmp(type, types[i].name) != 0) continue;
    f->kind = types[i].kind;
    if (f->kind == GEN_ASSET)
      f->asset = bas_arena_strdup(r->g->arena, (spfx_str){type + 6, strlen(type) - 7});
    return true;
  }
  for (int i = 0; i < r->s->enum_count; i++) {
    if (strcmp(type, r->s->enums[i].name) != 0) continue;
    f->kind = GEN_ENUM;
    f->enumeration = &r->s->enums[i];
    return true;
  }
  if (strcmp(type, "asset<audio>") == 0) {
    error_at(r, "schema.type", f->type_pos, NULL, "Audio references are not available yet.");
    return false;
  }
  const char **choices = BAS_ARENA_ARRAY(r->g->arena, const char *, BAS_COUNT(types) + r->s->enum_count + 1);
  int n = 0;
  for (int i = 0; i < BAS_COUNT(types); i++) choices[n++] = types[i].name;
  for (int i = 0; i < r->s->enum_count; i++) choices[n++] = r->s->enums[i].name;
  const char *hint = gen_suggest(r->g, type, choices);
  error_at(r, "schema.type", f->type_pos, hint ? hint : "An enum must be declared in the same file.",
           "There is no type '%s'.", type);
  return false;
}

static int parts_of(gen_kind kind) {
  switch (kind) {
  case GEN_VEC2: return 2;
  case GEN_VEC3: return 3;
  case GEN_COLOR:
  case GEN_RECT: return 4;
  default: return 1;
  }
}

static void read_default(reader *r, toml_datum_t d, gen_field *f) {
  f->default_pos = pos_of(d);
  if (f->kind == GEN_ENUM) {
    error_at(r, "schema.default", f->default_pos, "Put the value you want first and remove default.",
             "An enum's default is always its first value.");
    return;
  }
  if (f->kind == GEN_STRING || f->kind == GEN_ENTITY || f->kind == GEN_ASSET) {
    error_at(r, "schema.default", f->default_pos, "Remove default.",
             "Only numbers, vectors, colours and rectangles can have a default.");
    return;
  }
  if (f->kind == GEN_BOOL) {
    if (d.type != TOML_BOOLEAN)
      error_at(r, "schema.default", f->default_pos, NULL, "The default of a bool must be false.");
    else if (d.u.boolean)
      error_at(r, "schema.default", f->default_pos,
               "Name the field the other way round, such as 'hidden' instead of 'visible'.",
               "A bool cannot default to true.");
    return;
  }
  int parts = parts_of(f->kind);
  if (parts == 1) {
    bool whole = f->kind == GEN_I32 || f->kind == GEN_U32;
    if (!get_number(d, &f->def[0]) || (whole && d.type != TOML_INT64))
      error_at(r, "schema.default", f->default_pos, NULL, "The default must be a %s.",
               whole ? "whole number" : "number");
    else
      f->has_default = true;
    return;
  }
  bool good = d.type == TOML_ARRAY && d.u.arr.size == parts;
  for (int i = 0; good && i < parts; i++) good = get_number(d.u.arr.elem[i], &f->def[i]);
  if (good)
    f->has_default = true;
  else
    error_at(r, "schema.default", f->default_pos, NULL, "The default must be a list of %d numbers.", parts);
}

static void read_limits(reader *r, toml_datum_t table, gen_field *f) {
  toml_datum_t range = toml_get(table, "range");
  if (range.type != TOML_UNKNOWN) {
    f->range_pos = pos_of(range);
    f->has_range = range.type == TOML_ARRAY && range.u.arr.size == 2 &&
                   get_number(range.u.arr.elem[0], &f->min) && get_number(range.u.arr.elem[1], &f->max);
    if (!f->has_range)
      error_at(r, "schema.range", f->range_pos, "Write range = [lowest, highest].",
               "range must be a list of two numbers.");
  }
  toml_datum_t step = toml_get(table, "step");
  if (step.type != TOML_UNKNOWN) {
    f->has_step = get_number(step, &f->step);
    if (!f->has_step) error_at(r, "schema.range", pos_of(step), NULL, "step must be a number.");
    if (!f->has_range) f->range_pos = pos_of(step);
  }
}

static void read_flags(reader *r, toml_datum_t table, gen_field *f) {
  toml_datum_t net = toml_get(table, "net");
  if (net.type == TOML_BOOLEAN) {
    if (net.u.boolean) f->flags |= GEN_NET;
  } else if (net.type == TOML_STRING && strcmp(net.u.s, "smooth") == 0) {
    f->flags |= GEN_NET | GEN_NET_SMOOTH;
    if (f->kind < GEN_F32 || f->kind > GEN_RECT)
      error_at(r, "schema.net", pos_of(net), "Use net = true.",
               "Only floating-point numbers, vectors, colours and rectangles can be blended.");
  } else if (net.type != TOML_UNKNOWN) {
    error_at(r, "schema.net", pos_of(net), NULL, "net must be true, false or \"smooth\".");
  }
  if (!get_bool(r, table, "save", true)) f->flags |= GEN_NO_SAVE;
  if (get_bool(r, table, "transient", false)) f->flags |= GEN_TRANSIENT;
  if (get_bool(r, table, "hidden", false)) f->flags |= GEN_HIDDEN;
}

static const char *const component_field_keys[] = {"type",  "default",   "count",  "max",  "was",   "net",
                                                   "save",  "transient", "hidden", "doc",  "label", "unit",
                                                   "range", "step",      "sheet",  "says", NULL};
static const char *const event_field_keys[] = {"type", "count", "max", "was", "doc", "label", "unit", NULL};
static const char *const param_keys[] = {"name", "type",  "max",  "doc", "label",
                                         "unit", "range", "step", NULL};
static const char *const units[] = {"m", "m/s", "deg", "deg/s", "s", "px", "%", NULL};

static void read_field(reader *r, toml_datum_t table, field_of of, gen_field *f) {
  static const char *const what[] = {"A field", "An event field", "A parameter"};
  const char *const *keys = of == OF_COMPONENT ? component_field_keys
                            : of == OF_EVENT   ? event_field_keys
                                               : param_keys;
  check_keys(r, table, keys, what[of]);
  toml_datum_t type = toml_get(table, "type");
  if (type.type == TOML_UNKNOWN) {
    error_at(r, "schema.missing", f->pos, "Add one, such as type = \"f32\".", "'%s' has no type.", f->name);
    return;
  }
  if (!read_type(r, type, f)) return;

  f->count = get_size(r, table, "count", 1, (int)GEN_MAX_SIZE);
  f->capacity = get_size(r, table, "max", 2, (int)GEN_MAX_SIZE);
  toml_datum_t max = toml_get(table, "max");
  if (f->kind == GEN_STRING && max.type == TOML_UNKNOWN)
    error_at(r, "schema.missing", f->type_pos, "Add max = 64, the bytes to keep including the ending NUL.",
             "A string needs max.");
  if (f->kind != GEN_STRING && max.type != TOML_UNKNOWN)
    error_at(r, "schema.unknown-key", pos_of(max), "Use range = [lowest, highest].",
             "Only a string has max.");

  f->label = get_string(r, table, "label");
  f->doc = get_string(r, table, "doc");
  f->sheet = get_string(r, table, "sheet");
  f->says = get_string(r, table, "says");
  if (f->says) f->says_pos = pos_of(toml_get(table, "says"));
  f->unit = get_string(r, table, "unit");
  if (f->unit) {
    bool known = false;
    for (int i = 0; units[i]; i++) known |= strcmp(units[i], f->unit) == 0;
    if (!known) {
      const char *hint = gen_suggest(r->g, f->unit, units);
      error_at(r, "schema.unit", pos_of(toml_get(table, "unit")),
               hint ? hint : "Use m, m/s, deg, deg/s, s, px or %.", "There is no unit '%s'.", f->unit);
    }
  }
  f->was = get_was(r, table);
  read_flags(r, table, f);
  read_limits(r, table, f);
  toml_datum_t def = toml_get(table, "default");
  if (def.type != TOML_UNKNOWN && of == OF_COMPONENT) {
    if (f->count)
      error_at(r, "schema.default", pos_of(def), "Remove default.", "An array cannot have a default.");
    else
      read_default(r, def, f);
  }
}

// Reads a fields table into an item, leaving `first` entries at the front for the caller.
static void read_fields(reader *r, toml_datum_t table, field_of of, gen_item *item, int first) {
  toml_datum_t fields = toml_get(table, "fields");
  if (fields.type != TOML_UNKNOWN) expect_table(r, fields, "fields");
  int count = fields.type == TOML_TABLE ? fields.u.tab.size : 0;
  item->fields = BAS_ARENA_ARRAY(r->g->arena, gen_field, first + count + 1);
  item->field_count = first;
  for (int i = 0; i < count; i++) {
    const char *name = fields.u.tab.key[i];
    toml_datum_t value = fields.u.tab.value[i];
    gen_field *f = &item->fields[item->field_count++];
    f->name = bas_arena_strdup(r->g->arena, (spfx_str){name, (size_t)fields.u.tab.len[i]});
    f->pos = key_pos(r, value, name);
    if (expect_table(r, value, "A field")) read_field(r, value, of, f);
  }
}

// ---- Enums, components, events and functions ----

static void read_enum(reader *r, toml_datum_t table, gen_enum *e) {
  static const char *const keys[] = {"doc", "values", NULL};
  static const char *const value_keys[] = {"name", "label", "doc", "was", NULL};
  check_keys(r, table, keys, "An enum");
  e->doc = get_string(r, table, "doc");
  toml_datum_t values = toml_get(table, "values");
  if (values.type != TOML_ARRAY || values.u.arr.size == 0 || values.u.arr.size > GEN_MAX_VALUES) {
    error_at(r, "schema.missing", values.type == TOML_UNKNOWN ? e->pos : pos_of(values),
             "Write values = [{ name = \"first\" }].", "An enum needs a list of 1 to %d values.",
             GEN_MAX_VALUES);
    return;
  }
  e->values = BAS_ARENA_ARRAY(r->g->arena, gen_value, values.u.arr.size);
  for (int i = 0; i < values.u.arr.size; i++) {
    toml_datum_t d = values.u.arr.elem[i];
    if (!expect_table(r, d, "An enum value")) continue;
    check_keys(r, d, value_keys, "An enum value");
    gen_value *v = &e->values[e->value_count];
    v->pos = pos_of(d);
    v->name = get_string(r, d, "name");
    v->label = get_string(r, d, "label");
    v->doc = get_string(r, d, "doc");
    v->was = get_was(r, d);
    if (v->name)
      e->value_count++;
    else if (toml_get(d, "name").type == TOML_UNKNOWN)
      error_at(r, "schema.missing", v->pos, NULL, "An enum value needs a name.");
  }
}

static void read_id(reader *r, toml_datum_t table, gen_item *item) {
  item->has_id = get_int(r, table, "id", &item->id);
  item->id_pos = item->has_id ? pos_of(toml_get(table, "id")) : item->pos;
}

static void read_component(reader *r, toml_datum_t table, gen_item *item) {
  static const char *const keys[] = {"id",  "version",   "label", "doc", "fields",
                                     "was", "intrinsic", "base",  NULL};
  check_keys(r, table, keys, "A component");
  read_id(r, table, item);
  item->version = 1;
  if (get_int(r, table, "version", &item->version) && (item->version < 1 || item->version > UINT32_MAX))
    error_at(r, "schema.range", pos_of(toml_get(table, "version")), NULL, "version must be 1 or more.");
  item->label = get_string(r, table, "label");
  item->doc = get_string(r, table, "doc");
  item->was = get_was(r, table);
  item->intrinsic = get_bool(r, table, "intrinsic", false);
  item->base = get_bool(r, table, "base", false);
  read_fields(r, table, OF_COMPONENT, item, 0);
}

static void read_event(reader *r, toml_datum_t table, gen_item *item) {
  static const char *const keys[] = {"id", "label", "doc", "sheet", "fields", NULL};
  check_keys(r, table, keys, "An event");
  read_id(r, table, item);
  item->label = get_string(r, table, "label");
  item->doc = get_string(r, table, "doc");
  item->sheet = get_string(r, table, "sheet");
  read_fields(r, table, OF_EVENT, item, 1);
  item->fields[0] = (gen_field){.name = "entity", .kind = GEN_ENTITY, .pos = item->pos};
}

static void read_function(reader *r, toml_datum_t table, gen_item *item) {
  static const char *const keys[] = {"c", "label", "doc", "sheet", "params", "returns", NULL};
  check_keys(r, table, keys, "A function");
  item->c = get_string(r, table, "c");
  item->c_pos = item->c ? pos_of(toml_get(table, "c")) : item->pos;
  if (toml_get(table, "c").type == TOML_UNKNOWN)
    error_at(r, "schema.missing", item->pos, "Add c = \"the_c_function\".",
             "A function needs the C function it calls.");
  item->label = get_string(r, table, "label");
  item->doc = get_string(r, table, "doc");
  item->sheet = get_string(r, table, "sheet");

  toml_datum_t returns = toml_get(table, "returns");
  if (returns.type != TOML_UNKNOWN && read_type(r, returns, &item->result) && item->result.kind == GEN_STRING)
    error_at(r, "schema.type", pos_of(returns), NULL, "A function cannot return a string.");

  toml_datum_t params = toml_get(table, "params");
  if (params.type == TOML_UNKNOWN) return;
  if (params.type != TOML_ARRAY) {
    error_at(r, "schema.type", pos_of(params), NULL, "params must be a list of parameters.");
    return;
  }
  item->fields = BAS_ARENA_ARRAY(r->g->arena, gen_field, params.u.arr.size);
  for (int i = 0; i < params.u.arr.size; i++) {
    toml_datum_t d = params.u.arr.elem[i];
    if (!expect_table(r, d, "A parameter")) continue;
    gen_field *f = &item->fields[item->field_count];
    f->pos = pos_of(d);
    f->name = get_string(r, d, "name");
    if (!f->name) {
      if (toml_get(d, "name").type == TOML_UNKNOWN)
        error_at(r, "schema.missing", f->pos, NULL, "A parameter needs a name.");
      continue;
    }
    item->field_count++;
    read_field(r, d, OF_PARAM, f);
  }
}

typedef void (*read_item)(reader *r, toml_datum_t table, gen_item *item);

static void read_items(reader *r, toml_datum_t top, const char *key, read_item read, gen_items *out) {
  toml_datum_t group = toml_get(top, key);
  if (group.type == TOML_UNKNOWN || !expect_table(r, group, key)) return;
  out->items = BAS_ARENA_ARRAY(r->g->arena, gen_item, group.u.tab.size);
  for (int i = 0; i < group.u.tab.size; i++) {
    const char *name = group.u.tab.key[i];
    toml_datum_t value = group.u.tab.value[i];
    if (!expect_table(r, value, name)) continue;
    gen_item *item = &out->items[out->count++];
    item->name = bas_arena_strdup(r->g->arena, (spfx_str){name, (size_t)group.u.tab.len[i]});
    item->pos = key_pos(r, value, name);
    read(r, value, item);
  }
}

static void read_document(reader *r, toml_datum_t top) {
  static const char *const keys[] = {"schema", "enum", "component", "event", "function", NULL};
  toml_datum_t flags = toml_get(top, "flags");
  if (flags.type != TOML_UNKNOWN) {
    error_at(r, "schema.unknown-key", key_pos(r, flags, "flags"), NULL, "Flags are not supported yet.");
    return;
  }
  check_keys(r, top, keys, "A schema");
  toml_datum_t version = toml_get(top, "schema");
  if (version.type != TOML_INT64 || version.u.int64 != 1) {
    gen_pos at = version.type == TOML_UNKNOWN ? (gen_pos){1, 1} : pos_of(version);
    error_at(r, "schema.version", at, "Start the file with schema = 1.",
             "This file does not say it uses schema format 1.");
    return;
  }
  toml_datum_t enums = toml_get(top, "enum");
  if (enums.type != TOML_UNKNOWN && expect_table(r, enums, "enum")) {
    r->s->enums = BAS_ARENA_ARRAY(r->g->arena, gen_enum, enums.u.tab.size);
    for (int i = 0; i < enums.u.tab.size; i++) {
      const char *name = enums.u.tab.key[i];
      toml_datum_t value = enums.u.tab.value[i];
      if (!expect_table(r, value, name)) continue;
      gen_enum *e = &r->s->enums[r->s->enum_count++];
      e->name = bas_arena_strdup(r->g->arena, (spfx_str){name, (size_t)enums.u.tab.len[i]});
      e->pos = key_pos(r, value, name);
      read_enum(r, value, e);
    }
  }
  read_items(r, top, "component", read_component, &r->s->components);
  read_items(r, top, "event", read_event, &r->s->events);
  read_items(r, top, "function", read_function, &r->s->functions);
}

static void read_schema(gen_context *g, gen_schema *s) {
  reader r = {g, s};
  if (s->size > GEN_MAX_FILE) {
    error_at(&r, "schema.file", (gen_pos){0}, NULL, "The file is larger than %u bytes.", GEN_MAX_FILE);
    return;
  }
  if (!bas_utf8_valid((spfx_str){s->text, s->size})) {
    error_at(&r, "schema.syntax", (gen_pos){0}, "Save the file as UTF-8.", "The file is not UTF-8 text.");
    return;
  }
  toml_result_t parsed = toml_parse(s->text, (int)s->size);
  if (parsed.ok) {
    read_document(&r, parsed.toptab);
  } else {
    // The parser starts its message with "(line N) " when it knows the line.
    gen_pos pos = {0};
    const char *message = parsed.errmsg;
    if (strncmp(message, "(line ", 6) == 0) {
      pos = (gen_pos){atoi(message + 6), 1};
      const char *end = strchr(message, ')');
      if (end) message = end[1] ? end + 2 : end + 1;
    }
    error_at(&r, "schema.syntax", pos, NULL, "This is not valid TOML: %s.", message);
  }
  toml_free(parsed);
}

// ---- Files ----

// Reads up to limit + 1 bytes, so the caller can tell that a file is too large. NULL if it can't be read.
static char *read_bytes(bas_arena *arena, const char *path, size_t limit, size_t *size) {
  FILE *file = fopen(path, "rb");
  if (!file) return NULL;
  char *data = bas_arena_alloc(arena, limit + 2);
  *size = fread(data, 1, limit + 1, file);
  bool failed = ferror(file) != 0;
  fclose(file);
  data[*size] = '\0';
  return failed ? NULL : data;
}

bool gen_read_file(bas_arena *arena, const char *path, spfx_diag_sink diag, gen_input *out) {
  gen_context g = {.arena = arena, .diag = diag};
  size_t size = 0;
  char *text = read_bytes(arena, path, GEN_MAX_FILE, &size);
  if (!text)
    gen_error(&g, "schema.file", path, (gen_pos){0}, NULL, "The file cannot be read.");
  else if (size > GEN_MAX_FILE)
    gen_error(&g, "schema.file", path, (gen_pos){0}, NULL, "The file is larger than %u bytes.", GEN_MAX_FILE);
  *out = (gen_input){path, text, size};
  return !g.errors;
}

// Larger than any output, so a longer file on disk counts as changed.
#define OUTPUT_LIMIT (4u * 1024u * 1024u)

static bool is_output(const gen_outputs *outputs, const char *path) {
  for (int i = 0; i < outputs->count; i++)
    if (strcmp(outputs->items[i].path, path) == 0) return true;
  return false;
}

// Sources are found by folder, so the files of a schema that was removed or renamed would still be built. The
// last run's list of schemas, engine_schemas.c, says which there were.
static void check_left_over(gen_context *g, const char *root, const gen_outputs *outputs) {
  size_t size = 0;
  const char *list = read_bytes(g->arena, gen_printf(g->arena, "%s/src/world/gen/engine_schemas.c", root),
                                OUTPUT_LIMIT, &size);
  if (!list || strncmp(list, GEN_MARK, strlen(GEN_MARK)) != 0) return;
  static const char include[] = "#include <spfx/";
  static const char *const formats[] = {"include/spfx/%s.h", "src/world/gen/%s_reflect.c",
                                        "tools/gen/%s_meta.c"};
  for (const char *at = list; (at = strstr(at, include)) != NULL;) {
    at += sizeof(include) - 1;
    size_t length = strspn(at, "abcdefghijklmnopqrstuvwxyz0123456789_");
    if (!length || strncmp(at + length, ".h>", 3) != 0) continue;
    const char *stem = bas_arena_strdup(g->arena, (spfx_str){at, length});
    for (int i = 0; i < BAS_COUNT(formats); i++) {
      // The formats are the literals above, each holding one %s.
      const char *mark = strstr(formats[i], "%s");
      const char *file =
          gen_printf(g->arena, "%.*s%s%s", (int)(mark - formats[i]), formats[i], stem, mark + 2);
      if (is_output(outputs, file)) continue;
      const char *path = gen_printf(g->arena, "%s/%s", root, file);
      const char *old = read_bytes(g->arena, path, strlen(GEN_MARK), &size);
      if (old && strncmp(old, GEN_MARK, strlen(GEN_MARK)) == 0)
        gen_error(g, "schema.stale", path, (gen_pos){0}, "Delete it, or give its schema file too.",
                  "No schema given makes this file any more.");
    }
  }
}

bool gen_write(bas_arena *arena, const char *root, const gen_outputs *outputs, spfx_diag_sink diag,
               int *written) {
  gen_context g = {.arena = arena, .diag = diag};
  const char **changed = BAS_ARENA_ARRAY(arena, const char *, outputs->count);
  // Look at every file before writing any, so a refusal leaves the tree as it was.
  check_left_over(&g, root, outputs);
  for (int i = 0; i < outputs->count; i++) {
    const gen_output *o = &outputs->items[i];
    const char *path = gen_printf(arena, "%s/%s", root, o->path);
    bas_arena_mark mark = bas_arena_save(arena);
    size_t size = 0;
    const char *old = read_bytes(arena, path, OUTPUT_LIMIT, &size);
    bool same = old && size == o->size && memcmp(old, o->text, size) == 0;
    if (old && !same && strncmp(old, GEN_MARK, strlen(GEN_MARK)) != 0)
      gen_error(&g, "schema.output", path, (gen_pos){0}, "Rename the schema file, or move this one away.",
                "schemagen did not write this file, so it will not replace it.");
    bas_arena_restore(arena, mark);
    if (!same) changed[i] = path;
  }
  int count = 0;
  for (int i = 0; i < outputs->count && !g.errors; i++) {
    if (!changed[i]) continue;
    const gen_output *o = &outputs->items[i];
    FILE *file = fopen(changed[i], "wb");
    bool good = file && fwrite(o->text, 1, o->size, file) == o->size;
    if (file) good = fclose(file) == 0 && good;
    if (good)
      count++;
    else
      gen_error(&g, "schema.output", changed[i], (gen_pos){0}, "Check that its folder exists.",
                "The file cannot be written.");
  }
  if (written) *written = count;
  return !g.errors;
}

// ---- Generating ----

static int by_stem(const void *a, const void *b) {
  const gen_schema *x = a, *y = b;
  int order = strcmp(x->stem, y->stem);
  return order ? order : strcmp(x->path, y->path);
}

static const char *stem_of(bas_arena *arena, const char *path) {
  const char *name = path;
  for (const char *p = path; *p; p++)
    if (*p == '/' || *p == '\\') name = p + 1;
  size_t length = strlen(name);
  if (length > 5 && strcmp(name + length - 5, ".toml") == 0) length -= 5;
  return bas_arena_strdup(arena, (spfx_str){name, length});
}

// Moves a finished text into the outputs.
static void add_output(bas_arena *arena, gen_outputs *out, const char *path, gen_text *t) {
  const char *text = bas_arena_strdup(arena, (spfx_str){t->items, (size_t)t->count});
  out->items[out->count++] = (gen_output){path, text, (size_t)t->count};
  BAS_ARRAY_FREE(bas_allocator_or_default((spfx_allocator){0}), t);
}

bool gen_generate(bas_arena *arena, const gen_input *inputs, int count, spfx_diag_sink diag,
                  gen_outputs *out) {
  gen_context g = {.arena = arena, .diag = diag};
  *out = (gen_outputs){0};
  if (count <= 0) {
    gen_error(&g, "schema.file", NULL, (gen_pos){0}, NULL, "No schema files were given.");
    return false;
  }
  gen_schema *schemas = BAS_ARENA_ARRAY(arena, gen_schema, count);
  for (int i = 0; i < count; i++)
    schemas[i] = (gen_schema){.path = inputs[i].path,
                              .stem = stem_of(arena, inputs[i].path),
                              .text = inputs[i].text,
                              .size = inputs[i].size};
  qsort(schemas, (size_t)count, sizeof(*schemas), by_stem);
  for (int i = 0; i < count; i++) read_schema(&g, &schemas[i]);
  if (!g.errors) gen_check(&g, schemas, count);
  if (g.errors) return false;

  out->items = BAS_ARENA_ARRAY(arena, gen_output, count * 3 + 4);
  for (int i = 0; i < count; i++) {
    const gen_schema *s = &schemas[i];
    gen_text header = {0}, reflect = {0}, meta = {0};
    gen_emit_header(arena, s, &header);
    add_output(arena, out, gen_printf(arena, "include/spfx/%s.h", s->stem), &header);
    gen_emit_reflect(arena, s, &reflect);
    add_output(arena, out, gen_printf(arena, "src/world/gen/%s_reflect.c", s->stem), &reflect);
    gen_emit_meta(arena, s, &meta);
    add_output(arena, out, gen_printf(arena, "tools/gen/%s_meta.c", s->stem), &meta);
  }
  gen_text source = {0}, header = {0};
  gen_emit_engine_schemas(schemas, count, &source, &header);
  add_output(arena, out, "src/world/gen/engine_schemas.c", &source);
  add_output(arena, out, "src/world/gen/engine_schemas.h", &header);
  gen_emit_engine_meta(schemas, count, &source, &header);
  add_output(arena, out, "tools/gen/engine_meta.c", &source);
  add_output(arena, out, "tools/gen/engine_meta.h", &header);
  return true;
}
