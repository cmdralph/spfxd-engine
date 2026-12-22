// Writing text safely, and include/spfx/<name>.h. The layout of the headers follows .clang-format by hand,
// because generated files are not formatted afterwards.
#include "schemagen/schemagen.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// ---- Text ----

static void append(gen_text *t, const char *bytes, size_t size) {
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  BAS_RESERVE(a, t, t->count + (int)size + 1);
  memcpy(t->items + t->count, bytes, size);
  t->count += (int)size;
  t->items[t->count] = '\0';
}

void gen_put(gen_text *t, const char *format, ...) {
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  va_list args, again;
  va_start(args, format);
  va_copy(again, args);
  int size = vsnprintf(NULL, 0, format, args);
  va_end(args);
  BAS_RESERVE(a, t, t->count + size + 1);
  vsnprintf(t->items + t->count, (size_t)size + 1, format, again);
  va_end(again);
  t->count += size;
}

const char *gen_printf(bas_arena *arena, const char *format, ...) {
  va_list args;
  va_start(args, format);
  char *text = bas_arena_vprintf(arena, format, args);
  va_end(args);
  return text;
}

const char *gen_upper(bas_arena *arena, const char *name) {
  char *upper = bas_arena_strdup(arena, bas_str(name));
  for (char *p = upper; *p; p++)
    if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
  return upper;
}

// Line breaks become spaces; control characters, direction overrides and backslashes are dropped; and no
// trigraph or block comment mark survives.
void gen_put_comment(gen_text *t, const char *text) {
  spfx_str s = bas_str(text);
  size_t at = 0;
  char last = ' ';
  for (uint32_t c = bas_utf8_next(s, &at); c; c = bas_utf8_next(s, &at)) {
    if (c == '\n' || c == '\r' || c == '\t' || c == 0x85 || c == 0x2028 || c == 0x2029) c = ' ';
    bool control = c < 0x20 || (c >= 0x7f && c <= 0x9f);
    bool direction =
        c == 0x200e || c == 0x200f || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
    if (control || direction || c == 0xfeff || c == '\\') continue;
    if ((c == '?' && last == '?') || (c == '/' && last == '*') || (c == '*' && last == '/'))
      append(t, " ", 1);
    char bytes[4];
    int size = bas_utf8_encode(c, bytes);
    append(t, bytes, (size_t)size);
    last = bytes[size - 1];
  }
}

void gen_put_wrapped(gen_text *t, const char *text) {
  gen_text safe = {0};
  gen_put_comment(&safe, text);
  size_t width = 0; // Of the line being filled.
  for (const char *p = safe.count ? safe.items : ""; *p;) {
    if (*p == ' ') {
      p++;
      continue;
    }
    size_t word = strcspn(p, " ");
    if (width && width + 1 + word > GEN_COLUMNS) {
      append(t, "\n", 1);
      width = 0;
    }
    if (!width) {
      append(t, "//", 2);
      width = 2;
    }
    append(t, " ", 1);
    append(t, p, word);
    width += 1 + word;
    p += word;
  }
  if (width) append(t, "\n", 1);
  BAS_ARRAY_FREE(bas_allocator_or_default((spfx_allocator){0}), &safe);
}

void gen_put_literal(gen_text *t, const char *text) {
  if (!text) {
    append(t, "NULL", 4);
    return;
  }
  append(t, "\"", 1);
  for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
    // Every question mark is escaped, so that no trigraph can form.
    if (*p == '"' || *p == '\\' || *p == '?')
      gen_put(t, "\\%c", *p);
    else if (*p == '\n')
      append(t, "\\n", 2);
    else if (*p < 0x20 || *p == 0x7f)
      gen_put(t, "\\%03o", (unsigned)*p);
    else
      append(t, (const char *)p, 1);
  }
  append(t, "\"", 1);
}

void gen_put_number(gen_text *t, double value, bool single) {
  char digits[64];
  if (value == floor(value) && fabs(value) < 1e15) {
    snprintf(digits, sizeof(digits), "%.0f.0", value);
  } else {
    // The shortest form that reads back as the same number.
    for (int precision = 1; precision <= 17; precision++) {
      snprintf(digits, sizeof(digits), "%.*g", precision, value);
      double back = strtod(digits, NULL);
      if (single ? (float)back == (float)value : back == value) break;
    }
    if (!strpbrk(digits, ".e")) strcat(digits, ".0");
  }
  gen_put(t, "%s%s", digits, single ? "f" : "");
}

