// The rules of docs/modules/world.md section 11 that need the whole model, and the layout of every struct.
#include "schemagen/schemagen.h"

#include <float.h>
#include <math.h>
#include <stdio.h>

#define NAME_LIMIT 63
#define ENGINE_IDS 127
#define SAYS_LIMIT 80

// ---- Sets of names ----

typedef struct claim {
  const char *name, *path;
  int line;
} claim;

typedef struct name_set {
  bas_map map; // Hash of a name, or the next free key after it, to an index into claims.
  BAS_ARRAY(claim) claims;
} name_set;

typedef struct checker {
  gen_context *g;
  name_set identifiers; // Every C identifier the headers make.
  name_set old_names;   // Component names, now and before.
  name_set functions;   // Registered by name, so a second one would silently replace the first.
  claim component_ids[ENGINE_IDS + 1], event_ids[ENGINE_IDS + 1];
} checker;

static spfx_allocator heap(void) {
  return bas_allocator_or_default((spfx_allocator){0});
}

static void set_init(name_set *set) {
  *set = (name_set){0};
  bas_map_init(&set->map, heap());
}

static void set_free(name_set *set) {
  bas_map_free(&set->map);
  BAS_ARRAY_FREE(heap(), &set->claims);
}

// The earlier claim of this name, or NULL after recording this one.
static const claim *set_add(name_set *set, const char *name, const char *path, int line) {
  uint64_t key = bas_hash_str(bas_str(name)) | 1, index = 0;
  for (; bas_map_get(&set->map, key, &index); key += 2)
    if (strcmp(set->claims.items[index].name, name) == 0) return &set->claims.items[index];
  bas_map_set(&set->map, key, (uint64_t)set->claims.count);
  BAS_PUSH(heap(), &set->claims, (claim){name, path, line});
  return NULL;
}

// ---- Names ----

static const char *const keywords[] = {
    // C, including C23
    "alignas", "alignof", "auto", "bool", "break", "case", "char", "const", "constexpr", "continue",
    "default", "do", "double", "else", "enum", "extern", "false", "float", "for", "goto", "if", "inline",
    "int", "long", "nullptr", "register", "restrict", "return", "short", "signed", "sizeof", "static",
    "static_assert", "struct", "switch", "thread_local", "true", "typedef", "typeof", "typeof_unqual",
    "union", "unsigned", "void", "volatile", "while",
    // C++, because the public headers are used from it
    "and", "and_eq", "asm", "bitand", "bitor", "catch", "char8_t", "char16_t", "char32_t", "class",
    "co_await", "co_return", "co_yield", "compl", "concept", "const_cast", "consteval", "constinit",
    "decltype", "delete", "dynamic_cast", "explicit", "export", "friend", "mutable", "namespace", "new",
    "noexcept", "not", "not_eq", "operator", "or", "or_eq", "private", "protected", "public",
    "reinterpret_cast", "requires", "static_cast", "template", "this", "throw", "try", "typeid", "typename",
    "using", "virtual", "wchar_t", "xor", "xor_eq",
    // Luau
    "elseif", "end", "function", "in", "local", "nil", "repeat", "then", "until",
    // Macros of the C library and of Windows headers
    "assert", "errno", "far", "near", "offsetof", "stderr", "stdin", "stdout", NULL};

// Names whose spfx_ or SPFX_ form the hand-written headers already use.
static const char *const engine_names[] = {
    "allocator",  "api",       "asset",         "author",     "author_kind",   "bytes",
    "color",      "diag",      "diag_sink",     "event",      "event_fn",      "event_info",
    "event_type", "field",     "field_info",    "field_meta", "function_info", "id",
    "image_ref",  "item_meta", "kind",          "mat4",       "material_ref",  "max",
    "mesh_ref",   "meta",      "printf",        "quat",       "rect",          "registry",
    "rgb",        "schema",    "script_ref",    "severity",   "site",          "spawn",
    "spawn_desc", "span",      "static_assert", "str",        "subscription",  "tag",
    "texture",    "type",      "type_info",     "value_info", "vec2",          "vec3",
    "vec4",       "version",   "world",         "world_desc", "font_ref",      NULL};

