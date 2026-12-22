// The tables behind the headers: src/world/gen, which ships with games, and tools/gen, which does not.
#include "schemagen/schemagen.h"

// Arrays that the tables point to go into `before`, which ends up above them.
typedef struct tables {
  bas_arena *arena;
  gen_text before, body;
  int old_names;
} tables;

static void release(gen_text *t) {
  BAS_ARRAY_FREE(bas_allocator_or_default((spfx_allocator){0}), t);
}

static void finish(tables *tb, gen_text *t) {
  if (tb->before.count) gen_put(t, "%s", tb->before.items);
  if (tb->body.count) gen_put(t, "%s", tb->body.items);
  release(&tb->before);
  release(&tb->body);
}

static const char *literal(bas_arena *arena, const char *text) {
  gen_text t = {0};
  gen_put_literal(&t, text);
  const char *copy = bas_arena_strdup(arena, (spfx_str){t.items, (size_t)t.count});
  release(&t);
  return copy;
}

static const char *number(bas_arena *arena, double value, bool single) {
  gen_text t = {0};
  gen_put_number(&t, value, single);
  const char *copy = bas_arena_strdup(arena, (spfx_str){t.items, (size_t)t.count});
  release(&t);
  return copy;
}

// The parts of one initializer, such as ".kind = SPFX_KIND_F32".
typedef struct parts {
  const char *items[16];
  int count;
} parts;

#define PART(p, arena, ...) ((p)->items[(p)->count++] = gen_printf((arena), __VA_ARGS__))

static void put_entry(gen_text *t, const parts *p) {
  if (p->count)
    gen_put_list(t, "  {", p->items, p->count, "},\n", 3);
  else
    gen_put(t, "  {0},\n");
}

// True if any field, parameter or event field of the file has this enumeration.
static bool is_used(const gen_schema *s, const gen_enum *e) {
  const gen_items *groups[] = {&s->components, &s->events, &s->functions};
  for (int g = 0; g < BAS_COUNT(groups); g++)
    for (int i = 0; i < groups[g]->count; i++)
      for (int k = 0; k < groups[g]->items[i].field_count; k++)
        if (groups[g]->items[i].fields[k].enumeration == e) return true;
  return false;
}

// ---- Reflection ----

// The identifier of the array holding some earlier names, or NULL.
static const char *old_names(tables *tb, const gen_names *was) {
  if (!was->count) return NULL;
  const char *name = gen_printf(tb->arena, "gen_was_%d", tb->old_names++);
  const char **items = BAS_ARENA_ARRAY(tb->arena, const char *, was->count + 1);
  for (int i = 0; i < was->count; i++) items[i] = literal(tb->arena, was->items[i]);
  items[was->count] = "NULL";
  const char *open = gen_printf(tb->arena, "static const char *const %s[] = {", name);
  gen_put_list(&tb->before, open, items, was->count + 1, "};\n", 2);
  return name;
}

static const char *kind_name(gen_kind kind) {
  static const char *const names[] = {"NONE", "BOOL",  "I32",  "U32",  "F32",    "F64",    "VEC2",
                                      "VEC3", "COLOR", "RECT", "ENUM", "STRING", "ENTITY", "ASSET"};
  return names[kind];
}

static const char *flag_names(bas_arena *arena, unsigned flags) {
  static const struct {
    unsigned bit;
    const char *name;
  } all[] = {{GEN_NO_SAVE, "NO_SAVE"},
             {GEN_NET, "NET"},
             {GEN_NET_SMOOTH, "NET_SMOOTH"},
             {GEN_TRANSIENT, "TRANSIENT"},
             {GEN_HIDDEN, "HIDDEN"}};
  const char *text = NULL;
  for (int i = 0; i < BAS_COUNT(all); i++)
    if (flags & all[i].bit)
      text = gen_printf(arena, "%s%sSPFX_FIELD_%s", text ? text : "", text ? " | " : "", all[i].name);
  return text;
}