static size_t column_of(const gen_text *t) {
  int i = t->count;
  while (i > 0 && t->items[i - 1] != '\n') i--;
  return (size_t)(t->count - i);
}

void gen_put_list(gen_text *t, const char *open, const char *const *items, int count, const char *close,
                  int indent) {
  gen_put(t, "%s", open);
  for (int i = 0; i < count; i++) {
    const char *after = i == count - 1 ? close : ",";
    size_t width = strlen(items[i]) + strlen(after) - (strchr(after, '\n') ? 1 : 0);
    if (i && column_of(t) + 1 + width > GEN_COLUMNS)
      gen_put(t, "\n%*s", indent, "");
    else if (i)
      gen_put(t, " ");
    gen_put(t, "%s%s", items[i], after);
  }
  if (!count) gen_put(t, "%s", close);
}

void gen_put_banner(gen_text *t, const char *source) {
  gen_put(t, "%sfrom %s. Do not edit.\n// clang-format off\n", GEN_MARK, source);
}

const char *gen_c_type(bas_arena *arena, const gen_field *f) {
  static const char *const plain[] = {"void",   "bool",      "int32_t",    "uint32_t",   "float",
                                      "double", "spfx_vec2", "spfx_vec3",  "spfx_color", "spfx_rect",
                                      NULL,     "char",      "spfx_entity"};
  if (f->kind == GEN_ENUM) return gen_printf(arena, "spfx_%s", f->enumeration->name);
  if (f->kind == GEN_ASSET) return gen_printf(arena, "spfx_%s_ref", f->asset);
  return plain[f->kind];
}

// ---- Declarations ----

// A line with an optional trailing comment; the comments of a block start in one column.
typedef struct line {
  const char *code, *comment;
} line;

static void put_lines(gen_text *t, const line *lines, int count) {
  size_t width = 0;
  for (int i = 0; i < count; i++)
    if (lines[i].comment) width = BAS_MAX(width, strlen(lines[i].code));
  for (int i = 0; i < count; i++) {
    if (!lines[i].comment) {
      gen_put(t, "%s\n", lines[i].code);
      continue;
    }
    gen_put(t, "%-*s // ", (int)width, lines[i].code);
    gen_put_comment(t, lines[i].comment);
    while (t->items[t->count - 1] == ' ') t->items[--t->count] = '\0';
    gen_put(t, "\n");
  }
}

// Fields of one class follow each other without surprises; a new class is where an offset is checked.
static int class_of(gen_kind kind) {
  switch (kind) {
  case GEN_F32:
  case GEN_VEC2:
  case GEN_VEC3:
  case GEN_COLOR:
  case GEN_RECT: return 0;
  case GEN_BOOL:
  case GEN_I32:
  case GEN_U32:
  case GEN_ENUM: return 1;
  case GEN_ENTITY:
  case GEN_ASSET: return 2;
  case GEN_F64: return 3;
  case GEN_STRING: return 4;
  case GEN_NONE: break;
  }
  return 5;
}

static const char *padding_name(bas_arena *arena, int index) {
  return index ? gen_printf(arena, "reserved%d_", index + 1) : "reserved_";
}

static void put_assert(gen_text *t, const char *name, const char *member, uint32_t value) {
  if (member)
    gen_put(t, "SPFX_STATIC_ASSERT(offsetof(spfx_%s, %s) == %u, \"spfx_%s layout\");\n", name, member, value,
            name);
  else
    gen_put(t, "SPFX_STATIC_ASSERT(sizeof(spfx_%s) == %u, \"spfx_%s layout\");\n", name, value, name);
}