typedef enum name_of {
  NAME_TYPE, // Component, event or enum: becomes spfx_<name>.
  NAME_FUNCTION,
  NAME_FIELD,
  NAME_PARAM,
  NAME_VALUE, // Only used in capitals and in files, so C's words are free.
  NAME_OLD
} name_of;

static bool in_list(const char *const *list, const char *name) {
  for (; *list; list++)
    if (strcmp(*list, name) == 0) return true;
  return false;
}

static bool is_identifier(const char *name, bool leading_underscore) {
  if (!((name[0] >= 'a' && name[0] <= 'z') || (leading_underscore && name[0] == '_'))) return false;
  for (const char *p = name + 1; *p; p++)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return false;
  return true;
}

// reserved_, reserved2_ and so on name the padding.
static bool is_padding_name(const char *name) {
  if (strncmp(name, "reserved", 8) != 0) return false;
  const char *p = name + 8;
  while (*p >= '0' && *p <= '9') p++;
  return p[0] == '_' && !p[1];
}

static bool check_name(checker *c, const char *path, gen_pos pos, const char *name, name_of of) {
  const char *why = NULL, *hint = "Choose another name.";
  size_t length = strlen(name);
  if (!is_identifier(name, false)) {
    why = "is not a valid name";
    hint = "Use small letters, digits and underscores, starting with a letter.";
  } else if (length > NAME_LIMIT) {
    why = "is longer than 63 characters";
  } else if (of == NAME_VALUE || of == NAME_OLD) {
    return true;
  } else if (in_list(keywords, name)) {
    why = "is a word C, C++ or Luau already use";
  } else if (length > 2 && strcmp(name + length - 2, "_t") == 0) {
    why = "ends in _t, which C keeps for its own types";
  } else if (of != NAME_PARAM && (strcmp(name, "entity") == 0 || strcmp(name, "row") == 0)) {
    why = "is reserved for the generated code";
  } else if (of == NAME_FIELD && is_padding_name(name)) {
    why = "is reserved for padding";
  } else if (of == NAME_TYPE && in_list(engine_names, name)) {
    why = "is already used by the engine";
  }
  if (why) gen_error(c->g, "schema.name", path, pos, hint, "The name '%s' %s.", name, why);
  return !why;
}

// Records a C identifier, reporting it if something else already makes it.
static bool claim_identifier(checker *c, const gen_schema *s, gen_pos pos, const char *identifier) {
  const claim *earlier = set_add(&c->identifiers, identifier, s->path, pos.line);
  if (earlier)
    gen_error(c->g, "schema.duplicate", s->path, pos, "Rename one of them.",
              "This makes the C name %s, which %s line %d already makes.", identifier, earlier->path,
              earlier->line);
  return !earlier;
}

static void claim_all(checker *c, const gen_schema *s, gen_pos pos, const char *name,
                      const char *const *formats, int count) {
  for (int i = 0; i < count; i++) {
    // The formats are the literals below, each holding one %s.
    const char *mark = strstr(formats[i], "%s");
    bool upper = formats[i][0] == 'S';
    const char *identifier = gen_printf(c->g->arena, "%.*s%s%s", (int)(mark - formats[i]), formats[i],
                                        upper ? gen_upper(c->g->arena, name) : name, mark + 2);
    if (!claim_identifier(c, s, pos, identifier)) return; // One message per thing is enough.
  }
}

// ---- Old names ----

// `set` already holds every name in use.
static void check_was(checker *c, name_set *set, const gen_schema *s, const gen_names *was) {
  for (int i = 0; i < was->count; i++) {
    if (!check_name(c, s->path, was->pos, was->items[i], NAME_OLD)) continue;
    if (set_add(set, was->items[i], s->path, was->pos.line))
      gen_error(c->g, "schema.was", s->path, was->pos, "List only names that nothing uses now, each once.",
                "was lists '%s', which is in use or listed already.", was->items[i]);
  }
}