static void put_field_table(tables *tb, const char *array, const char *owner, const gen_field *fields,
                            int count) {
  bas_arena *a = tb->arena;
  gen_text *t = &tb->body;
  gen_put(t, "static const spfx_field_info %s[] = {\n", array);
  for (int i = 0; i < count; i++) {
    const gen_field *f = &fields[i];
    parts p = {0};
    PART(&p, a, ".name = %s", literal(a, f->name));
    const char *was = old_names(tb, &f->was);
    if (was) PART(&p, a, ".was = %s", was);
    PART(&p, a, ".kind = SPFX_KIND_%s", kind_name(f->kind));
    PART(&p, a, ".offset = offsetof(%s, %s)", owner, f->name);
    if (f->kind == GEN_STRING)
      PART(&p, a, ".size = %d", f->capacity);
    else
      PART(&p, a, ".size = sizeof(%s)", gen_c_type(a, f));
    if (f->count) PART(&p, a, ".count = %d", f->count);
    if (f->flags) PART(&p, a, ".flags = %s", flag_names(a, f->flags));
    if (f->kind == GEN_ENUM) {
      PART(&p, a, ".values = gen_values_%s", f->enumeration->name);
      PART(&p, a, ".value_count = %d", f->enumeration->value_count);
    }
    if (f->kind == GEN_ASSET) PART(&p, a, ".asset = %s", literal(a, f->asset));
    put_entry(t, &p);
  }
  gen_put(t, "};\n\n");
}

static void put_values(tables *tb, const gen_enum *e) {
  gen_text *t = &tb->body;
  const char **was = BAS_ARENA_ARRAY(tb->arena, const char *, e->value_count);
  for (int i = 0; i < e->value_count; i++) was[i] = old_names(tb, &e->values[i].was);
  gen_put(t, "static const spfx_value_info gen_values_%s[] = {\n", e->name);
  for (int i = 0; i < e->value_count; i++)
    gen_put(t, "  {%s, %s, %d},\n", literal(tb->arena, e->values[i].name), was[i] ? was[i] : "NULL", i);
  gen_put(t, "};\n\n");
}

static const char *component_of(bas_arena *arena, const gen_field *f, int i) {
  if (f->kind == GEN_I32) return gen_printf(arena, "%lld", (long long)f->def[i]);
  if (f->kind == GEN_U32) return gen_printf(arena, "%lluu", (unsigned long long)f->def[i]);
  return number(arena, f->def[i], f->kind != GEN_F64);
}

// Declares the block of defaults, unless every one of them is zero.
static bool put_defaults(tables *tb, const gen_item *item) {
  bas_arena *a = tb->arena;
  const char **values = BAS_ARENA_ARRAY(a, const char *, item->field_count);
  int count = 0;
  for (int i = 0; i < item->field_count; i++) {
    const gen_field *f = &item->fields[i];
    int size = f->kind == GEN_VEC2 ? 2 : f->kind == GEN_VEC3 ? 3 : 1;
    if (f->kind == GEN_COLOR || f->kind == GEN_RECT) size = 4;
    bool set = false;
    for (int k = 0; k < size; k++) set |= f->def[k] != 0;
    if (!f->has_default || !set) continue;
    const char *value = component_of(a, f, 0);
    for (int k = 1; k < size; k++) value = gen_printf(a, "%s, %s", value, component_of(a, f, k));
    values[count++] = gen_printf(a, size > 1 ? ".%s = {%s}" : ".%s = %s", f->name, value);
  }
  if (!count) return false;
  const char *open = gen_printf(a, "static const spfx_%s gen_defaults_%s = {", item->name, item->name);
  gen_put_list(&tb->body, open, values, count, "};\n\n", 2);
  return true;
}

static void put_types(tables *tb, const gen_items *components) {
  if (!components->count) return;
  bas_arena *a = tb->arena;
  bool *defaults = BAS_ARENA_ARRAY(a, bool, components->count);
  for (int i = 0; i < components->count; i++) {
    const gen_item *item = &components->items[i];
    put_field_table(tb, gen_printf(a, "gen_fields_%s", item->name), gen_printf(a, "spfx_%s", item->name),
                    item->fields, item->field_count);
    defaults[i] = put_defaults(tb, item);
  }
  const char **was = BAS_ARENA_ARRAY(a, const char *, components->count);
  for (int i = 0; i < components->count; i++) was[i] = old_names(tb, &components->items[i].was);
  gen_put(&tb->body, "static const spfx_type_info gen_types[] = {\n");
  for (int i = 0; i < components->count; i++) {
    const gen_item *item = &components->items[i];
    const char *n = item->name;
    parts p = {0};
    PART(&p, a, ".id = SPFX_TYPE_%s", gen_upper(a, n));
    PART(&p, a, ".name = %s", literal(a, n));
    if (was[i]) PART(&p, a, ".was = %s", was[i]);
    PART(&p, a, ".version = %uu", (unsigned)item->version);
    PART(&p, a, ".size = sizeof(spfx_%s)", n);
    PART(&p, a, ".align = _Alignof(spfx_%s)", n);
    PART(&p, a, ".field_count = %d", item->field_count);
    PART(&p, a, ".fields = gen_fields_%s", n);
    if (defaults[i]) PART(&p, a, ".defaults = &gen_defaults_%s", n);
    put_entry(&tb->body, &p);
  }
  gen_put(&tb->body, "};\n\n");
}