// The struct of a component or event, with its doc comment and layout checks.
static void put_struct(bas_arena *arena, gen_text *t, const gen_item *item) {
  line *lines = BAS_ARENA_ARRAY(arena, line, item->field_count * 2 + 1);
  int count = 0, pads = 0;
  for (int i = 0; i < item->field_count; i++) {
    const gen_field *f = &item->fields[i];
    if (f->pad_before)
      lines[count++].code =
          gen_printf(arena, "  uint8_t %s[%u];", padding_name(arena, pads++), f->pad_before);
    const char *array = f->count ? gen_printf(arena, "[%d]", f->count) : "";
    const char *text = f->kind == GEN_STRING ? gen_printf(arena, "[%d]", f->capacity) : "";
    const char *unit = f->unit ? gen_printf(arena, "%s(%s)", f->doc ? " " : "", f->unit) : "";
    lines[count].code = gen_printf(arena, "  %s %s%s%s;", gen_c_type(arena, f), f->name, array, text);
    if (f->doc || f->unit) lines[count].comment = gen_printf(arena, "%s%s", f->doc ? f->doc : "", unit);
    count++;
  }
  if (item->pad_end)
    lines[count++].code = gen_printf(arena, "  uint8_t %s[%u];", padding_name(arena, pads), item->pad_end);

  if (item->doc) gen_put_wrapped(t, item->doc);
  gen_put(t, "typedef struct spfx_%s {\n", item->name);
  put_lines(t, lines, count);
  gen_put(t, "} spfx_%s;\n\n", item->name);

  put_assert(t, item->name, NULL, item->size);
  pads = 0;
  for (int i = 0; i < item->field_count; i++) {
    const gen_field *f = &item->fields[i];
    if (f->pad_before) put_assert(t, item->name, padding_name(arena, pads++), f->offset - f->pad_before);
    if (i && class_of(f->kind) != class_of(item->fields[i - 1].kind))
      put_assert(t, item->name, f->name, f->offset);
  }
  if (item->pad_end) put_assert(t, item->name, padding_name(arena, pads), item->size - item->pad_end);
  gen_put(t, "\n");
}

static void put_enum(bas_arena *arena, gen_text *t, const gen_enum *e) {
  line *lines = BAS_ARENA_ARRAY(arena, line, e->value_count);
  for (int i = 0; i < e->value_count; i++) {
    lines[i].code = gen_printf(arena, "  SPFX_%s_%s = %d,", gen_upper(arena, e->name),
                               gen_upper(arena, e->values[i].name), i);
    lines[i].comment = e->values[i].doc;
  }
  if (e->doc) gen_put_wrapped(t, e->doc);
  gen_put(t, "typedef %s spfx_%s;\nenum {\n", e->value_count > 256 ? "uint32_t" : "uint8_t", e->name);
  put_lines(t, lines, e->value_count);
  gen_put(t, "};\n\n");
}

// ---- Wrappers ----

static void put_signature(bas_arena *arena, gen_text *t, const char *head, const char *const *params,
                          int count) {
  const char *open = gen_printf(arena, "%s(", head);
  gen_put_list(t, open, params, count, ") {\n", (int)strlen(open));
}

static void put_macro(gen_text *t, const char *head, const char *body) {
  if (strlen(head) + 1 + strlen(body) <= GEN_COLUMNS)
    gen_put(t, "%s %s\n", head, body);
  else
    gen_put(t, "%-*s\\\n  %s\n", GEN_COLUMNS - 1, head, body);
}

// "an all-zero color means white", for the fields whose default is not zero.
static const char *zero_clause(bas_arena *arena, const gen_item *item) {
  const char **clauses = BAS_ARENA_ARRAY(arena, const char *, item->field_count);
  int count = 0;
  for (int i = 0; i < item->field_count; i++) {
    const gen_field *f = &item->fields[i];
    bool set = false;
    for (int k = 0; k < 4; k++) set |= f->def[k] != 0;
    if (!f->has_default || !set) continue;
    const double *d = f->def;
    const char *value;
    if (f->kind == GEN_COLOR && d[0] == 1 && d[1] == 1 && d[2] == 1 && d[3] == 1)
      value = "white";
    else if (f->kind == GEN_COLOR || f->kind == GEN_RECT)
      value = gen_printf(arena, "(%g, %g, %g, %g)", d[0], d[1], d[2], d[3]);
    else if (f->kind == GEN_VEC3)
      value = gen_printf(arena, "(%g, %g, %g)", d[0], d[1], d[2]);
    else if (f->kind == GEN_VEC2)
      value = gen_printf(arena, "(%g, %g)", d[0], d[1]);
    else
      value = gen_printf(arena, "%g", d[0]);
    bool scalar = f->kind < GEN_VEC2;
    clauses[count++] = gen_printf(arena, "%s %s means %s", scalar ? "a zero" : "an all-zero", f->name, value);
  }
  const char *text = "";
  for (int i = 0; i < count; i++)
    text = gen_printf(arena, "%s%s%s", text, !i ? "; " : i == count - 1 ? " and " : ", ", clauses[i]);
  return text;
}