// ---- Numbers ----

static bool is_number(gen_kind kind) {
  return kind >= GEN_I32 && kind <= GEN_RECT;
}

static int parts_of(gen_kind kind) {
  return kind == GEN_VEC2 ? 2 : kind == GEN_VEC3 ? 3 : kind == GEN_COLOR || kind == GEN_RECT ? 4 : 1;
}

// Why the kind cannot hold the value, or NULL.
static const char *unfit(gen_kind kind, double value) {
  if (!isfinite(value)) return "must be a finite number";
  if (kind == GEN_I32 || kind == GEN_U32) {
    if (value != floor(value)) return "must be a whole number";
    if (kind == GEN_I32 && (value < INT32_MIN || value > INT32_MAX)) return "does not fit an i32";
    if (kind == GEN_U32 && (value < 0 || value > UINT32_MAX)) return "does not fit a u32";
  } else if (kind != GEN_F64 && fabs(value) > (double)FLT_MAX) {
    return "does not fit an f32";
  } else if (kind != GEN_F64 && value != 0 && (float)value == 0) {
    return "is too small for an f32";
  }
  return NULL;
}

static void check_numbers(checker *c, const gen_schema *s, const gen_field *f, name_of of) {
  if ((f->has_range || f->has_step) && !is_number(f->kind)) {
    gen_error(c->g, "schema.range", s->path, f->range_pos, "Remove range and step.",
              "Only numbers, vectors, colours and rectangles have a range.");
    return;
  }
  if (f->has_range) {
    const char *why = unfit(f->kind, f->min);
    if (!why) why = unfit(f->kind, f->max);
    if (why) {
      gen_error(c->g, "schema.range", s->path, f->range_pos, NULL, "A limit of range %s.", why);
      return;
    }
    if (!(f->min < f->max)) {
      gen_error(c->g, "schema.range", s->path, f->range_pos, "Write range = [lowest, highest].",
                "The lowest value of range must be below the highest.");
      return;
    }
  }
  if (f->has_step && (unfit(f->kind, f->step) || !(f->step > 0)))
    gen_error(c->g, "schema.range", s->path, f->range_pos, NULL, "step must be a positive %s.",
              f->kind == GEN_I32 || f->kind == GEN_U32 ? "whole number" : "number");
  // A parameter is always given, so it has no default to check.
  if (!is_number(f->kind) || of == NAME_PARAM) return;
  if (f->count && !f->has_default && f->has_range && (f->min > 0 || f->max < 0)) {
    gen_error(c->g, "schema.range", s->path, f->range_pos, "Widen the range to include 0, or remove range.",
              "The elements of an array start at zero, so its range must include zero.");
    return;
  }

  bool scalar = parts_of(f->kind) == 1;
  gen_pos pos = f->has_default ? f->default_pos : f->range_pos;
  for (int i = 0; i < parts_of(f->kind); i++) {
    double value = f->has_default ? f->def[i] : 0;
    const char *why = unfit(f->kind, value);
    if (why) {
      gen_error(c->g, "schema.default", s->path, pos, NULL, "The default %s.", why);
      return;
    }
    if (f->has_range && (value < f->min || value > f->max)) {
      gen_error(c->g, "schema.default", s->path, pos,
                f->has_default ? "Change the default or the range." : "Add a default inside the range.",
                "The default, %g, is outside range.", value);
      return;
    }
  }
  if (scalar && f->has_default && f->def[0] != 0 && !(f->has_range && (f->min > 0 || f->max < 0)))
    gen_error(c->g, "schema.default", s->path, f->default_pos,
              "Add a range without zero, or make the default 0.",
              "A number may have a non-zero default only if its range excludes zero, "
              "because zero means \"the default\" when C code adds the component.");
}