static void put_events(tables *tb, const gen_items *events) {
  if (!events->count) return;
  bas_arena *a = tb->arena;
  for (int i = 0; i < events->count; i++) {
    const gen_item *item = &events->items[i];
    put_field_table(tb, gen_printf(a, "gen_event_fields_%s", item->name),
                    gen_printf(a, "spfx_%s", item->name), item->fields, item->field_count);
  }
  gen_put(&tb->body, "static const spfx_event_info gen_events[] = {\n");
  for (int i = 0; i < events->count; i++) {
    const gen_item *item = &events->items[i];
    parts p = {0};
    PART(&p, a, ".id = SPFX_EVENT_%s", gen_upper(a, item->name));
    PART(&p, a, ".name = %s", literal(a, item->name));
    PART(&p, a, ".size = sizeof(spfx_%s)", item->name);
    PART(&p, a, ".field_count = %d", item->field_count);
    PART(&p, a, ".fields = gen_event_fields_%s", item->name);
    put_entry(&tb->body, &p);
  }
  gen_put(&tb->body, "};\n\n");
}

// Unpacks the arguments and calls C. An action calls the _at form with no C site, so that the current author
// is blamed for mistakes; a function that returns something only reads and has no such form.
static void put_call(tables *tb, const gen_item *item) {
  bas_arena *a = tb->arena;
  gen_text *t = &tb->body;
  gen_put(t, "static void gen_call_%s(spfx_world *world, const void *args, void *result) {\n", item->name);
  if (item->field_count)
    gen_put(t, "  gen_args_%s a;\n  memcpy(&a, args, sizeof(a));\n", item->name);
  else
    gen_put(t, "  (void)args;\n");
  const char **arguments = BAS_ARENA_ARRAY(a, const char *, item->field_count + 3);
  int count = 0;
  arguments[count++] = "world";
  for (int i = 0; i < item->field_count; i++) {
    const gen_field *f = &item->fields[i];
    if (f->kind == GEN_STRING) gen_put(t, "  a.%s[%d] = '\\0';\n", f->name, f->capacity - 1);
    arguments[count++] = gen_printf(a, "a.%s", f->name);
  }
  bool action = item->result.kind == GEN_NONE;
  const char *open;
  if (action) {
    arguments[count++] = "NULL";
    arguments[count++] = "0";
    gen_put(t, "  (void)result;\n");
    open = gen_printf(a, "  %s_at(", item->c);
  } else {
    open = gen_printf(a, "  const %s value = %s(", gen_c_type(a, &item->result), item->c);
  }
  gen_put_list(t, open, arguments, count, ");\n", 6);
  if (!action) gen_put(t, "  memcpy(result, &value, sizeof(value));\n");
  gen_put(t, "}\n\n");
}

static void put_functions(tables *tb, const gen_items *functions) {
  if (!functions->count) return;
  bas_arena *a = tb->arena;
  gen_text *t = &tb->body;
  for (int i = 0; i < functions->count; i++) {
    const gen_item *item = &functions->items[i];
    if (item->field_count) {
      gen_put(t, "typedef struct gen_args_%s {\n", item->name);
      for (int k = 0; k < item->field_count; k++) {
        const gen_field *f = &item->fields[k];
        gen_put(t, "  %s %s", gen_c_type(a, f), f->name);
        if (f->kind == GEN_STRING) gen_put(t, "[%d]", f->capacity);
        gen_put(t, ";\n");
      }
      gen_put(t, "} gen_args_%s;\n\n", item->name);
      put_field_table(tb, gen_printf(a, "gen_params_%s", item->name),
                      gen_printf(a, "gen_args_%s", item->name), item->fields, item->field_count);
    }
    put_call(tb, item);
  }
  gen_put(t, "static const spfx_function_info gen_functions[] = {\n");
  for (int i = 0; i < functions->count; i++) {
    const gen_item *item = &functions->items[i];
    parts p = {0};
    PART(&p, a, ".name = %s", literal(a, item->name));
    if (item->field_count) {
      PART(&p, a, ".size = sizeof(gen_args_%s)", item->name);
      PART(&p, a, ".param_count = %d", item->field_count);
      PART(&p, a, ".params = gen_params_%s", item->name);
    }
    if (item->result.kind != GEN_NONE) PART(&p, a, ".result = SPFX_KIND_%s", kind_name(item->result.kind));
    PART(&p, a, ".call = gen_call_%s", item->name);
    put_entry(t, &p);
  }
  gen_put(t, "};\n\n");
}