static void put_wrappers(bas_arena *arena, gen_text *t, const gen_item *item) {
  const char *n = item->name, *u = gen_upper(arena, n);
  char *words = bas_arena_strdup(arena, bas_str(n));
  for (char *p = words; *p; p++)
    if (*p == '_') *p = ' ';
  const char *a = strchr("aeiou", n[0]) ? "an" : "a";
  const char *type = gen_printf(arena, "spfx_%s", n);

  gen_put_wrapped(t,
                  gen_printf(arena,
                             "Adds %s %s, or replaces the one there, with *value%s. NULL value: adds the "
                             "defaults, or leaves an existing one alone. Never NULL: a mistake is reported "
                             "and the writes are discarded.",
                             a, words, zero_clause(arena, item)));
  const char *add[] = {"spfx_world *world", "spfx_entity entity", gen_printf(arena, "const %s *value", type),
                       "const char *file", "int line"};
  put_signature(arena, t, gen_printf(arena, "static inline %s *%s_add_at", type, type), add, BAS_COUNT(add));
  gen_put(t, "  return (%s *)spfx_add_at(world, entity, SPFX_TYPE_%s, value, file, line);\n}\n", type, u);
  put_macro(t, gen_printf(arena, "#define %s_add(world, entity, ...)", type),
            gen_printf(arena, "%s_add_at((world), (entity), __VA_ARGS__, SPFX_SITE)", type));

  const char *reader[] = {"const spfx_world *world", "spfx_entity entity"};
  gen_put(t, "\n// True if the entity is alive and has %s %s.\n", a, words);
  put_signature(arena, t, gen_printf(arena, "static inline bool %s_has", type), reader, BAS_COUNT(reader));
  gen_put(t, "  return spfx_has(world, entity, SPFX_TYPE_%s);\n}\n\n", u);

  gen_put_wrapped(t,
                  gen_printf(arena, "The %s for reading, or NULL if the entity lacks it or is gone.", words));
  put_signature(arena, t, gen_printf(arena, "static inline const %s *%s_get", type, type), reader,
                BAS_COUNT(reader));
  gen_put(t, "  return (const %s *)spfx_get(world, entity, SPFX_TYPE_%s);\n}\n\n", type, u);

  gen_put_wrapped(t,
                  gen_printf(arena,
                             "The %s for writing, marked as changed. Never NULL: without %s %s the mistake "
                             "is reported and the writes are discarded.",
                             words, a, words));
  const char *writer[] = {"spfx_world *world", "spfx_entity entity", "const char *file", "int line"};
  put_signature(arena, t, gen_printf(arena, "static inline %s *%s_edit_at", type, type), writer,
                BAS_COUNT(writer));
  gen_put(t, "  return (%s *)spfx_edit_at(world, entity, SPFX_TYPE_%s, file, line);\n}\n", type, u);
  put_macro(t, gen_printf(arena, "#define %s_edit(world, entity)", type),
            gen_printf(arena, "%s_edit_at((world), (entity), SPFX_SITE)", type));

  gen_put(t, "\n// Removes the %s; absent is not an error.\n", words);
  put_signature(arena, t, gen_printf(arena, "static inline void %s_remove_at", type), writer,
                BAS_COUNT(writer));
  gen_put(t, "  spfx_remove_at(world, entity, SPFX_TYPE_%s, file, line);\n}\n", u);
  put_macro(t, gen_printf(arena, "#define %s_remove(world, entity)", type),
            gen_printf(arena, "%s_remove_at((world), (entity), SPFX_SITE)", type));

  gen_put(t, "\n// Zero-initialise, then call %s_next until it returns false.\n", type);
  gen_put(t,
          "typedef struct %s_row {\n  spfx_entity entity;\n  const %s *%s;\n  spfx_row row;\n} %s_row;\n\n",
          type, type, n, type);
  gen_put(t, "// The next switched-on entity with %s %s.\n", a, words);
  const char *next[] = {"const spfx_world *world", gen_printf(arena, "%s_row *it", type)};
  put_signature(arena, t, gen_printf(arena, "static inline bool %s_next", type), next, BAS_COUNT(next));
  gen_put(t, "  if (!spfx_next(world, SPFX_TYPE_%s, &it->row)) return false;\n", u);
  gen_put(t, "  it->entity = it->row.entity;\n  it->%s = (const %s *)it->row.data;\n  return true;\n}\n\n", n,
          type);
}