// The inspector shows the sentence around the value, so it needs one place for it and a value to show.
static void check_says(checker *c, const gen_schema *s, const gen_field *f) {
  if (!f->says) return;
  const char *mark = strstr(f->says, "{}");
  if (!mark || strstr(mark + 2, "{}"))
    gen_error(c->g, "schema.says", s->path, f->says_pos, "Write it like \"Jumps {} high\".",
              "says needs exactly one {} where the value goes.");
  if (strlen(f->says) > SAYS_LIMIT)
    gen_error(c->g, "schema.says", s->path, f->says_pos, "Shorten the sentence.",
              "says is longer than %d bytes.", SAYS_LIMIT);
  if (f->flags & (GEN_HIDDEN | GEN_TRANSIENT))
    gen_error(c->g, "schema.says", s->path, f->says_pos, "Remove says.",
              "A hidden or transient field is never shown, so it cannot have says.");
}

// ---- Layout ----

static void size_of(const gen_field *f, uint32_t *size, uint32_t *align) {
  switch (f->kind) {
  case GEN_NONE: *size = 0, *align = 1; return;
  case GEN_BOOL: *size = 1, *align = 1; break;
  case GEN_I32:
  case GEN_U32:
  case GEN_F32: *size = 4, *align = 4; break;
  case GEN_F64:
  case GEN_ENTITY:
  case GEN_ASSET: *size = 8, *align = 8; break;
  case GEN_VEC2:
  case GEN_VEC3:
  case GEN_COLOR:
  case GEN_RECT: *size = (uint32_t)parts_of(f->kind) * 4, *align = 4; break;
  case GEN_ENUM: *size = *align = f->enumeration->value_count > 256 ? 4 : 1; break;
  case GEN_STRING: *size = (uint32_t)f->capacity, *align = 1; break;
  }
  if (f->count) *size *= (uint32_t)f->count;
}

// Fields keep their order; the gaps C would leave become explicit padding.
static void lay_out(checker *c, const gen_schema *s, gen_item *item) {
  uint64_t end = 0;
  uint32_t widest = 1;
  for (int i = 0; i < item->field_count; i++) {
    gen_field *f = &item->fields[i];
    uint32_t size = 0, align = 1;
    size_of(f, &size, &align);
    uint64_t at = (end + align - 1) / align * align;
    f->pad_before = (uint32_t)(at - end);
    f->offset = (uint32_t)at;
    end = at + size;
    widest = BAS_MAX(widest, align);
    if (end > GEN_MAX_SIZE) break;
  }
  uint64_t total = (end + widest - 1) / widest * widest;
  if (total > GEN_MAX_SIZE) {
    gen_error(c->g, "schema.layout", s->path, item->pos, "Move long lists and texts into an asset.",
              "'%s' is larger than %u bytes.", item->name, GEN_MAX_SIZE);
    return;
  }
  item->size = (uint32_t)total;
  item->align = widest;
  item->pad_end = (uint32_t)(total - end);
}

// ---- Items ----

// Names, old names and numbers of the fields or parameters, from `first`.
static void check_fields(checker *c, const gen_schema *s, gen_item *item, int first, name_of of) {
  name_set set;
  set_init(&set);
  for (int i = 0; i < item->field_count; i++) {
    const gen_field *f = &item->fields[i];
    if (i >= first) check_name(c, s->path, f->pos, f->name, of);
    if (set_add(&set, f->name, s->path, f->pos.line) && i >= first)
      gen_error(c->g, "schema.duplicate", s->path, f->pos, "Rename one of them.", "'%s' is used twice.",
                f->name);
  }
  for (int i = first; i < item->field_count; i++) {
    check_was(c, &set, s, &item->fields[i].was);
    check_numbers(c, s, &item->fields[i], of);
    check_says(c, s, &item->fields[i]);
  }
  set_free(&set);
}