// The initializer of an spfx_schema or spfx_meta, which have members of the same names.
static void put_totals(gen_text *t, const char *type, const char *stem, const char *suffix,
                       const gen_schema *s) {
  gen_put(t, "const %s spfx_%s_%s = {\n", type, stem, suffix);
  const struct {
    const char *member, *count;
    int total;
  } groups[] = {{"types", "type_count", s->components.count},
                {"events", "event_count", s->events.count},
                {"functions", "function_count", s->functions.count}};
  bool any = false;
  for (int i = 0; i < BAS_COUNT(groups); i++) {
    if (!groups[i].total) continue;
    gen_put(t, "  .%s = gen_%s, .%s = %d,\n", groups[i].member, groups[i].member, groups[i].count,
            groups[i].total);
    any = true;
  }
  if (!any) gen_put(t, "  0\n");
  gen_put(t, "};\n");
}

void gen_emit_reflect(bas_arena *arena, const gen_schema *s, gen_text *t) {
  gen_put_banner(t, gen_printf(arena, "schema/%s.toml", s->stem));
  gen_put(t, "#include \"world/gen/engine_schemas.h\"\n\n#include <spfx/%s.h>\n", s->stem);
  if (s->functions.count) gen_put(t, "\n#include <string.h>\n");
  gen_put(t, "\n");

  tables tb = {.arena = arena};
  for (int i = 0; i < s->enum_count; i++)
    if (is_used(s, &s->enums[i])) put_values(&tb, &s->enums[i]);
  put_types(&tb, &s->components);
  put_events(&tb, &s->events);
  put_functions(&tb, &s->functions);
  if (tb.before.count) gen_put(&tb.before, "\n");
  put_totals(&tb.body, "spfx_schema", s->stem, "schema", s);
  finish(&tb, t);
}

// ---- Labels, tooltips and phrases ----

static const char *made_label(bas_arena *arena, const char *name) {
  char *label = bas_arena_strdup(arena, bas_str(name));
  for (char *p = label; *p; p++)
    if (*p == '_') *p = ' ';
  if (*label >= 'a' && *label <= 'z') *label = (char)(*label - 'a' + 'A');
  return label;
}

static void put_field_meta(tables *tb, const char *array, const gen_field *fields, int count) {
  bas_arena *a = tb->arena;
  gen_text *t = &tb->body;
  gen_put(t, "static const spfx_field_meta %s[] = {\n", array);
  for (int i = 0; i < count; i++) {
    const gen_field *f = &fields[i];
    parts p = {0};
    if (f->label) PART(&p, a, ".label = %s", literal(a, f->label));
    if (f->doc) PART(&p, a, ".doc = %s", literal(a, f->doc));
    if (f->unit) PART(&p, a, ".unit = %s", literal(a, f->unit));
    if (f->says) PART(&p, a, ".says = %s", literal(a, f->says));
    if (f->sheet) PART(&p, a, ".sheet = %s", literal(a, f->sheet));
    if (f->has_range) {
      PART(&p, a, ".min = %s", number(a, f->min, false));
      PART(&p, a, ".max = %s", number(a, f->max, false));
    }
    if (f->has_step) PART(&p, a, ".step = %s", number(a, f->step, false));
    if (f->kind == GEN_ENUM) PART(&p, a, ".value_labels = gen_labels_%s", f->enumeration->name);
    put_entry(t, &p);
  }
  gen_put(t, "};\n\n");
}

// The items of one group: "types", "events" or "functions".
static void put_item_meta(tables *tb, const char *group, const char *prefix, const gen_items *items) {
  if (!items->count) return;
  bas_arena *a = tb->arena;
  for (int i = 0; i < items->count; i++) {
    const gen_item *item = &items->items[i];
    if (item->field_count)
      put_field_meta(tb, gen_printf(a, "%s_%s", prefix, item->name), item->fields, item->field_count);
  }
  gen_put(&tb->body, "static const spfx_item_meta gen_%s[] = {\n", group);
  for (int i = 0; i < items->count; i++) {
    const gen_item *item = &items->items[i];
    parts p = {0};
    PART(&p, a, ".name = %s", literal(a, item->name));
    if (item->label) PART(&p, a, ".label = %s", literal(a, item->label));
    if (item->doc) PART(&p, a, ".doc = %s", literal(a, item->doc));
    if (item->sheet) PART(&p, a, ".sheet = %s", literal(a, item->sheet));
    if (item->field_count) {
      PART(&p, a, ".field_count = %d", item->field_count);
      PART(&p, a, ".fields = %s_%s", prefix, item->name);
    }
    put_entry(&tb->body, &p);
  }
  gen_put(&tb->body, "};\n\n");
}