static void put_event(bas_arena *arena, gen_text *t, const gen_item *item) {
  const char *type = gen_printf(arena, "spfx_%s", item->name), *u = gen_upper(arena, item->name);
  put_struct(arena, t, item);

  gen_put(t, "// Queues a copy; delivered at the end of the tick.\n");
  const char *send[] = {"spfx_world *world", gen_printf(arena, "const %s *event", type)};
  put_signature(arena, t, gen_printf(arena, "static inline void %s_send", type), send, BAS_COUNT(send));
  gen_put(t, "  spfx_send(world, SPFX_EVENT_%s, event);\n}\n\n", u);

  gen_put_wrapped(
      t, gen_printf(arena, "Calls fn for this event about `entity` (zero: any). fn receives a const %s *.",
                    type));
  const char *on[] = {"spfx_world *world", "spfx_entity entity", "spfx_event_fn fn", "void *user"};
  put_signature(arena, t, gen_printf(arena, "static inline spfx_subscription %s_on", type), on,
                BAS_COUNT(on));
  gen_put(t, "  return spfx_on(world, SPFX_EVENT_%s, entity, fn, user);\n}\n\n", u);
}

// The type and event numbers, with their values in one column.
static void put_ids(bas_arena *arena, gen_text *t, const gen_schema *s) {
  int count = s->components.count + s->events.count;
  if (!count) return;
  const char **names = BAS_ARENA_ARRAY(arena, const char *, count);
  const char **values = BAS_ARENA_ARRAY(arena, const char *, count);
  int n = 0;
  for (int i = 0; i < s->components.count; i++, n++) {
    const gen_item *item = &s->components.items[i];
    names[n] = gen_printf(arena, "SPFX_TYPE_%s", gen_upper(arena, item->name));
    values[n] = gen_printf(arena, "((spfx_type)%d)", (int)item->id);
  }
  for (int i = 0; i < s->events.count; i++, n++) {
    const gen_item *item = &s->events.items[i];
    names[n] = gen_printf(arena, "SPFX_EVENT_%s", gen_upper(arena, item->name));
    values[n] = gen_printf(arena, "((spfx_event_type)%d)", (int)item->id);
  }
  size_t width = 0;
  for (int i = 0; i < count; i++) width = BAS_MAX(width, strlen(names[i]));
  for (int i = 0; i < count; i++) gen_put(t, "#define %-*s %s\n", (int)width, names[i], values[i]);
  gen_put(t, "\n");
}

void gen_emit_header(bas_arena *arena, const gen_schema *s, gen_text *t) {
  bool bare = gen_is_bare(s);
  const char *guard = gen_upper(arena, s->stem);
  gen_put_banner(t, gen_printf(arena, "schema/%s.toml", s->stem));
  gen_put(t, "#ifndef SPFX_%s_H\n#define SPFX_%s_H\n\n", guard, guard);
  gen_put(t, "#include <spfx/%s.h>\n\n", bare ? "base" : "world");
  if (!bare) gen_put(t, "#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n");
  put_ids(arena, t, s);
  if (!bare) {
    gen_put(t, "// Its description, for loading, hot reload, scripts and the inspector.\n");
    gen_put(t, "SPFX_API extern const spfx_schema spfx_%s_schema;\n\n", s->stem);
  }
  for (int i = 0; i < s->enum_count; i++) put_enum(arena, t, &s->enums[i]);
  for (int i = 0; i < s->components.count; i++) {
    const gen_item *item = &s->components.items[i];
    put_struct(arena, t, item);
    // An intrinsic component is stored with the entity, and a base one is never added by itself.
    if (!item->intrinsic && !item->base) put_wrappers(arena, t, item);
  }
  for (int i = 0; i < s->events.count; i++) put_event(arena, t, &s->events.items[i]);
  if (!bare) gen_put(t, "#ifdef __cplusplus\n}\n#endif\n");
  gen_put(t, "#endif\n");
}