static void check_id(checker *c, const gen_schema *s, const gen_item *item, claim *ids, const char *what) {
  if (!item->has_id) {
    gen_error(c->g, "schema.id", s->path, item->pos, "Add id = a free number from 1 to 127.",
              "The %s '%s' has no id.", what, item->name);
  } else if (item->id < 1 || item->id > ENGINE_IDS) {
    gen_error(c->g, "schema.id", s->path, item->id_pos, "Use a free number from 1 to 127.",
              "An engine id must be from 1 to 127.");
  } else if (ids[item->id].name) {
    int free_id = 1;
    while (free_id < ENGINE_IDS && ids[free_id].name) free_id++;
    gen_error(c->g, "schema.id", s->path, item->id_pos, gen_printf(c->g->arena, "%d is free.", free_id),
              "The id %d already belongs to the %s '%s' in %s.", (int)item->id, what, ids[item->id].name,
              ids[item->id].path);
  } else {
    ids[item->id] = (claim){item->name, s->path, item->id_pos.line};
  }
}

static void check_enum(checker *c, const gen_schema *s, const gen_enum *e) {
  if (check_name(c, s->path, e->pos, e->name, NAME_TYPE)) {
    static const char *const formats[] = {"spfx_%s"};
    claim_all(c, s, e->pos, e->name, formats, 1);
  }
  name_set set;
  set_init(&set);
  for (int i = 0; i < e->value_count; i++) {
    const gen_value *v = &e->values[i];
    if (!check_name(c, s->path, v->pos, v->name, NAME_VALUE)) continue;
    if (set_add(&set, v->name, s->path, v->pos.line))
      gen_error(c->g, "schema.duplicate", s->path, v->pos, "Rename one of them.", "'%s' is listed twice.",
                v->name);
    else
      claim_identifier(c, s, v->pos,
                       gen_printf(c->g->arena, "SPFX_%s_%s", gen_upper(c->g->arena, e->name),
                                  gen_upper(c->g->arena, v->name)));
  }
  for (int i = 0; i < e->value_count; i++) check_was(c, &set, s, &e->values[i].was);
  set_free(&set);
}

static void check_component(checker *c, const gen_schema *s, gen_item *item) {
  if (check_name(c, s->path, item->pos, item->name, NAME_TYPE)) {
    static const char *const formats[] = {"spfx_%s",           "SPFX_TYPE_%s",    "spfx_%s_add",
                                          "spfx_%s_add_at",    "spfx_%s_has",     "spfx_%s_get",
                                          "spfx_%s_edit",      "spfx_%s_edit_at", "spfx_%s_remove",
                                          "spfx_%s_remove_at", "spfx_%s_row",     "spfx_%s_next"};
    bool wrappers = !item->intrinsic && !item->base;
    claim_all(c, s, item->pos, item->name, formats, wrappers ? BAS_COUNT(formats) : 2);
  }
  check_id(c, s, item, c->component_ids, "component");
  if (!item->field_count)
    gen_error(c->g, "schema.missing", s->path, item->pos, "Use a tag for a mark without data.",
              "The component '%s' has no fields.", item->name);
  if (item->intrinsic && item->base)
    gen_error(c->g, "schema.intrinsic", s->path, item->pos, NULL,
              "A component cannot be both intrinsic and base.");
  check_fields(c, s, item, 0, NAME_FIELD);
  lay_out(c, s, item);
}

static void check_event(checker *c, const gen_schema *s, gen_item *item) {
  if (check_name(c, s->path, item->pos, item->name, NAME_TYPE)) {
    static const char *const formats[] = {"spfx_%s", "SPFX_EVENT_%s", "spfx_%s_send", "spfx_%s_on"};
    claim_all(c, s, item->pos, item->name, formats, BAS_COUNT(formats));
  }
  check_id(c, s, item, c->event_ids, "event");
  check_fields(c, s, item, 1, NAME_FIELD);
  lay_out(c, s, item);
}