void gen_emit_meta(bas_arena *arena, const gen_schema *s, gen_text *t) {
  gen_put_banner(t, gen_printf(arena, "schema/%s.toml", s->stem));
  gen_put(t, "#include \"gen/engine_meta.h\"\n\n");

  tables tb = {.arena = arena};
  for (int i = 0; i < s->enum_count; i++) {
    const gen_enum *e = &s->enums[i];
    if (!is_used(s, e)) continue;
    const char **labels = BAS_ARENA_ARRAY(arena, const char *, e->value_count);
    for (int k = 0; k < e->value_count; k++) {
      const gen_value *v = &e->values[k];
      labels[k] = literal(arena, v->label ? v->label : made_label(arena, v->name));
    }
    const char *open = gen_printf(arena, "static const char *const gen_labels_%s[] = {", e->name);
    gen_put_list(&tb.body, open, labels, e->value_count, "};\n\n", 2);
  }
  put_item_meta(&tb, "types", "gen_fields", &s->components);
  put_item_meta(&tb, "events", "gen_event_fields", &s->events);
  put_item_meta(&tb, "functions", "gen_params", &s->functions);
  put_totals(&tb.body, "spfx_meta", s->stem, "meta", s);
  finish(&tb, t);
}

// ---- The engine's tables ----

static void put_addresses(gen_text *t, const gen_schema *schemas, int count, const char *suffix) {
  for (int i = 0; i < count; i++) gen_put(t, "  &spfx_%s_%s,\n", schemas[i].stem, suffix);
  gen_put(t, "};\n");
}

void gen_emit_engine_schemas(const gen_schema *schemas, int count, gen_text *source, gen_text *header) {
  gen_put_banner(header, "schema/*.toml");
  gen_put(header,
          "#ifndef WLD_ENGINE_SCHEMAS_H\n#define WLD_ENGINE_SCHEMAS_H\n\n#include <spfx/reflect.h>\n\n");
  gen_put(header, "// Every engine schema, in the order of their file names.\n");
  gen_put(header, "extern const spfx_schema *const wld_engine_schemas[];\n");
  gen_put(header, "extern const uint32_t wld_engine_schema_count;\n\n");
  for (int i = 0; i < count; i++) {
    if (!gen_is_bare(&schemas[i])) continue;
    gen_put(header, "// Its header declares no schema, because world.h includes that header.\n");
    gen_put(header, "extern const spfx_schema spfx_%s_schema;\n\n", schemas[i].stem);
  }
  gen_put(header, "#endif\n");

  gen_put_banner(source, "schema/*.toml");
  gen_put(source, "#include \"world/gen/engine_schemas.h\"\n\n");
  for (int i = 0; i < count; i++) gen_put(source, "#include <spfx/%s.h>\n", schemas[i].stem);
  gen_put(source, "\nconst spfx_schema *const wld_engine_schemas[] = {\n");
  put_addresses(source, schemas, count, "schema");
  gen_put(source, "const uint32_t wld_engine_schema_count = %d;\n", count);
}

void gen_emit_engine_meta(const gen_schema *schemas, int count, gen_text *source, gen_text *header) {
  gen_put_banner(header, "schema/*.toml");
  gen_put(header, "#ifndef TLS_ENGINE_META_H\n#define TLS_ENGINE_META_H\n\n#include <spfx/meta.h>\n\n");
  for (int i = 0; i < count; i++) gen_put(header, "extern const spfx_meta spfx_%s_meta;\n", schemas[i].stem);
  gen_put(header, "\n#endif\n");

  gen_put_banner(source, "schema/*.toml");
  gen_put(source, "#include \"gen/engine_meta.h\"\n\n");
  gen_put(source, "const spfx_meta *const spfx_engine_meta[] = {\n");
  put_addresses(source, schemas, count, "meta");
  gen_put(source, "const uint32_t spfx_engine_meta_count = %d;\n", count);
}