static void check_function(checker *c, const gen_schema *s, gen_item *item) {
  if (check_name(c, s->path, item->pos, item->name, NAME_FUNCTION)) {
    const claim *earlier = set_add(&c->functions, item->name, s->path, item->pos.line);
    if (earlier)
      gen_error(c->g, "schema.duplicate", s->path, item->pos, "Rename one of them.",
                "The function '%s' is already in %s line %d.", item->name, earlier->path, earlier->line);
  }
  // It is written into C as it is, so nothing but a plain name may pass.
  if (item->c && (!is_identifier(item->c, true) || in_list(keywords, item->c)))
    gen_error(c->g, "schema.name", s->path, item->c_pos, "Give the name of one C function.",
              "c is not the name of a C function.");
  check_fields(c, s, item, 0, NAME_PARAM);
  lay_out(c, s, item);
}

bool gen_is_bare(const gen_schema *s) {
  if (s->events.count || !s->components.count) return false;
  for (int i = 0; i < s->components.count; i++)
    if (!s->components.items[i].intrinsic) return false;
  return true;
}

// world.h includes the header of an intrinsic component, so that header cannot use anything world.h declares.
static void check_intrinsic(checker *c, const gen_schema *s) {
  bool any = false;
  for (int i = 0; i < s->components.count; i++) any |= s->components.items[i].intrinsic;
  if (!any) return;
  for (int i = 0; i < s->components.count; i++) {
    const gen_item *item = &s->components.items[i];
    if (!item->intrinsic)
      gen_error(c->g, "schema.intrinsic", s->path, item->pos, "Move it into its own file.",
                "A file with an intrinsic component cannot hold other components.");
    for (int k = 0; item->intrinsic && k < item->field_count; k++)
      if (item->fields[k].kind == GEN_ASSET)
        gen_error(c->g, "schema.intrinsic", s->path, item->fields[k].type_pos, NULL,
                  "An intrinsic component cannot refer to assets.");
  }
  if (s->events.count)
    gen_error(c->g, "schema.intrinsic", s->path, s->events.items[0].pos, "Move it into its own file.",
              "A file with an intrinsic component cannot hold events.");
}

static void check_file_name(checker *c, const gen_schema *s) {
  // Each would overwrite a header or a table that is not this file's.
  static const char *const taken[] = {"base", "cooked", "engine", "math", "meta", "reflect", "world", NULL};
  if (!is_identifier(s->stem, false) || strlen(s->stem) > NAME_LIMIT || in_list(taken, s->stem)) {
    gen_error(c->g, "schema.file", s->path, (gen_pos){0},
              "Use small letters, digits and underscores, starting with a letter.",
              "'%s' cannot be the name of a schema file.", s->stem);
    return;
  }
  static const char *const formats[] = {"SPFX_%s_H", "spfx_%s_schema", "spfx_%s_meta"};
  claim_all(c, s, (gen_pos){0}, s->stem, formats, BAS_COUNT(formats));
}

void gen_check(gen_context *g, gen_schema *schemas, int count) {
  checker *c = BAS_NEW(heap(), checker);
  c->g = g;
  set_init(&c->identifiers);
  set_init(&c->old_names);
  set_init(&c->functions);
  for (int i = 0; i < count; i++) {
    check_file_name(c, &schemas[i]);
    for (int k = 0; k < schemas[i].components.count; k++)
      set_add(&c->old_names, schemas[i].components.items[k].name, schemas[i].path, 0);
  }
  for (int i = 0; i < count; i++) {
    gen_schema *s = &schemas[i];
    for (int k = 0; k < s->enum_count; k++) check_enum(c, s, &s->enums[k]);
    for (int k = 0; k < s->components.count; k++) {
      check_component(c, s, &s->components.items[k]);
      check_was(c, &c->old_names, s, &s->components.items[k].was);
    }
    for (int k = 0; k < s->events.count; k++) check_event(c, s, &s->events.items[k]);
    for (int k = 0; k < s->functions.count; k++) check_function(c, s, &s->functions.items[k]);
    check_intrinsic(c, s);
  }
  set_free(&c->identifiers);
  set_free(&c->old_names);
  set_free(&c->functions);
  BAS_DELETE(heap(), c);
}
